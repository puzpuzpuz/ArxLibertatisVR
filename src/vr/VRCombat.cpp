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

#include "vr/VRCombat.h"

#include <algorithm>
#include <sstream>
#include <string_view>
#include <vector>

#include <boost/algorithm/string/predicate.hpp>

#include <glm/glm.hpp>

#include "animation/AnimationRender.h"
#include "core/Config.h"
#include "core/Core.h"
#include "core/GameTime.h"
#include "game/Damage.h"
#include "game/Entity.h"
#include "game/EntityManager.h"
#include "game/Equipment.h"
#include "game/Inventory.h"
#include "game/NPC.h"
#include "game/Player.h"
#include "game/npc/Dismemberment.h"
#include "graphics/GraphicsTypes.h"
#include "graphics/Math.h"
#include "graphics/particle/ParticleEffects.h"
#include "graphics/particle/ParticleTextures.h"
#include "graphics/particle/Spark.h"
#include "gui/Menu.h"
#include "gui/Speech.h"
#include "io/log/Logger.h"
#include "math/Random.h"
#include "math/RandomVector.h"
#include "physics/Collisions.h"
#include "physics/ItemPhysics.h"
#include "physics/Projectile.h"
#include "scene/LinkedObject.h"
#include "scene/GameSound.h"
#include "scene/Interactive.h"
#include "scene/Object.h"
#include "script/Script.h"
#include "vr/VRBody.h"
#include "vr/VRBodyTracking.h"
#include "vr/VRCamera.h"
#include "vr/VRControls.h"
#include "vr/VREnemyTiming.h"
#include "vr/VRGrab.h"
#include "vr/VRParry.h"
#include "vr/VRSwing.h"
#include "vr/VRSystem.h"

