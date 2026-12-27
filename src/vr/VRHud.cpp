/*
 * Copyright 2026 Arx Libertatis VR contributors <kazakov.s.fl@gmail.com>
 *
 * This file is part of Arx Libertatis.
 *
 * Arx Libertatis is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * Arx Libertatis is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Arx Libertatis.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "vr/VRHud.h"

#include <algorithm>
#include <cmath>

#include "cinematic/CinematicController.h"
#include "core/Config.h"
#include "core/Core.h"
#include "game/Entity.h"
#include "game/Player.h"
#include "graphics/Renderer.h"
#include "gui/CinematicBorder.h"
#include "gui/Hud.h"
#include "gui/Interface.h"
#include "gui/Menu.h"
#include "gui/MiniMap.h"
#include "gui/Notification.h"
#include "gui/Speech.h"
#include "gui/Text.h"
#include "gui/TextManager.h"
#include "gui/book/Book.h"
#include "gui/hud/PlayerInventory.h"
#include "gui/hud/SecondaryInventory.h"

extern bool SHOW_INGAME_MINIMAP;

namespace {

Rect toPixels(const Rectf & area) {
	return Rect(s32(std::floor(area.left)), s32(std::floor(area.top)),
	            s32(std::ceil(area.right)), s32(std::ceil(area.bottom)));
}

//! The square around an icon with its round backing (see VRSystem::endUIRender), empty for none
Rect toIconArea(const Rectf & icon) {
	if(icon.width() <= 0.f || icon.height() <= 0.f) {
		return Rect();
	}
	// The circle around the whole icon (its corners too), a little larger
	float half = 0.55f * std::sqrt(icon.width() * icon.width() + icon.height() * icon.height());
	Vec2f center = icon.center();
	return toPixels(Rectf(center.x - half, center.y - half, center.x + half, center.y + half));
}

Rect merge(const Rect & a, const Rect & b) {
	if(a.empty()) {
		return b;
	}
	if(b.empty()) {
		return a;
	}
	return a | b;
}

} // anonymous namespace

Rect getVRPurseArea() {

	bool inventoryOpen = (player.Interface & (INTER_INVENTORY | INTER_INVENTORYALL)) != 0;
	bool drawn = !(player.Interface & INTER_COMBATMODE) && (player.Interface & INTER_MINIBACK);
	if(ARXmenu.mode() != Mode_InGame || !inventoryOpen || !drawn || player.gold <= 0) {
		return Rect();
	}

	return toPixels(g_hudRoot.purseArea());
}

bool isVRItemDropArea(Vec2s pos) {

	if(ARXmenu.mode() != Mode_InGame) {
		return false;
	}

	if(g_secondaryInventoryHud.containsPos(pos)) {
		return true;
	}
	if((player.Interface & (INTER_INVENTORY | INTER_INVENTORYALL)) && g_playerInventoryHud.containsPos(pos)) {
		return true;
	}
	return (player.Interface & INTER_PLAYERBOOK) && g_playerBook.getArea().contains(Vec2f(pos));
}

TextureContainer * getVRGoldIcon() {
	return g_hudRoot.purseTexture();
}

std::vector<VRBackingRing> getVRBackingRings(float radius, float pixel, float edge, Color background) {

	if(!GRenderer->usesCelShading()) {
		return { { radius, background } };
	}

	const Color ink(16, 12, 16);
	const Color metal(206, 134, 62);
	const Color light(238, 184, 112);

	// Keep the soft edges narrower than the thinnest band so that the rings stay ordered also at low HUD scales
	edge = std::min(edge, 0.5f * pixel);

	std::vector<VRBackingRing> rings;
	auto add = [&](float inner, float outer, Color color) {
		rings.push_back({ radius - inner + edge, color });
		rings.push_back({ radius - outer, color });
	};
	rings.push_back({ radius - 5.4f * pixel, background });
	add(5.4f * pixel, 4.4f * pixel, ink);
	add(4.4f * pixel, 3.4f * pixel, light);
	add(3.4f * pixel, 1.6f * pixel, metal);
	add(1.6f * pixel, edge, ink);
	rings.push_back({ radius, Color(0, 0, 0, 0) });

	return rings;
}

VRHudAreas getVRHudAreas() {
	
	VRHudAreas areas;
	areas.hudScale = g_hudRoot.getScale();
	areas.mapScale = minSizeRatio();
	
	if(ARXmenu.mode() != Mode_InGame) {
		return areas;
	}
	
	if(config.vr.showHud) {
		// Debugging: the whole interface in front, as on a monitor
		areas.screen = g_size;
		return areas;
	}
	
	// The bookmarks stick out of the book
	Rectf book = g_playerBook.getArea();
	areas.bookMargin = 24.f * g_hudRoot.getScale() / getHudDetail();
	book = Rectf(book.left - areas.bookMargin, book.top - areas.bookMargin,
	             book.right + areas.bookMargin, book.bottom + areas.bookMargin);
	areas.bookWidth = toPixels(book).width();
	if(player.Interface & INTER_PLAYERBOOK) {
		areas.book = toPixels(book); // Held in a hand (see VRSystem::updateBookPanel)
	}
	if(g_note.isOpen()) {
		areas.note = toPixels(g_note.area()); // Held in a hand like the book (user request)
	}
	if(g_secondaryInventoryHud.isVisible()) {
		// Without the slide-in animation, which moves the contents instead
		Rectf container = g_secondaryInventoryHud.rect();
		container.move(-container.left, 0.f);
		const Entity * owner = g_secondaryInventoryHud.container();
		areas.otherInventory = toPixels(container);
		if(owner && (owner->ioflags & IO_NPC)) {
			areas.loot = toPixels(container);
			areas.lootEntity = owner;
		} else {
			areas.screen = merge(areas.screen, toPixels(container));
		}
	}
	
	areas.subtitles = ARX_SPEECH_GetSubtitleArea();
	if(pTextManage && !pTextManage->Empty()) {
		// The name of an object pointed at in the world (see manageEntityDescription) is shown above it
		if(FlyingOverIO && FlyingOverIO->show == SHOW_FLAG_IN_SCENE && notification_area().empty()) {
			areas.label = pTextManage->area();
			areas.labelEntity = FlyingOverIO;
		} else {
			areas.info = pTextManage->area();
		}
	}
	if(Rect notifications = notification_area(); !notifications.empty()) {
		areas.info = areas.info.empty() ? notifications : (areas.info | notifications);
	}
	
	bool cinematic = !cinematicIsStopped() || cinematicBorder.isActive();
	if(cinematic || player.lifePool.current <= 0.f) {
		return areas;
	}
	
	if(player.Interface & INTER_LIFE_MANA) {
		// Next to each other in VR (see HudRoot::draw), in one circle
		areas.gauges = toIconArea(g_hudRoot.healthGaugeArea() | g_hudRoot.manaGaugeArea());
		areas.equipment = toIconArea(g_hudRoot.damagedEquipmentIconArea());
	}
	areas.strength = toIconArea(g_hudRoot.strengthArea());
	areas.stealth = toIconArea(g_hudRoot.stealthArea());
	areas.changeLevel = toIconArea(g_hudRoot.changeLevelArea());
	// The runes being drawn were seen in the mini map panel while it was at the top right (next to them)
	areas.runes = toPixels(g_hudRoot.memorizedRunesArea());
	if(!(player.Interface & INTER_COMBATMODE) && (player.Interface & INTER_MINIBACK)) {
		areas.levelUp = toIconArea(g_hudRoot.levelUpArea()); // Only drawn then
	}
	if(player.Interface & (INTER_INVENTORY | INTER_INVENTORYALL)) {
		areas.inventory = toPixels(g_playerInventoryHud.openArea());
		// With the purse above it (see HudRoot::draw), to select gold to give (user request)
		areas.inventory = merge(areas.inventory, getVRPurseArea());
	}
	
	if(SHOW_INGAME_MINIMAP && !BLOCK_PLAYER_CONTROLS && !(player.Interface & INTER_PLAYERBOOK)) {
		areas.map = MiniMap::playerMiniMapArea();
	}
	
	return areas;
}
