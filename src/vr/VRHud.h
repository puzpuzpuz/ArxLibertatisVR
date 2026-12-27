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

#ifndef ARX_VR_VRHUD_H
#define ARX_VR_VRHUD_H

#include <vector>

#include "graphics/Color.h"
#include "math/Rectangle.h"

class Entity;
class TextureContainer;

/*!
 * Areas of the virtual screen (window pixels, top-left origin) that are shown separately in VR while in-game:
 * the gauges on the off hand wrist, the inventory extending from it, the mini map on the main hand wrist and the
 * remaining 2D interface (book, notes, containers) as a panel in front of the player. The rest of the HUD is not
 * shown. Empty rectangles are not shown.
 */
struct VRHudAreas {

	Rect screen;    //!< Containers and other open interfaces, in front
	Rect book;      //!< The book (with its bookmarks), held in a hand
	Rect note;      //!< An open note (or in-game book), held in a hand like the book
	int bookWidth = 0; //!< Width the book (with its bookmarks) has or would have: the scale of a held note
	Rect gauges;    //!< Health and mana gauges, next to each other
	Rect equipment; //!< Damaged equipment icons (weapon and armor status)
	Rect strength;  //!< Strength for the next hit, while it comes back (shown in the lower middle of the view)
	Rect stealth;   //!< Stealth icon, while hidden (shown in the lower left of the view)
	Rect levelUp;   //!< Level up icon, while there are points to allocate
	Rect changeLevel; //!< Stairs icon, while the player can change level by jumping (see hasWalkedIntoNextLevel)
	Rect inventory; //!< Player inventory, while open
	Rect map;       //!< Mini map
	Rect runes;     //!< Runes of the spell being drawn (main hand wrist)
	Rect loot;      //!< Inventory of a dead NPC, shown lying on the body
	Rect otherInventory; //!< Inventory of a container or a dead NPC, wherever it is shown (pointed without a beam)
	Rect subtitles; //!< Subtitles of in-game cutscenes, below the view
	Rect info;      //!< Names of pointed objects and notifications (top of the screen), above the view
	Rect label;     //!< Name of the pointed object in the world, shown above it
	const Entity * labelEntity = nullptr; //!< The pointed object
	const Entity * lootEntity = nullptr; //!< The dead NPC

	float hudScale = 1.f; //!< Screen pixels per interface pixel of the gauges and the inventory
	float mapScale = 1.f; //!< Screen pixels per interface pixel of the mini map
	float bookMargin = 0.f; //!< Screen pixels around the cover of the book, for its bookmarks

};

//! \return the areas laid out by the interface drawn in this frame
[[nodiscard]] VRHudAreas getVRHudAreas();

//! \return the gold purse above the open inventory while there is gold (tapped to select gold to give), else empty
[[nodiscard]] Rect getVRPurseArea();

/*!
 * \return true if an item held in the hand can be dropped at this interface position: the open player inventory, an
 *         open container or shop, or the book (equipment)
 */
[[nodiscard]] bool isVRItemDropArea(Vec2s pos);

//! The color of a round backing at a distance from its center, blended to the next one
struct VRBackingRing {
	float radius;
	Color color;
};

/*!
 * The round backings of the icons at the wrist and in the menus at the hands: a plain color, with cel shading in a metal
 * ring between ink lines
 *
 * \param radius the size of the backing, in any unit
 * \param pixel the size of an interface pixel in that unit, for the width of the ring
 * \param edge the width of the soft edges
 *
 * \return the rings from the inside to the outside, everything inside of the first one has the same color
 */
[[nodiscard]] std::vector<VRBackingRing> getVRBackingRings(float radius, float pixel, float edge, Color background);

//! \return the icon of the purse, shown at the end of the pointer while gold is selected to give
[[nodiscard]] TextureContainer * getVRGoldIcon();

#endif // ARX_VR_VRHUD_H