namespace {

using vr::Swing;

const float HardHitSpeed = 2.5f;     // m/s for wear and sounds when the weapon hits walls and objects
//! When the weapon touches something: slower is resting or pushing it against the target, not hitting
const float StrikeContactSpeed = 2.f; // m/s

vr::StrikeWindow g_strikeWindow;
vr::PullBack g_pullBack;
vr::StrikeRecovery g_recovery;
std::vector<EntityHandle> g_struck; // What the current swing of the weapon hit, each target only once
vr::ArmSpeed g_armSpeed;       // Of the held weapon
vr::ParryTiming g_parryTiming; // Of the held weapon
vr::Riposte g_riposte;
vr::ShieldMotion g_shieldMotion;
Vec3f g_tipMotion(0.f); // Of the held weapon in this frame (tracking space, m)

//! What is known of an enemy that fights the player
struct Attacker {
	EntityHandle npc;
	vr::EnemyBlade blade;
	bool guarded = false; // The weapon of the player was in the way of this blow
};
std::vector<Attacker> g_attackers;

Attacker & getAttacker(const Entity & npc) {
	const EntityHandle handle = npc.index();
	for(Attacker & attacker : g_attackers) {
		if(attacker.npc == handle) {
			return attacker;
		}
	}
	Attacker & attacker = g_attackers.emplace_back();
	attacker.npc = handle;
	return attacker;
}

vr::NoticedStrike g_noticedStrike;  // What the enemies see of the strikes
bool g_striking = false;            // The player strikes in this frame, with either hand
XrTime g_poseTime = 0; // Of the controller poses in the last frame
bool g_weaponWasDrawn = false; // In the last frame: the swings are those of the weapon tip, not of the fists
EntityHandle g_drawnWeapon;    // Weapon tracked in the last frame
VRHand g_drawnHand = VRHandCount; // Hand holding the weapon in the last frame

float getWeaponStrikeTime() {
	return vr::StrikeRecovery::WeaponStrikeTime + toS(player.Full_AimTime);
}

//! The swing of the last strike, for the log
struct StrikeInfo {
	float peakSpeed = 0.f;
	float distance = 0.f;
	float swingRatio = 0.f; // Without the recovery
	float maxRatio = 0.f;   // Of the recovery
	bool riposte = false;
};
StrikeInfo g_lastStrike;

/*!
 * The blade of the held weapon in the world, this frame and the last, so that the hits of a swing are where the blade
 * really crossed the body, also between two frames (see getVRBladeSweep)
 */
struct BladeSweep {
	bool current = false;  // Updated this frame
	bool previous = false; // Updated the last frame too
	Vec3f base[2];         // The grip: last frame, this frame
	Vec3f tip[2];          // The point of the weapon farthest from the grip
};
BladeSweep g_bladeSweep;

Swing g_swings[VRHandCount];

VRHand mainHand() {
	return config.vr.leftHanded ? VRHandLeft : VRHandRight;
}

VRHand secondaryHand() {
	return config.vr.leftHanded ? VRHandRight : VRHandLeft;
}

/*!
 * The equipped weapon once it is in a hand of the player model (after the draw animation), or nullptr
 *
 * The game always puts it into the right hand: drawn with the left hand (see VRControls) it is moved to the left hand.
 */
Entity * getHeldWeapon() {

	Entity * weapon = entities.get(player.equiped[EQUIP_SLOT_WEAPON]);
	Entity * io = entities.player();
	if(!weapon || !weapon->obj || !io || !io->obj) {
		return nullptr;
	}

	const VertexId right = io->obj->fastaccess.primary_attach;
	const VertexId left = io->obj->fastaccess.left_attach;
	VertexId held;
	for(const EERIE_LINKED & link : io->obj->linked) {
		if(link.io == weapon && link.lidx && (link.lidx == right || link.lidx == left)) {
			held = link.lidx;
			break;
		}
	}
	if(!held) {
		return nullptr;
	}

	VertexId wanted = (getVRWeaponHand() == VRHandLeft) ? left : right;
	if(wanted && held != wanted) {
		linkEntities(*io, (wanted == left) ? "left_attach" : "primary_attach", *weapon, "primary_attach");
	}

	return weapon;
}

//! Distance from the grip of an object to its farthest vertex (the blade length), in object units (cm)
float getReach(const EERIE_3DOBJ & object) {
	VertexId attach = object.fastaccess.primary_attach;
	float reach = 0.f;
	if(attach && size_t(attach) < object.vertexlist.size()) {
		const Vec3f origin = object.vertexlist[attach].v;
		for(const EERIE_VERTEX & vertex : object.vertexlist) {
			reach = std::max(reach, glm::distance(vertex.v, origin));
		}
	}
	return reach;
}

/*!
 * Strike ratio (damage multiplier) of a swing now: as hard as the swing, limited by the last hits
 *
 * \param ratio Of the swing alone
 */
float limitStrikeRatio(const Swing & swing, float ratio) {
	g_lastStrike.peakSpeed = swing.peakSpeed;
	g_lastStrike.distance = swing.distance;
	g_lastStrike.swingRatio = ratio;
	g_lastStrike.maxRatio = g_recovery.getMaxRatio();
	g_lastStrike.riposte = false;
	return std::min(g_lastStrike.swingRatio, g_lastStrike.maxRatio);
}

void strikeSpeak(Entity & io) {

	// Like the game: only strong strikes shout
	if(player.m_strikeAimRatio <= 0.8f) {
		return;
	}

	std::string_view speech = io.strikespeech;
	Entity * weapon = entities.get(player.equiped[EQUIP_SLOT_WEAPON]);
	if(weapon && !weapon->strikespeech.empty()) {
		speech = weapon->strikespeech;
	}

	ARX_SPEECH_AddSpeech(io, speech, ANIM_TALK_NEUTRAL, ARX_SPEECH_FLAG_NOTEXT);
}

void resetSwings() {
	for(Swing & swing : g_swings) {
		swing = Swing();
	}
	g_strikeWindow.clear();
	g_pullBack.release();
	g_struck.clear();
	g_bladeSweep = BladeSweep();
	g_armSpeed = vr::ArmSpeed();
	g_parryTiming = vr::ParryTiming();
	g_tipMotion = Vec3f(0.f);
}

std::string_view strikeName(WeaponType type) {
	switch(type) {
		case WEAPON_DAGGER: return "dagger";
		case WEAPON_1H: return "1h";
		case WEAPON_2H: return "2h";
		default: return "bare";
	}
}

//! Damage factor of the player's attack without the bonus of the equipped weapon, for punches while it is sheathed
float getBareHandRatio() {

	Entity * weapon = entities.get(player.equiped[EQUIP_SLOT_WEAPON]);
	float attack = player.m_miscFull.damages;
	if(!weapon || !(weapon->ioflags & IO_ITEM) || !weapon->_itemdata->equipitem || attack <= 0.f) {
		return 1.f;
	}

	const IO_EQUIPITEM_ELEMENT & bonus = weapon->_itemdata->equipitem->elements[IO_EQUIPITEM_ELEMENT_Damages];
	float bare = attack - bonus.value;
	if(bonus.flags.has(IO_ELEMENT_FLAG_PERCENT)) {
		bare = attack / (1.f + bonus.value * 0.01f);
	}

	return glm::clamp(bare / attack, 0.05f, 1.f);
}

void startStrike(Entity & io, WeaponType type, VRHand hand) {
	/*
	 * The game plays the hit sound and wears the weapon once per strike that touches a wall or an object (isHit).
	 * In VR the weapon touches walls much more often (it rests on them, and any fast movement is a swing): this only
	 * counts once the swing is fast, see updateWeaponSwing.
	 */
	io.isHit = true;
	SendIOScriptEvent(nullptr, &io, SM_STRIKE, strikeName(type));
	g_vr->getInput().vibrate(hand, 0.1f, 0.02f);
}

/*!
 * A strike lands: heavy hits shout and shake harder
 *
 * \param glanced The armor turned it aside (see g_vrStrikeGlanced): only a dull tick, so that it feels like no real hit
 * \param riposte It was the hit after a parry: feels like the hardest one
 */
void landStrike(Entity & io, VRHand hand, bool glanced, bool riposte) {
	if(glanced) {
		g_vr->getInput().vibrate(hand, 0.3f, 0.04f);
		return;
	}
	strikeSpeak(io);
	float strength = riposte ? 1.f : player.m_strikeAimRatio;
	g_vr->getInput().vibrate(hand, 0.5f + 0.5f * strength, 0.08f + 0.1f * strength);
}

/*!
 * A weapon in a hand as a line in the world, where it was drawn: from the grip to the point farthest from it
 *
 * \return false if the weapon has no place for the hand
 */
bool getWeaponLine(const Entity & weapon, Vec3f & base, Vec3f & tip) {
	
	const EERIE_3DOBJ & obj = *weapon.obj;
	VertexId attach = obj.fastaccess.primary_attach;
	if(!attach || size_t(attach) >= obj.vertexlist.size()
	   || obj.vertexWorldPositions.size() != obj.vertexlist.size()) {
		return false;
	}
	
	VertexId farthest = attach;
	float reach = 0.f;
	for(VertexId vertex : obj.vertexlist.handles()) {
		float distance = arx::distance2(obj.vertexlist[vertex].v, obj.vertexlist[attach].v);
		if(distance > reach) {
			reach = distance;
			farthest = vertex;
		}
	}
	
	base = obj.vertexWorldPositions[attach].v;
	tip = obj.vertexWorldPositions[farthest].v;
	return true;
}

void updateBladeSweep(const Entity & weapon) {
	
	Vec3f base, tip;
	if(!getWeaponLine(weapon, base, tip)) {
		g_bladeSweep = BladeSweep();
		return;
	}
	
	g_bladeSweep.previous = g_bladeSweep.current;
	g_bladeSweep.base[0] = g_bladeSweep.base[1];
	g_bladeSweep.tip[0] = g_bladeSweep.tip[1];
	g_bladeSweep.base[1] = base;
	g_bladeSweep.tip[1] = tip;
	g_bladeSweep.current = true;
}

//! \return the part of its strike ratio that a hit takes from the strength
float getStrikeCost(bool glanced) {
	return glanced ? vr::StrikeRecovery::GlanceCost : 1.f;
}

//! Which way the player faces now
vr::Facing getFacing(const glm::mat3x3 & head) {
	vr::Facing facing;
	facing.chest = angleToVectorXZ(player.angle.getYaw());
	// Also when looking down or up, see BodyTracking::headHeading
	const Vec3f forward = head * Vec3f(0.f, 0.f, 1.f);
	const Vec3f down = head * Vec3f(0.f, 1.f, 0.f);
	const Vec3f horizontal = (forward - down * forward.y) * Vec3f(1.f, 0.f, 1.f);
	facing.head = (glm::length(horizontal) > 0.001f) ? glm::normalize(horizontal) : facing.chest;
	return facing;
}

/*!
 * How fast the arm moves the held weapon, see vr::ArmSpeed
 *
 * \param tip Of the weapon (tracking space, m)
 */
float updateArmSpeed(VRHand hand, const Vec3f & tip, float dt) {
	
	vr::BodyObservation user;
	Vec3f eyes;
	glm::mat3x3 head;
	if(!getVRTrackedHeadPose(user.head, user.orientation) || !getVRHeadPose(eyes, head)) {
		g_armSpeed = vr::ArmSpeed();
		return 0.f;
	}
	
	const VRHand other = (hand == VRHandLeft) ? VRHandRight : VRHandLeft;
	const VRHandState & otherState = g_vr->getInput().getHand(other);
	
	float offset = 0.f;
	vr::ArmSpeed::Pose pose;
	pose.tip = tip;
	pose.neck = vr::BodyTracking::neck(user);
	pose.heading = vr::BodyTracking::headHeading(user);
	pose.headTurn = vr::getHeadTurn(getFacing(head));
	pose.otherHand = otherState.grip.position;
	pose.otherHandFree = otherState.grip.valid && !getVRWeaponHandleOffset(other, offset);
	return g_armSpeed.update(dt, pose);
}

void updateWeaponSwing(Entity & io, Entity & weapon, WeaponType type, float dt) {

	const VRHand hand = getVRWeaponHand(); // The hand holding the weapon
	const VRHandState & state = g_vr->getInput().getHand(hand);
	Swing & swing = g_swings[hand];
	if(!state.grip.valid) {
		swing = Swing();
		g_strikeWindow.clear();
		g_pullBack.release();
		g_struck.clear();
		g_bladeSweep = BladeSweep();
		g_armSpeed = vr::ArmSpeed();
		g_parryTiming.update(dt, 0.f);
		return;
	}
	
	updateBladeSweep(weapon);

	// Near the tip of the blade, which points through the fist (OpenXR grip: -z)
	float reach = getReach(*weapon.obj) * weapon.scale * 0.8f / (100.f * config.vr.worldScale);
	Vec3f tip = state.grip.position + state.grip.orientation * (config.vr.handOffset + Vec3f(0.f, 0.f, -reach));

	Vec3f motion = swing.tracked ? tip - swing.previous : Vec3f(0.f);
	bool started = updateSwing(swing, tip, dt);
	g_parryTiming.update(dt, updateArmSpeed(hand, tip, dt));
	g_tipMotion = motion;
	if(started) {
		g_struck.clear();
		g_strikeWindow.clear(); // The strike before is no backswing for this one
	}
	if(g_pullBack.isStuck()) {
		g_pullBack.update(motion, started, isVRBladeInNPC());
	}
	if(g_pullBack.isPullBack(motion)) {
		g_strikeWindow.clear();
	} else if(dt > 0.f) {
		g_strikeWindow.add(dt, glm::length(motion), swing.speed);
	}
	if(!swing.active || swing.parried) {
		return;
	}
	if(!swing.armed) {
		if(!g_strikeWindow.isBackswing()) {
			return; // No backswing yet: not a strike (no damage, wear, sparks or sounds)
		}
		swing.armed = true;
		startStrike(io, type, hand);
		ARX_PLAYER_Remove_Invisibility(); // Like the strikes of the game, also if it hits nothing
	}
	g_striking = true;
	if(swing.speed < StrikeContactSpeed) {
		return; // Slowing down at the end of the swing: touching, not hitting
	}

	// A hard swing that did not start against a wall: its first contact with a wall or an object counts
	if(!swing.hard && swing.speed > HardHitSpeed && !isVRWeaponInWall(hand)) {
		swing.hard = true;
		io.isHit = false;
	}

	player.m_strikeAimRatio = limitStrikeRatio(swing, vr::getStrikeRatio(swing, vr::getWeaponSwingScale(reach)));
	// Damage once per swing, then only the effects (sparks, blood) like the game
	const size_t struckBefore = g_struck.size();
	const bool riposteBefore = g_riposte.isReady();
	g_vrStrikeGlanced = false;
	const bool hit = ARX_EQUIPMENT_Strike_Check(&io, &weapon, player.m_strikeAimRatio, swing.hit ? 1 : 0, EntityHandle(),
	                                            &g_struck);
	if(hit && !swing.hit) {
		swing.strike(motion);
		g_pullBack.strike(motion);
		g_parryTiming.spend();
		g_recovery.strike(player.m_strikeAimRatio * getStrikeCost(g_vrStrikeGlanced), getWeaponStrikeTime());
		landStrike(io, hand, g_vrStrikeGlanced, riposteBefore && !g_riposte.isReady());
	} else if(g_struck.size() > struckBefore) {
		swing.touch(motion); // An object: this swing can still hit an enemy, but slashing back is the next one
	}

}

/*!
 * A punch lands (with the fist, or with an object held in the hand): the game's punch damage
 *
 * \param target   What is hit, if known
 * \param position Where
 * \param material What hits it (the fist is flesh)
 * \return true if it hit
 */
bool landPunch(Entity & io, VRHand hand, Swing & swing, Entity * target, const Vec3f & position, Material material) {

	// Like the game: charging a punch only matters for objects and the shout, NPCs take the full damage of any punch
	const float ratio = limitStrikeRatio(swing, vr::getPunchRatio(swing));
	player.m_strikeAimRatio = std::min(vr::getStrikeRatio(swing, vr::FistSwing), ratio);
	float damage = (player.m_miscFull.damages + 1.f) * player.m_strikeAimRatio;
	bool hit = false;
	const bool riposteBefore = g_riposte.isReady();
	g_vrStrikeGlanced = false;
	g_playerPunching = true; // Smashes limbs like a blunt weapon (see ARX_NPC_TryToCutSomething)
	if(entities.get(player.equiped[EQUIP_SLOT_WEAPON])) {
		// The weapon is in its sheath: punch without its damage bonus (the game's punches use the full attack)
		if(target && (target->ioflags & IO_NPC)) {
			ARX_PLAYER_Remove_Invisibility();
			Vec3f at = position;
			ARX_EQUIPMENT_ComputeDamages(&io, target, getBareHandRatio() * ratio, &at);
			hit = true;
		}
	} else if(target && (target->ioflags & IO_NPC)) {
		/*
		 * The NPC hit, with where it was hit: tryToDoDamage gives no position, a part was cut off where the NPC stands
		 * (a leg smashed by a punch at the head, user).
		 */
		ARX_PLAYER_Remove_Invisibility();
		Vec3f at = position;
		ARX_EQUIPMENT_ComputeDamages(&io, target, ratio, &at);
		hit = true;
	} else {
		hit = tryToDoDamage(position, damage, 40.f, io, ratio);
		if(hit) {
			ARX_PLAYER_Remove_Invisibility();
		}
	}
	g_playerPunching = false;
	if(!hit) {
		return false;
	}

	swing.hit = true;
	g_recovery.strike(ratio * getStrikeCost(g_vrStrikeGlanced), vr::StrikeRecovery::PunchTime);
	if(!g_vrStrikeGlanced) {
		ParticleSparkSpawnContinous(position, unsigned(damage), Color3f(0.45f, 0.1f, 0.f).toRGB());
		if(target) {
			ARX_SOUND_PlayCollision(target->material, material, 1.f, 1.f, position, nullptr);
		}
	}
	landStrike(io, hand, g_vrStrikeGlanced, riposteBefore && !g_riposte.isReady());
	return true;
}

//! Enemies react to swings of a hand that are as fast as a normal punch, not to every movement of it
void noteBareStrike(const Swing & swing) {
	g_striking = g_striking || (swing.active && swing.peakSpeed >= vr::PunchFullSpeed);
}

/*!
 * Striking with an object held in a hand (a chair, a bottle): a punch, when the object runs into a living NPC during
 * a swing of the hand (see physics::takeHeldItemNpcHit: its real shape against the bones of the NPC)
 */
void updateHeldItemSwing(Entity & io, VRHand hand, Entity & item, float dt) {

	const VRHandState & state = g_vr->getInput().getHand(hand);
	Swing & swing = g_swings[hand];

	EntityHandle npc;
	Vec3f position;
	bool touched = physics::takeHeldItemNpcHit(item, npc, position); // Taken every frame: no old hits later

	if(!state.grip.valid) {
		swing = Swing();
		return;
	}

	if(updateSwing(swing, state.grip.position, dt)) {
		startStrike(io, WEAPON_BARE, hand);
	}
	noteBareStrike(swing);
	if(!swing.active || swing.hit || !touched) {
		return;
	}

	Entity * target = entities.get(npc);
	if(!target || !(target->ioflags & IO_NPC) || target->_npcdata->lifePool.current <= 0.f) {
		return;
	}

	/*
	 * Like a punch, however wide and fast the object is swung (a goblin died of one hit with a stool, two punches,
	 * user). And not again at once: the object stays against the NPC after the hit, the hand jerking there started new
	 * swings.
	 */
	const GameDuration HeldItemHitInterval = 500ms;
	static GameInstant lastHit[VRHandCount];
	// After the last hit, not before it: loading a save turns the game time back (no hit at all for as long as the
	// last game went on, user)
	GameDuration sinceHit = g_gameTime.now() - lastHit[hand];
	if(sinceHit >= 0 && sinceHit < HeldItemHitInterval) {
		swing.hit = true;
		return;
	}

	Material material = (item.material != MATERIAL_NONE) ? item.material : MATERIAL_WOOD;
	if(landPunch(io, hand, swing, target, position, material)) {
		lastHit[hand] = g_gameTime.now();
	}
}

//! The movement of a hand in this frame, in the game world, without walking and turning
Vec3f getWorldMotion(const Vec3f & position, const Vec3f & motion) {
	Vec3f from;
	Vec3f to;
	if(!trackingPointToWorld(position - motion, from) || !trackingPointToWorld(position, to)) {
		return Vec3f(0.f);
	}
	return to - from;
}

void updateFistSwings(Entity & io, float dt) {

	for(size_t i = 0; i < VRHandCount; i++) {

		const VRHand hand = VRHand(i);
		const VRHandState & state = g_vr->getInput().getHand(hand);
		Swing & swing = g_swings[i];
		if(!state.grip.valid) {
			swing = Swing();
			continue;
		}

		/*
		 * Only a fist punches, in and outside of the combat mode: grip and trigger held together (user request: swinging
		 * the open hand hit NPCs by accident), and not holding an object. The fist does not grab, click or cast (see
		 * VRGrab, VRSystem, VRControls). The grip in the world is also a game click, which the game may take as a drag
		 * (isVRGrabbing): only objects really held count.
		 */
		bool holding = (hand == mainHand()) ? isVRGrabbingDirectly() : isVROffHandGrabbing();
		if(Entity * item = getVRHeldEntity(hand); item && !g_vr->isBookInHand()) {
			updateHeldItemSwing(io, hand, *item, dt); // Strikes with what it holds are punches
			continue;
		}
		bool free = isVRFist(hand) && !holding && !g_vr->isBookInHand(); // The book needs both hands
		Vec3f motion = swing.tracked ? state.grip.position - swing.previous : Vec3f(0.f);
		if(updateSwing(swing, state.grip.position, dt)) {
			if(free) {
				startStrike(io, WEAPON_BARE, hand);
			} else {
				swing.hit = true; // No punch in this swing
			}
		}
		if(free) {
			noteBareStrike(swing);
		}
		if(!swing.active || swing.hit || !free) {
			continue;
		}

		VertexId fist = (hand == mainHand()) ? io.obj->fastaccess.primary_attach : io.obj->fastaccess.left_attach;
		if(!fist) {
			continue;
		}

		// Like the game's punches
		Sphere sphere;
		sphere.origin = io.obj->vertexWorldPositions[fist].v;
		sphere.radius = 15.f;
		Entity * target = nullptr;
		if(!CheckAnythingInSphere(sphere, &io, 0, &target)) {
			continue;
		}

		Vec3f towards = (target ? target->pos : sphere.origin) - io.pos;
		towards.y = 0.f;
		if(!vr::updatePunch(swing, getWorldMotion(state.grip.position, motion), towards)) {
			continue;
		}

		landPunch(io, hand, swing, target, sphere.origin, MATERIAL_FLESH);

	}

}

/*
 * Archery: the hand without the bow takes an arrow near the bow, holding its trigger draws the string by pulling the
 * hand back, releasing it shoots along the line from that hand through the bow (the game's own launch: arrows from the
 * inventory, damage, poison, the draw ratio for the speed and gravity)
 */
struct Archery {
	bool nocked = false;  // An arrow is in the string hand
	bool drawing = false; // The trigger pulls the string
	float startDistance = 0.f; // m between the hands when the draw started
	float pulseTime = 0.f;
};

Archery g_archery;

const float NockDistance = 0.3f;  // m between the hands to take an arrow and start drawing
const float PutAwayDistance = 0.45f; // m between the hands to put the arrow away while not drawing
const float FullDraw = 0.55f;    // m pulled back for the full draw

VRHand stringHand() {
	return (getVRWeaponHand() == VRHandLeft) ? VRHandRight : VRHandLeft;
}

VertexId getArrowAttach() {
	VertexId attach = getNamedVertex(arrowobj.get(), "attach");
	return attach ? attach : arrowobj->origin;
}

//! The tip of the arrow: its hit point farthest from the nock, like the game
VertexId getArrowTip(VertexId attach) {

	VertexId tip;
	float farthest = 0.f;
	for(const EERIE_ACTIONLIST & action : arrowobj->actionlist) {
		if(!boost::starts_with(action.name, "hit_")) {
			continue;
		}
		float distance = arx::distance2(arrowobj->vertexlist[attach].v, arrowobj->vertexlist[action.idx].v);
		if(distance > farthest) {
			tip = action.idx;
			farthest = distance;
		}
	}
	if(tip) {
		return tip;
	}

	for(VertexId vertex : arrowobj->vertexlist.handles()) {
		float distance = arx::distance2(arrowobj->vertexlist[attach].v, arrowobj->vertexlist[vertex].v);
		if(vertex != VertexId(0) && distance > farthest) {
			tip = vertex;
			farthest = distance;
		}
	}
	return tip ? tip : attach;
}

void dropArrow(Entity & io) {
	if(arrowobj) {
		EERIE_LINKEDOBJ_UnLinkObjectFromObject(io.obj, arrowobj.get());
	}
	g_archery = Archery();
}

//! Shoot the nocked arrow from the bow along a direction, like the game does when the bow string is released
void shootArrow(Entity & io, const Vec3f & position, const Vec3f & direction, float ratio) {

	dropArrow(io);

	ARX_PLAYER_Remove_Invisibility();
	SendIOScriptEvent(nullptr, &io, SM_STRIKE, "bow");
	player.m_bowAimRatio = ratio;
	player.m_strikeAimRatio = ratio;

	Entity * quiver = getInventoryItemWithLowestDurability("arrows", 1.f);
	float poisonous = 0.f;
	if(quiver) {
		poisonous = quiver->poisonous;
		if(quiver->poisonous_count > 0) {
			quiver->poisonous_count--;
			if(quiver->poisonous_count <= 0) {
				quiver->poisonous = 0;
			}
		}
		ARX_DAMAGES_DurabilityLoss(quiver, 1.f);
		if(ValidIOAddress(quiver) && quiver->durability <= 0.f) {
			ARX_INTERACTIVE_DestroyIOdelayed(quiver);
		}
	}

	if(!arrowobj || arrowobj->vertexlist.size() < 2) {
		return;
	}

	// The arrow model points along its tip
	VertexId attach = getArrowAttach();
	VertexId tip = getArrowTip(attach);
	glm::quat quat = glm::inverse(getProjectileQuatFromVector(arrowobj->vertexlist[tip].v
	                                                          - arrowobj->vertexlist[attach].v));

	float velocity = std::max(ratio + 0.3f, 0.9f);
	float gravity = 0.0002f * glm::clamp(1.f - ratio, 0.f, 1.f); // Not fully drawn arrows drop
	float weaponDamage = getEquipmentBaseModifier(IO_EQUIPITEM_ELEMENT_Damages);
	float damages = weaponDamage * (1.f + (player.m_skillFull.projectile + player.m_attributeFull.dexterity) * 0.02f);

	ARX_THROWN_OBJECT_Throw(EntityHandle_Player, position, direction * velocity, gravity, arrowobj.get(), attach, quat,
	                        damages, poisonous);
}

void updateArchery(Entity & io, float dt) {

	const VRHand bowHand = getVRWeaponHand();
	const VRHand hand = stringHand();
	const VRHandState & bow = g_vr->getInput().getHand(bowHand);
	const VRHandState & string = g_vr->getInput().getHand(hand);
	if(!bow.grip.valid || !string.grip.valid || !arrowobj) {
		return;
	}

	float distance = glm::distance(string.grip.position, bow.grip.position);
	if(!getInventoryItemWithLowestDurability("arrows", 1.f)) {
		if(g_archery.nocked) {
			dropArrow(io); // No arrows left
		}
		return;
	}

	// Take an arrow with the free hand near the bow
	auto attachArrow = [&]() {
		EERIE_LINKEDOBJ_LinkObjectToObject(io.obj, arrowobj.get(),
		                                   (hand == VRHandLeft) ? "left_attach" : "primary_attach", "attach");
	};
	if(!g_archery.nocked) {
		if(distance < NockDistance) {
			attachArrow();
			g_archery.nocked = true;
			g_vr->getInput().vibrate(hand, 0.3f, 0.03f);
		}
		return;
	}

	// The game unlinks the arrow at the end of the bow's draw animation: keep it in the hand
	bool linked = std::any_of(io.obj->linked.begin(), io.obj->linked.end(), [](const EERIE_LINKED & link) {
		return link.obj == arrowobj.get();
	});
	if(!linked) {
		attachArrow();
	}

	// Moving the hand away from the bow without drawing puts the arrow away
	if(!g_archery.drawing && distance > PutAwayDistance) {
		dropArrow(io);
		return;
	}
	
	// Hold the trigger near the bow to grab the string
	if(!g_archery.drawing) {
		if(string.wasPressed(VRButtonTrigger) && distance < NockDistance + 0.05f) {
			g_archery.drawing = true;
			g_archery.startDistance = distance;
			g_archery.pulseTime = 0.f;
			g_vr->getInput().vibrate(hand, 0.4f, 0.03f);
		}
		return;
	}

	// Pull back: the tension rises with the distance, felt as faster and stronger pulses
	float ratio = glm::clamp((distance - g_archery.startDistance) / FullDraw, 0.f, 1.f);
	player.m_bowAimRatio = ratio;
	g_archery.pulseTime -= dt;
	if(g_archery.pulseTime <= 0.f && ratio > 0.05f) {
		g_vr->getInput().vibrate(hand, 0.1f + 0.4f * ratio, 0.02f);
		g_vr->getInput().vibrate(bowHand, 0.05f + 0.2f * ratio, 0.02f);
		g_archery.pulseTime = 0.12f - 0.08f * ratio;
	}

	if(string.isPressed(VRButtonTrigger)) {
		return;
	}

	// Released
	g_archery.drawing = false;
	if(ratio < 0.1f) {
		return; // Hardly drawn: keep the arrow
	}

	// Along the arrow as it is drawn: from just above the drawing hand to its rest on the bow (adjustVRLinkedTransform)
	VertexId stringVertex = (hand == VRHandLeft) ? io.obj->fastaccess.left_attach : io.obj->fastaccess.primary_attach;
	Vec3f bowPosition;
	if(!stringVertex || !getVRArrowRest(bowPosition)) {
		return;
	}
	Vec3f stringPosition = io.obj->vertexWorldPositions[stringVertex].v + getVRArrowRaise();
	if(glm::distance(bowPosition, stringPosition) < 1.f) {
		return;
	}
	Vec3f direction = glm::normalize(bowPosition - stringPosition);
	shootArrow(io, bowPosition + direction * 10.f, direction, ratio);
	g_vr->getInput().vibrate(hand, 0.8f, 0.08f);
	g_vr->getInput().vibrate(bowHand, 0.6f, 0.1f);

}

/*!
 * The lit torch is held in a hand (the game only shows its icon and lights the player position): the off hand, or the
 * main hand while a weapon is drawn in the off hand. Its flame burns at its fire vertex.
 */
EntityHandle g_heldTorch; // The torch linked to a hand
VRHand g_torchHand = VRHandCount; // The hand that took the torch from the belt, VRHandCount: the off hand
bool g_torchStowArmed = false; // The torch hand was away from the hip, see updateTorch
const float TorchStowRadius = 16.f; // cm from the hip joint to the wrist
const float TorchIgniteRadius = 15.f; // cm around the flame

/*!
 * The torch put away at the hip hangs on the belt there, unlit. It stays in the inventory (saved games keep it there)
 * and is drawn at the hip (getVRCarriedItem) until it is taken back with a grip or leaves the inventory.
 * Which torch hangs there, and on which side, is a local script variable of the torch: saved games and level changes
 * keep it, while entity handles change when they are loaded.
 */
EntityHandle g_beltTorch;
VRHand g_beltSide = VRHandLeft;
Vec3f g_beltCentre(0.f);
bool g_beltCentreValid = false;
bool g_beltTaking[VRHandCount] = { }; // The grip that took the torch is still held (not a click or grab)
const float BeltTakeRadius = 15.f; // cm from the wrist to the middle of the torch
const std::string_view BeltVariable = "\xA7vr_on_belt"; // Local long: 0 not on the belt, 1 + the side (VRHand)

void setOnBelt(Entity & torch, long side) {
	SETVarValueLong(torch.m_variables, BeltVariable, side);
}

Entity * getBeltTorch() {

	Entity * torch = entities.get(g_beltTorch);
	if(!torch || GETVarValueLong(torch->m_variables, BeltVariable) <= 0) {
		// After loading a save or changing level: find the torch marked as on the belt again
		torch = nullptr;
		for(Entity & item : entities(IO_ITEM)) {
			if(GETVarValueLong(item.m_variables, BeltVariable) > 0) {
				torch = &item;
				break;
			}
		}
		g_beltTorch = torch ? torch->index() : EntityHandle();
	}
	if(!torch) {
		g_beltCentreValid = false;
		return nullptr;
	}

	if(torch == player.torch || !torch->obj || !torch->obj->fastaccess.fire || torch->owner() != entities.player()
	   || !locateInInventories(torch)) {
		// Taken in hand, dropped, given away... it is no longer on the belt
		setOnBelt(*torch, 0);
		g_beltTorch = EntityHandle();
		g_beltCentreValid = false;
		return nullptr;
	}

	long side = GETVarValueLong(torch->m_variables, BeltVariable) - 1;
	g_beltSide = (side == VRHandRight) ? VRHandRight : VRHandLeft;
	return torch;
}

void updateBeltTorch() {

	for(size_t hand = 0; hand < VRHandCount; hand++) {
		if(!g_vr->getInput().getHand(VRHand(hand)).isPressed(VRButtonGrip)) {
			g_beltTaking[hand] = false;
		}
	}

	Entity * torch = getBeltTorch();
	if(!torch || player.torch) {
		return;
	}
	TransformInfo transform;
	g_beltCentreValid = getVRBeltTransform(g_beltSide, *torch->obj, torch->scale, transform, g_beltCentre);
	if(!g_beltCentreValid) {
		return;
	}

	if(g_vr->isBookInHand()) {
		return; // The hands hold the book
	}

	// A grip near the torch takes it (and lights it) with a hand that holds no weapon
	bool weaponDrawn = (player.Interface & INTER_COMBATMODE) && ARX_EQUIPMENT_GetPlayerWeaponType() != WEAPON_BARE;
	for(size_t i = 0; i < VRHandCount; i++) {
		VRHand hand = VRHand(i);
		Vec3f wrist;
		glm::quat orientation;
		if(!g_vr->getInput().getHand(hand).wasPressed(VRButtonGrip) || (weaponDrawn && getVRWeaponHand() == hand)
		   || isVRHandOnWeaponHandle(hand)
		   || !getVRWristPose(hand, wrist, orientation) || getVRBeltDistance(g_beltCentre, wrist) > BeltTakeRadius) {
			continue;
		}
		setOnBelt(*torch, 0);
		g_beltTorch = EntityHandle();
		g_beltCentreValid = false;
		g_beltTaking[hand] = true;
		g_torchHand = hand;
		g_torchStowArmed = false;
		ARX_PLAYER_ClickedOnTorch(torch); // Equips and lights it
		g_vr->getInput().vibrate(hand, 0.5f, 0.06f);
		return;
	}
}

//! Put the lit torch away, unlit, on the belt on the side of the hand holding it
void hangTorchOnBelt(Entity & torch, VRHand hand) {
	g_torchStowArmed = false;
	g_heldTorch = EntityHandle();
	g_torchHand = VRHandCount;
	ARX_PLAYER_ClickedOnTorch(&torch); // Unequips it into the inventory
	// Only one torch hangs on the belt
	if(Entity * previous = getBeltTorch(); previous && previous != &torch) {
		setOnBelt(*previous, 0);
	}
	setOnBelt(torch, 1 + long(hand));
	g_beltTorch = torch.index();
	g_beltSide = hand;
}

/*!
 * The flame of the torch held in a hand: the game's fire particles (createFireParticles) are drawn larger the closer
 * they are, and a hand is close to the eyes, so the flame took half of the view (user). Smaller and shorter particles.
 */
void createTorchFlame(const Vec3f & position) {

	const float Scale = 0.4f; // Of the game's fire
	for(int i = 0; i < 2; i++) {
		if(Random::getf() >= 0.4f) {
			continue;
		}
		PARTICLE_DEF * pd = createParticle();
		if(!pd) {
			break;
		}
		pd->ov = position;
		pd->move = (Vec3f(2.f, 2.f, 2.f) - Vec3f(4.f, 22.f, 4.f) * arx::randomVec3f()) * Scale;
		pd->size = 7.f * Scale;
		pd->duration = Random::get(500ms, 1500ms);
		pd->m_flags = FIRE_TO_SMOKE | ROTATING;
		pd->tc = g_particleTextures.fire2;
		pd->m_rotation = Random::getf(-0.1f, 0.1f);
		pd->sizeDelta = -8.f * Scale;
		pd->rgb = Color3f(0.71f, 0.43f, 0.29f);
		pd->elapsed = 2ms * -i;
	}
}

//! The hand holding the lit torch: the hand that took it from the belt or the off hand, the other hand while a weapon
//! is drawn in it
VRHand getTorchHand() {
	bool weaponDrawn = (player.Interface & INTER_COMBATMODE) && ARX_EQUIPMENT_GetPlayerWeaponType() != WEAPON_BARE;
	VRHand hand = (g_torchHand < VRHandCount) ? g_torchHand : secondaryHand();
	if(weaponDrawn && getVRWeaponHand() == hand) {
		hand = (hand == VRHandLeft) ? VRHandRight : VRHandLeft;
	}
	return hand;
}

/*!
 * The lit torch is held in a hand (the game only shows its icon and lights the player position), see getTorchHand.
 * Its flame burns at its fire vertex.
 */
void updateTorch(Entity & io) {

	updateBeltTorch();

	// A torch that went out (e.g. a douse spell) is not unlinked by the game: let go of it
	Entity * torch = player.torch;
	if(Entity * held = entities.get(g_heldTorch); held && held != torch) {
		unlinkEntity(*held);
		g_heldTorch = EntityHandle();
	}
	if(!torch || !torch->obj) {
		g_torchStowArmed = false;
		g_torchHand = VRHandCount;
		return;
	}

	VRHand hand = getTorchHand();

	VertexId wanted = (hand == VRHandLeft) ? io.obj->fastaccess.left_attach : io.obj->fastaccess.primary_attach;
	bool linked = false;
	for(const EERIE_LINKED & link : io.obj->linked) {
		if(link.io == torch) {
			linked = (link.lidx == wanted);
			break;
		}
	}
	if(!linked && wanted) {
		// The torch model has no attach vertex: held at its origin
		VertexId attach = getNamedVertex(torch->obj, "primary_attach");
		if(!attach) {
			attach = getNamedVertex(torch->obj, "attach");
		}
		if(!attach) {
			attach = torch->obj->origin;
		}
		if(VertexGroupId group = getGroupForVertex(io.obj, wanted)) {
			unlinkEntity(*torch);
			EERIE_LINKED link;
			link.lidx = wanted;
			link.lgroup = group;
			link.lidx2 = attach;
			link.obj = torch->obj;
			link.io = torch;
			io.obj->linked.push_back(link);
			torch->setOwner(&io);
			g_heldTorch = torch->index();
		}
	}

	// Bringing the torch hand to the hip on its side hangs the torch on the belt there (unlit, in the inventory), once
	// the hand has been away from the hip since the torch was taken
	Vec3f wrist;
	Vec3f hip;
	glm::quat orientation;
	if(getVRWristPose(hand, wrist, orientation) && getVRHipPosition(hand, hip)) {
		float distance = getVRBeltDistance(hip, wrist);
		// Seated the place at the hip is larger (see getVRBeltDistance): a smaller distance is enough, the arm is short
		if(distance > TorchStowRadius + (isVRSeated() ? 8.f : 15.f)) {
			g_torchStowArmed = true;
		} else if(g_torchStowArmed && distance < TorchStowRadius) {
			hangTorchOnBelt(*torch, hand);
			g_vr->getInput().vibrate(hand, 0.5f, 0.06f);
			return;
		}
	}

	VertexId fire = torch->obj->fastaccess.fire;
	if(fire && size_t(fire) < torch->obj->vertexWorldPositions.size()) {
		createTorchFlame(torch->obj->vertexWorldPositions[fire].v);
		// Touching something that can burn (another torch, a candle, a fireplace) with the flame lights it, like fire arrows
		Sphere flame(torch->obj->vertexWorldPositions[fire].v, TorchIgniteRadius);
		igniteLights(flame);
		igniteEntities(flame);
	}
}

//! A faint blue glow (sparkles) around the casting hand while the magic mode is on (see VRSystem::updatePointer)
void updateMagicGlow(const Entity & io) {

	if(!g_vr->isMagicMode()) {
		return;
	}
	VertexId vertex = (mainHand() == VRHandLeft) ? io.obj->fastaccess.left_attach : io.obj->fastaccess.primary_attach;
	if(!vertex || size_t(vertex) >= io.obj->vertexWorldPositions.size()) {
		return;
	}
	Vec3f hand = io.obj->vertexWorldPositions[vertex].v;

	const float SparklesPerSecond = 40.f;
	float count = SparklesPerSecond * g_vr->getFrameDuration();
	for(; count > 0.f; count -= 1.f) {
		if(count < 1.f && Random::getf() > count) {
			break;
		}
		PARTICLE_DEF * pd = createParticle();
		if(!pd) {
			break;
		}
		pd->ov = hand + arx::randomVec(-2.5f, 2.5f);
		pd->move = Vec3f(0.f, -4.f, 0.f) + arx::randomVec(-2.f, 2.f); // Rising slowly (y points down)
		pd->size = Random::getf(0.4f, 0.8f);
		pd->sizeDelta = -0.5f;
		pd->duration = Random::get(400ms, 800ms);
		pd->tc = g_particleTextures.healing;
		pd->rgb = Color3f(0.06f, 0.11f, 0.25f); // Additive: dim is more transparent
	}
}

} // anonymous namespace

void resetVRCombatLevelState() {
	g_archery = Archery();
	g_recovery.reset();
	g_struck.clear();
	g_attackers.clear();
	g_armSpeed = vr::ArmSpeed();
	g_parryTiming = vr::ParryTiming();
	g_riposte.end();
	g_shieldMotion.clear();
	g_noticedStrike = vr::NoticedStrike();
	g_weaponWasDrawn = false;
	g_drawnWeapon = EntityHandle();
	g_drawnHand = VRHandCount;
	g_heldTorch = EntityHandle();
	g_torchHand = VRHandCount;
	g_torchStowArmed = false;
	// The torch on the belt is found again by its variable (see getBeltTorch)
	g_beltTorch = EntityHandle();
	g_beltCentreValid = false;
	std::fill(std::begin(g_beltTaking), std::end(g_beltTaking), false);
}

Entity * getVRCarriedItem(const Entity & entity, TransformInfo & transform) {
	
	ARX_UNUSED(entity);
	
	Entity * torch = (isVRMotionControlled() && !player.torch) ? getBeltTorch() : nullptr;
	Vec3f centre;
	if(!torch || !getVRBeltTransform(g_beltSide, *torch->obj, torch->scale, transform, centre)) {
		return nullptr;
	}
	return torch;
}

bool isVRHandAtBeltTorch(VRHand hand) {
	if(!isVRMotionControlled() || hand >= VRHandCount || isVRHandOnWeaponHandle(hand)) {
		return false; // The grip of a hand at the handle of the weapon holds the weapon
	}
	if(g_beltTaking[hand]) {
		return true;
	}
	Vec3f wrist;
	glm::quat orientation;
	return g_beltCentreValid && !player.torch && entities.get(g_beltTorch) && getVRWristPose(hand, wrist, orientation)
	       && getVRBeltDistance(g_beltCentre, wrist) < BeltTakeRadius;
}

bool getVRTorchLight(Vec3f & position) {
	
	// At the flame of the torch held in a hand, see updateTorch
	Entity * torch = player.torch;
	if(!isVRMotionControlled() || !isVRPlayerView() || !torch || !torch->obj || torch->show != SHOW_FLAG_ON_PLAYER) {
		return false;
	}
	VertexId fire = torch->obj->fastaccess.fire;
	if(!fire || size_t(fire) >= torch->obj->vertexWorldPositions.size()) {
		return false;
	}
	
	position = torch->obj->vertexWorldPositions[fire].v;
	return true;
}

bool isVRMeleeActive() {
	return isVRMotionControlled() && g_vr;
}

bool isVRModernMelee() {
	return config.vr.modernMelee && isVRMeleeActive();
}

bool isVRStrikeNoticed() {
	return isVRMeleeActive() && g_noticedStrike.isNoticed();
}

void logVRHit(const Entity & target, float ratio, float damage) {
	
	if(!isVRMeleeActive() || !(target.ioflags & IO_NPC)) {
		return;
	}
	
	LogInfo << "VR hit: " << target.idString() << ", swing " << g_lastStrike.peakSpeed << " m/s, "
	        << g_lastStrike.distance << " m, strength " << g_lastStrike.swingRatio << " (at most "
	        << g_lastStrike.maxRatio << (g_lastStrike.riposte ? ", riposte" : "") << "), ratio " << ratio
	        << ", damage " << damage << " of " << target._npcdata->lifePool.current << " life";
}

void logVREnemyBlow(const Entity & enemy, std::string_view result, float moved) {
	
	if(!isVRModernMelee()) {
		return;
	}
	
	std::ostringstream time;
	if(moved >= 0.f && moved < 100.f) {
		time << ", moved into the way " << moved << " s before";
	}
	
	LogInfo << "VR blow: " << enemy.idString() << " " << result << ", "
	        << glm::distance(getXZ(enemy.pos), getXZ(player.pos)) << " cm away" << time.str();
}

bool getVREnemyBladeSweep(const Entity & enemy, const Entity & weapon, Vec3f (&base)[2], Vec3f (&tip)[2]) {
	
	Vec3f currentBase, currentTip;
	if(!weapon.obj || !getWeaponLine(weapon, currentBase, currentTip)) {
		return false;
	}
	
	Attacker & attacker = getAttacker(enemy);
	if(attacker.blade.update(double(toUs(g_gameTime.now())) * 0.000001, currentBase, currentTip)) {
		attacker.guarded = false;
	}
	for(size_t frame = 0; frame < 2; frame++) {
		base[frame] = attacker.blade.base(frame);
		tip[frame] = attacker.blade.tip(frame);
	}
	return true;
}

float getVRWeaponLength(const Entity & weapon) {
	return weapon.obj ? getReach(*weapon.obj) * std::abs(weapon.scale) : 0.f;
}

void markVRWeaponArms(const Entity & io, std::vector<bool> & vertices) {
	
	if(!g_weaponWasDrawn) {
		return; // Bare hands are not in the way of a blade
	}
	
	const VRHand weaponHand = getVRWeaponHand();
	markVRArmVertices(*io.obj, weaponHand, vertices);
	const VRHand otherHand = (weaponHand == VRHandLeft) ? VRHandRight : VRHandLeft;
	float offset = 0.f;
	if(getVRWeaponHandleOffset(otherHand, offset)) {
		markVRArmVertices(*io.obj, otherHand, vertices);
	}
}

bool getVRHeadLine(const Entity & io, Vec3f & eyes, Vec3f & neck) {
	
	glm::mat3x3 rotation;
	if(!isVRPlayerView() || !io.obj || !getVRHeadPose(eyes, rotation)) {
		return false;
	}
	
	const VertexGroupId group = EERIE_OBJECT_GetGroup(io.obj, "neck");
	if(!group) {
		return false;
	}
	const VertexId origin = io.obj->grouplist[group].origin;
	if(size_t(origin) >= io.obj->vertexWorldPositions.size()) {
		return false;
	}
	neck = io.obj->vertexWorldPositions[origin].v;
	return true;
}

float getVRStrength() {
	return g_recovery.getStrength();
}

bool getVRBladeSweep(Vec3f (&base)[2], Vec3f (&tip)[2]) {
	
	if(!isVRMeleeActive() || !g_bladeSweep.current) {
		return false;
	}
	
	base[1] = g_bladeSweep.base[1];
	tip[1] = g_bladeSweep.tip[1];
	base[0] = g_bladeSweep.previous ? g_bladeSweep.base[0] : base[1];
	tip[0] = g_bladeSweep.previous ? g_bladeSweep.tip[0] : tip[1];
	return true;
}

namespace {

//! The middle of an object as drawn, in the world
Vec3f getMiddle(const EERIE_3DOBJ & obj) {
	Vec3f center(0.f);
	for(const EERIE_VERTEX & vertex : obj.vertexWorldPositions) {
		center += vertex.v;
	}
	return center / float(obj.vertexWorldPositions.size());
}

/*!
 * Where the shield of the player is in this frame, from the eyes: its middle, and its face
 *
 * \return the shield, or nullptr if there is none or if it is not known where it is
 */
Entity * getShieldPose(Vec3f & eyes, glm::mat3x3 & head, vr::ShieldPose & pose) {
	
	if(!isVRMotionControlled() || !isVRPlayerView()) {
		return nullptr;
	}
	Entity * shield = entities.get(player.equiped[EQUIP_SLOT_SHIELD]);
	if(!shield || !shield->obj || shield->obj->vertexWorldPositions.empty()
	   || shield->obj->vertexWorldPositions.size() != shield->obj->vertexlist.size()) {
		return nullptr;
	}
	// The shield is attached to the forearm of the model, which the controller in that hand moves
	Vec3f elbow, wrist, center;
	if(!getVRForearm(getVRShieldHand(), elbow, wrist) || !getVRHeadPose(eyes, head) || !getVRShieldCenter(center)) {
		return nullptr;
	}
	
	// It faces away from the forearm it is strapped to
	Vec3f arm = wrist - elbow;
	float armLength2 = glm::dot(arm, arm);
	float along = (armLength2 > 1.f) ? glm::clamp(glm::dot(center - elbow, arm) / armLength2, 0.f, 1.f) : 0.f;
	Vec3f face = center - (elbow + arm * along);
	if(glm::length(face) < 1.f) {
		return nullptr;
	}
	
	pose.center = center - eyes;
	pose.face = glm::normalize(face);
	return shield;
}

//! What the shield has to be held towards: the chest of the attacker, from the eyes
Vec3f getShieldTarget(const Entity & attacker, const Vec3f & eyes) {
	return attacker.pos + Vec3f(0.f, -120.f, 0.f) - eyes;
}

//! When the arm raised the shield towards the attacker
vr::ShieldTiming getShieldTiming(const Entity & attacker) {
	Vec3f eyes;
	glm::mat3x3 head;
	if(!getVRHeadPose(eyes, head)) {
		return vr::ShieldTiming();
	}
	return g_shieldMotion.getTiming(getShieldTarget(attacker, eyes), getFacing(head));
}

//! Vibrate the hand with the weapon, and the other one too while it holds the handle
void vibrateWeapon(float amplitude, float duration) {
	const VRHand hand = getVRWeaponHand();
	g_vr->getInput().vibrate(hand, amplitude, duration);
	const VRHand other = (hand == VRHandLeft) ? VRHandRight : VRHandLeft;
	float offset = 0.f;
	if(getVRWeaponHandleOffset(other, offset)) {
		g_vr->getInput().vibrate(other, amplitude, duration);
	}
}

//! Splinters and dust where wood is hit, instead of the sparks of metal
void spawnSplinters(const Vec3f & position, size_t count) {
	for(size_t i = 0; i < count; i++) {
		PARTICLE_DEF * pd = createParticle();
		if(!pd) {
			return;
		}
		pd->ov = position + arx::randomVec(-4.f, 4.f);
		pd->move = arx::randomVec(-5.f, 5.f); // cm in 0.1 s
		pd->size = Random::getf(1.f, 3.f);
		pd->sizeDelta = 3.f;
		pd->m_flags = FADE_IN_AND_OUT | ROTATING | GRAVITY;
		pd->m_rotation = 0.01f;
		pd->duration = Random::get(300ms, 600ms);
		pd->tc = g_particleTextures.smoke;
		pd->rgb = Color3f(0.4f, 0.29f, 0.17f);
	}
}

//! What a weapon is made of for the sounds of two weapons: there are only some for these
std::string_view getClashMaterial(const Entity * weapon) {
	if(weapon) {
		for(std::string_view material : { "sword", "dagger", "axe" }) {
			if(weapon->weaponmaterial == material) {
				return material;
			}
		}
	}
	return "club"; // Also claws and fists
}

const Entity * getWeaponOf(const Entity & npc) {
	return (npc.ioflags & IO_NPC) ? npc._npcdata->weapon : nullptr;
}

//! Sound and haptic pulse of an attacker's blow on the raised shield (classic rules)
void playShieldImpact(const Entity & shield, const Entity & attacker, float pulseStrength) {
	const Entity * weapon = getWeaponOf(attacker);
	const Material material = weapon ? weapon->material : MATERIAL_FLESH; // Claws and fists
	ARX_SOUND_PlayCollision(shield.material, material, 1.f, 1.f, getMiddle(*shield.obj), nullptr);
	g_vr->getInput().vibrate(getVRShieldHand(), pulseStrength, 0.15f);
}

/*!
 * Something of the player is in the way of a blow: what is seen, heard and felt of it
 *
 * The timing of a parry can only be learned if it is easy to tell from a weapon or a shield that is only held in the
 * way.
 *
 * \param material Of the weapon or the shield of the player, see getClashMaterial
 * \param timed    It was moved there just in time and stops all of the blow
 */
void showClash(const Entity & attacker, std::string_view material, const Vec3f & position, bool timed) {
	
	const Entity * weapon = getWeaponOf(attacker);
	const std::string_view other = getClashMaterial(weapon);
	
	// Two weapons ring, on wood it is a dull thud
	if(timed) {
		ARX_SOUND_PlayCollision(other, material, 1.f, 1.f, position, nullptr);
	} else {
		ARX_SOUND_PlayCollision(other, "wood", 0.5f, 1.f, position, nullptr);
	}
	
	if(material == "club" || (weapon && other == "club")) {
		spawnSplinters(position, timed ? 30 : 4);
	} else if(timed) {
		ParticleSparkSpawn(position, 20, Color3f(1.f, 1.f, 0.9f).toRGB());
		ParticleSparkSpawn(position, 20, Color3f(1.f, 0.75f, 0.2f).toRGB());
	} else {
		ParticleSparkSpawn(position, 5, Color3f(0.25f, 0.2f, 0.05f).toRGB());
	}
	
}

/*!
 * A blow that was stopped in time wears the weapon or the shield that stopped it
 *
 * As much as if the blow had hit the player, see ARX_DAMAGES_DamagePlayerEquipment. But that would wear everything the
 * player has equipped, so stopping it is the best way to save it. Without any wear nothing would ever have to be
 * repaired by a player who stops every blow.
 *
 * The item can break and be gone after this: do it last.
 */
void wearByStoppedBlow(Entity & item, const Entity & attacker) {
	const float AverageDamage = 0.75f; // Of the random part, see ARX_EQUIPMENT_ComputeDamages
	const float damage = attacker._npcdata->damages * AverageDamage;
	ARX_DAMAGES_DurabilityCheck(&item, glm::clamp(damage * 0.05f, 0.f, 1.f));
}

//! The blow of an enemy was stopped in time: the next hit can be the strongest one at once, and is a critical one
void startRiposte() {
	g_recovery.reset();
	g_riposte.start();
}

void showShieldClash(const Entity & attacker, const Entity & shield, const Vec3f * position, bool timed) {
	
	// The blow can also have reached the body behind it, or come without a weapon: then at the middle of the shield
	const float MaxDistance = 40.f; // cm
	Vec3f at;
	if(!getVRShieldCenter(at)) {
		at = getMiddle(*shield.obj);
	}
	if(position && getWeaponOf(attacker) && closerThan(*position, at, MaxDistance)) {
		at = *position;
	}
	
	showClash(attacker, (shield.material == MATERIAL_WOOD) ? "club" : "sword", at, timed);
	g_vr->getInput().vibrate(getVRShieldHand(), timed ? 1.f : 0.4f, timed ? 0.06f : 0.15f);
	
}

} // anonymous namespace

bool parryVRBlow(const Entity & enemy, const Entity & weapon) {
	
	Vec3f base[2], tip[2], enemyBase[2], enemyTip[2], position;
	Entity * held = entities.get(player.equiped[EQUIP_SLOT_WEAPON]);
	if(!isVRModernMelee() || !held || !getVRBladeSweep(base, tip)
	   || !getVREnemyBladeSweep(enemy, weapon, enemyBase, enemyTip)
	   || !vr::findBladeMeeting(base, tip, enemyBase, enemyTip, vr::ParryDistance, position)) {
		return false;
	}
	
	Attacker & attacker = getAttacker(enemy);
	
	// Not after it went past the player: then the player strikes back
	Vec3f head = player.pos;
	glm::mat3x3 rotation;
	getVRHeadPose(head, rotation);
	if(!vr::isBladeComing(enemyBase, enemyTip, attacker.blade.duration(), head, player.basePosition())) {
		return false;
	}
	
	if(!g_parryTiming.isTimed()) {
		if(!attacker.guarded) {
			attacker.guarded = true;
			showClash(enemy, getClashMaterial(held), position, false);
			vibrateWeapon(0.4f, 0.15f);
			logVREnemyBlow(enemy, "met the weapon", g_parryTiming.getTime());
		}
		return false; // It goes on, see guardVRHit
	}
	
	showClash(enemy, getClashMaterial(held), position, true);
	vibrateWeapon(1.f, 0.06f);
	logVREnemyBlow(enemy, "was parried", g_parryTiming.getTime());
	
	// This swing is spent, but coming back from the parry is the next one
	const bool moving = g_parryTiming.isMoving();
	g_parryTiming.spend();
	Swing & swing = g_swings[getVRWeaponHand()];
	if((swing.active || moving) && swing.parry(g_tipMotion)) {
		g_struck.clear();
		g_strikeWindow.clear();
	}
	startRiposte();
	wearByStoppedBlow(*held, enemy);
	
	return true;
}

void guardVRHit(const Entity & attacker, float & damage) {
	
	if(damage <= 0.f || !isVRModernMelee() || !getWeaponOf(attacker) || !getAttacker(attacker).guarded) {
		return;
	}
	
	const float taken = damage * vr::WeaponGuardShare;
	damage -= taken;
	
	// Worn like a shield, see blockVRShieldHit
	Entity * weapon = entities.get(player.equiped[EQUIP_SLOT_WEAPON]);
	if(weapon && !weapon->isInvulnerable()) {
		ARX_DAMAGES_DurabilityLoss(weapon, taken * 0.1f);
	}
	
}

bool stopVRBlowWithShield(const Entity & attacker, const Vec3f * position) {
	
	if(!isVRModernMelee() || !(attacker.ioflags & IO_NPC) || attacker == *entities.player()) {
		return false;
	}
	
	Entity * shield = getVRRaisedShield(attacker);
	if(!shield) {
		return false;
	}
	const vr::ShieldTiming timing = getShieldTiming(attacker);
	if(!timing.isTimed()) {
		return false;
	}
	
	showShieldClash(attacker, *shield, position, true);
	logVREnemyBlow(attacker, "was blocked in time", timing.getTime());
	startRiposte();
	wearByStoppedBlow(*shield, attacker);
	
	return true;
}

bool isVRRiposteReady() {
	return isVRModernMelee() && g_riposte.isReady();
}

bool takeVRRiposte() {
	if(!isVRRiposteReady()) {
		return false;
	}
	g_riposte.end();
	g_lastStrike.riposte = true;
	return true;
}

Entity * getVRRaisedShield(const Entity & attacker) {
	
	if(!config.vr.shieldBlock) {
		return nullptr;
	}
	
	Vec3f eyes;
	glm::mat3x3 head;
	vr::ShieldPose pose;
	Entity * shield = getShieldPose(eyes, head, pose);
	
	return (shield && vr::isShieldTowards(pose, getShieldTarget(attacker, eyes))) ? shield : nullptr;
}

bool blockVRShieldHit(const Entity & attacker, float & damage, const Vec3f * position) {

	/*
	 * Physical shield block (user request, [vr] shield_block): the game's shield only adds to the armor class. A
	 * shield held up towards the attacker blocks a share of a melee hit that lands, 40% + 0.5% per point of Defense,
	 * at most 90%: more than the passive shield, as the shield has to be raised in time and hits from the side or
	 * behind are not blocked. With the modern rules, one raised at the last moment stops all of it before this, see
	 * stopVRBlowWithShield.
	 */
	Entity * shield = (damage > 0.f) ? getVRRaisedShield(attacker) : nullptr;
	if(!shield) {
		return false;
	}

	float share = glm::clamp(0.4f + 0.005f * player.m_skillFull.defense, 0.f, 0.9f);
	float blocked = damage * share;
	damage -= blocked;

	// The blow on the shield: its sound instead of flesh, a pulse, and wear
	if(isVRModernMelee()) {
		showShieldClash(attacker, *shield, position, false);
		logVREnemyBlow(attacker, "was blocked in part", getShieldTiming(attacker).getTime());
	} else {
		playShieldImpact(*shield, attacker, 0.9f);
	}
	ARX_DAMAGES_DurabilityLoss(shield, blocked * 0.1f);

	return true;
}

bool deflectVRShieldHit(const Entity & attacker, const Vec3f * position) {
	Entity * shield = getVRRaisedShield(attacker);
	if(!shield) {
		return false;
	}
	if(isVRModernMelee()) {
		showShieldClash(attacker, *shield, position, false);
	} else {
		playShieldImpact(*shield, attacker, 0.7f);
	}
	return true;
}

bool isVRArcheryActive() {
	return isVRMotionControlled() && (player.Interface & INTER_COMBATMODE) && ARX_EQUIPMENT_GetPlayerWeaponType() == WEAPON_BOW;
}

namespace {

// Two-handed weapons held with both hands (see isVRHandOnWeaponHandle)
bool g_twoHanded = false;
bool g_secondGripHeld = false; // Last frame, to see the grip being pressed (not missed between game frames)
float g_handleOffset = 0.f; // m behind the weapon hand, where the second hand holds the handle
/*
 * The second hand takes the handle anywhere near the weapon hand: two controllers cannot be held one behind the other
 * on a line like the hands on a handle (they bump into each other), the hand is drawn on the handle anyway. Only on
 * the blade side it does not count.
 */
const float HandleReach = 0.3f;  // m from the weapon hand
const float HandleMin = 0.09f;   // m behind the weapon hand: the hands do not overlap
const float HandleMax = 0.2f;    // m: the end of the handle

VRHand getSecondHand() {
	return (getVRWeaponHand() == VRHandLeft) ? VRHandRight : VRHandLeft;
}

/*!
 * A weapon that can be held with both hands is drawn: two-handed ones, and also weapons of the game's one-handed type
 * without a shield whose handle has room for two hands (only the look: some swords look two-handed, user; not the
 * short sword). Only swords: the bone is held in its middle, its other end looked like a long handle (user).
 */
bool isTwoHandedWeaponDrawn() {
	const float MinHandle = 13.f; // cm behind the weapon hand: the second fist fits
	WeaponType type = ARX_EQUIPMENT_GetPlayerWeaponType();
	bool shield = entities.get(player.equiped[EQUIP_SLOT_SHIELD]) != nullptr;
	bool longHandle = getVRWeaponHandleLength(getVRWeaponHand()) >= MinHandle;
	Entity * weapon = getHeldWeapon();
	bool sword = weapon && weapon->weaponmaterial == "sword";
	return (player.Interface & INTER_COMBATMODE) && weapon != nullptr
	       && (type == WEAPON_2H || (type == WEAPON_1H && sword && !shield && longHandle));
}

//! Where along the handle the second hand is (m behind the weapon hand), false if it is not at the handle
bool getHandleOffset(float & offset) {
	const VRHandState & weapon = g_vr->getInput().getHand(getVRWeaponHand());
	const VRHandState & second = g_vr->getInput().getHand(getSecondHand());
	if(!weapon.grip.valid || !second.grip.valid) {
		return false;
	}
	// The blade points through the fist (OpenXR grip: -z), the handle goes the other way
	Vec3f back = weapon.grip.orientation * Vec3f(0.f, 0.f, 1.f);
	Vec3f relative = second.grip.position - weapon.grip.position;
	float along = glm::dot(relative, back);
	if(glm::length(relative) > HandleReach || along < -0.1f) {
		return false;
	}
	offset = glm::clamp(along, HandleMin, HandleMax);
	return true;
}

void updateTwoHandedGrip() {

	const VRHand second = getSecondHand();
	const VRHandState & state = g_vr->getInput().getHand(second);
	const bool pressed = state.isPressed(VRButtonGrip);
	const bool pressedNow = pressed && !g_secondGripHeld;
	g_secondGripHeld = pressed;
	if(!isTwoHandedWeaponDrawn() || !pressed || getVRHeldEntity(second)) {
		if(g_twoHanded) {
			g_vr->getInput().vibrate(second, 0.15f, 0.03f);
		}
		g_twoHanded = false;
		return;
	}

	float offset;
	if(!g_twoHanded && pressedNow) {
		if(getHandleOffset(offset)) {
			g_twoHanded = true;
			g_handleOffset = offset;
			g_vr->getInput().vibrate(second, 0.4f, 0.05f);
			g_vr->getInput().vibrate(getVRWeaponHand(), 0.2f, 0.03f);
		}
	}
}

} // anonymous namespace

bool isVRHandOnWeaponHandle(VRHand hand) {
	if(!g_vr || !isVRMotionControlled() || hand != getSecondHand() || !isTwoHandedWeaponDrawn()
	   || getVRHeldEntity(hand)) {
		return false;
	}
	float offset;
	return g_twoHanded || getHandleOffset(offset);
}

bool getVRWeaponHandleOffset(VRHand hand, float & offset) {
	if(!g_twoHanded || hand != getSecondHand() || !isTwoHandedWeaponDrawn()) {
		return false;
	}
	offset = g_handleOffset;
	return true;
}

/*!
 * Time between the controller poses of the last frame and of this one (s)
 *
 * Not getFrameDuration(): that is the period of the display also when frames are dropped, so at half of the frame rate
 * swings looked twice as fast and hit harder.
 *
 * \return 0 if there is no usable last frame
 */
static float updatePoseTime() {
	XrTime time = g_vr->getTrackingTime();
	float dt = (g_poseTime > 0) ? float(double(time - g_poseTime) * 1e-9) : 0.f;
	g_poseTime = time;
	return (dt > 0.f && dt < 1.f) ? dt : 0.f;
}

//! The swings of this frame, dt is the time since the last controller poses (s)
static void updateStrikes(float dt) {

	Entity * io = entities.player();
	bool canFight = ARXmenu.mode() == Mode_InGame && !BLOCK_PLAYER_CONTROLS && player.lifePool.current > 0.f;
	if(!isVRMotionControlled() || !g_vr || !io || !io->obj || !canFight) {
		resetSwings();
		g_twoHanded = false;
		return;
	}

	updateTwoHandedGrip();

	updateTorch(*io);
	updateMagicGlow(*io);
	
	WeaponType type = ARX_EQUIPMENT_GetPlayerWeaponType();

	// The fists punch whenever no weapon is drawn: without a weapon, or with it (or a bow) in its sheath. A weapon kept
	// in the hand that does not cast strikes while casting (user request, see leaveVRCombatModeForMagic).
	bool drawn = ((player.Interface & INTER_COMBATMODE) || isVRWeaponKeptForMagic()) && type != WEAPON_BARE;
	g_recovery.update(dt, drawn ? getWeaponStrikeTime() : vr::StrikeRecovery::PunchTime);
	EntityHandle drawnWeapon = drawn ? player.equiped[EQUIP_SLOT_WEAPON] : EntityHandle();
	VRHand drawnHand = drawn ? getVRWeaponHand() : VRHandCount;
	if(drawn != g_weaponWasDrawn || drawnWeapon != g_drawnWeapon || drawnHand != g_drawnHand) {
		// Now it is another point or hand that is tracked: the jump from one to the other was a very fast swing
		resetSwings();
		g_weaponWasDrawn = drawn;
		g_drawnWeapon = drawnWeapon;
		g_drawnHand = drawnHand;
	}
	if(!drawn || type != WEAPON_BOW) {
		if(g_archery.nocked) {
			dropArrow(*io); // The bow was put away (the game also unlinks the arrow)
		}
	}
	if(!drawn) {
		updateFistSwings(*io, dt);
		return;
	}

	// Also moves the weapon (or bow) to the hand that drew it
	Entity * weapon = getHeldWeapon();
	if(!weapon) {
		resetSwings();
		return;
	}

	if(type == WEAPON_BOW) {
		resetSwings();
		updateArchery(*io, dt);
		return;
	}

	updateWeaponSwing(*io, *weapon, type, dt);

	// The other hand strikes with what it holds
	const VRHand otherHand = (getVRWeaponHand() == VRHandLeft) ? VRHandRight : VRHandLeft;
	if(Entity * item = getVRHeldEntity(otherHand); item && !g_twoHanded) {
		updateHeldItemSwing(*io, otherHand, *item, dt);
	} else {
		g_swings[otherHand] = Swing();
	}

}

//! Remember how the arm moves the shield, for the blows that it could stop (see vr::ShieldMotion)
static void updateShieldMotion(float dt) {
	
	if(!isVRModernMelee() || !config.vr.shieldBlock || !entities.get(player.equiped[EQUIP_SLOT_SHIELD])) {
		g_shieldMotion.clear();
		return;
	}
	
	Vec3f eyes;
	glm::mat3x3 head;
	vr::ShieldPose pose;
	if(getShieldPose(eyes, head, pose)) {
		g_shieldMotion.add(dt, pose, getFacing(head));
	} else {
		g_shieldMotion.hold(dt);
	}
	
}

void updateVRCombat() {
	float dt = g_vr ? updatePoseTime() : 0.f;
	g_striking = false;
	updateStrikes(dt);
	updateShieldMotion(dt);
	if(g_riposte.update(dt) && isVRMeleeActive()) {
		vibrateWeapon(0.25f, 0.03f);
	}
	g_noticedStrike.update(dt, g_striking,
	                       g_weaponWasDrawn ? vr::StrikeRecovery::WeaponStrikeTime : vr::StrikeRecovery::PunchTime);
}

void hangVRTorchOnBelt() {
	if(Entity * torch = player.torch; torch && isVRMotionControlled()) {
		hangTorchOnBelt(*torch, getTorchHand());
	}
}
