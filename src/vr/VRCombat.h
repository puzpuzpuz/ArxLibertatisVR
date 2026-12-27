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

#ifndef ARX_VR_VRCOMBAT_H
#define ARX_VR_VRCOMBAT_H

#include <string_view>
#include <vector>

#include "math/Types.h"
#include "vr/VRInput.h"

class Entity;
struct TransformInfo;

/*!
 * Physical melee in VR: swinging the weapon (or fists) strikes, instead of the game's click and hold strikes.
 *
 * A swing starts when the weapon tip (or the fist) moves fast enough, measured from the controller in the tracking
 * space so walking and turning do not count. During a swing the game's hit check runs every frame with the damage
 * scaled by the speed. One swing damages one enemy, the first one it touches, and every object it touches until
 * then once. How heavy the hit can be depends on the hits before (see VRSwing.h).
 *
 * Defense: moving the weapon into the way of a blow, or raising the shield, at the right moment stops the blow and
 * staggers the enemy (see VRParry.h).
 *
 * Archery: the hand without the bow takes an arrow near the bow, holding its trigger draws the string by pulling the
 * hand back, releasing it shoots along the line from that hand through the bow.
 */

//! \return true if VR handles the combat (the game's strike and bow animations are skipped)
[[nodiscard]] bool isVRMeleeActive();

/*!
 * \return true if VR handles the combat with the modern rules ([vr] modern_melee): enemy weapons hit where their blade
 *         is, enemies turn slowly during a blow, hits that the armor turns aside feel like that, and blows can be
 *         parried
 */
[[nodiscard]] bool isVRModernMelee();

//! \return true during a swing or punch of the player that enemies try to dodge, see vr::NoticedStrike
[[nodiscard]] bool isVRStrikeNoticed();

/*!
 * The blade of the weapon held in VR, from the grip to its farthest point, in the world: where it was the last frame
 * (index 0) and this frame (index 1), the same if it was not held the last frame
 *
 * \return false without a weapon held in VR
 */
[[nodiscard]] bool getVRBladeSweep(Vec3f (&base)[2], Vec3f (&tip)[2]);

/*!
 * The weapon of an enemy during a blow, from its hand to the farthest point, in the world: the last frame (index 0) and
 * this frame (index 1). Call it in every frame of the blow.
 *
 * \return false if the weapon has no place in the hand
 */
[[nodiscard]] bool getVREnemyBladeSweep(const Entity & enemy, const Entity & weapon, Vec3f (&base)[2], Vec3f (&tip)[2]);

//! \return how long a held weapon is from the hand to its farthest point (cm), 0 if it has no place for the hand
[[nodiscard]] float getVRWeaponLength(const Entity & weapon);

/*!
 * Mark the vertices of the arms of the player that hold the drawn weapon: a blow does not hit them, they are in its way
 * whenever the player strikes
 *
 * \param io       The player
 * \param vertices One entry for each vertex of the player model
 */
void markVRWeaponArms(const Entity & io, std::vector<bool> & vertices);

/*!
 * The head of the player (io), which is hidden in the view: from between the eyes to the neck, in the world
 *
 * \return false if the player is not seen from its own eyes: the head is not hidden then
 */
[[nodiscard]] bool getVRHeadLine(const Entity & io, Vec3f & eyes, Vec3f & neck);

//! \return the shield of the player if it is held up towards the attacker (see blockVRShieldHit), otherwise nullptr
[[nodiscard]] Entity * getVRRaisedShield(const Entity & attacker);

/*!
 * The weapon of an enemy during a blow: does it meet the weapon of the player? Call it in every frame of the blow,
 * before the blow can hit. Only with the modern rules.
 *
 * If the weapon was just moved into the way (see vr::ParryTiming) the blow is parried, and the next hit of the player
 * is a riposte. Held in the way it only softens the blow, see guardVRHit. Neither after the blade went past the
 * player (see vr::isBladeComing), so that striking back after avoiding a blow hits the enemy.
 *
 * A parry wears the weapon of the player, which can break and be gone after this.
 *
 * \return true if the blow is parried: stop it, see repelNpc
 */
[[nodiscard]] bool parryVRBlow(const Entity & enemy, const Entity & weapon);

/*!
 * A blow at the player lands: the weapon takes a part of it if it was held in its way (see parryVRBlow), and is worn by
 * that
 *
 * \param damage The damage of the hit, lowered by the part that the weapon takes
 */
void guardVRHit(const Entity & attacker, float & damage);

/*!
 * A blow at the player lands, with a weapon or without: did the arm raise the shield towards the attacker just in time
 * (see vr::ShieldMotion)? Then it stops all of it, and the next hit of the player is a riposte. Only with the modern
 * rules. This wears the shield, which can break and be gone after it.
 *
 * \param position Where it hits, can be nullptr
 * \return true if the blow is stopped, see repelNpc
 */
[[nodiscard]] bool stopVRBlowWithShield(const Entity & attacker, const Vec3f * position);

//! \return true for a moment after a parry or a timed shield block: the next hit is a certain critical one
[[nodiscard]] bool isVRRiposteReady();

//! The player hits an enemy \return true if this is the riposte, only once after each parry
[[nodiscard]] bool takeVRRiposte();

//! \return how much strength the player has for the next hit, from 0 to 1 (see vr::StrikeRecovery)
[[nodiscard]] float getVRStrength();

//! \return true while the bow is drawn: both triggers are used for archery (not for magic or use)
[[nodiscard]] bool isVRArcheryActive();

/*!
 * Physical shield block ([vr] shield_block): a melee hit of an attacker that lands on the player is partly blocked if
 * the shield is held up towards the attacker, see VRCombat
 *
 * \param damage   The damage of the hit, lowered by the blocked share
 * \param position Where it hits, can be nullptr
 * \return true if the shield blocked (it made the sound of the hit)
 */
bool blockVRShieldHit(const Entity & attacker, float & damage, const Vec3f * position);

/*!
 * Sound and pulse of the raised shield turning aside a blow that dealt no damage (missed on armor class): the blade
 * hit the shield, so it should sound and feel like a block rather than armor
 *
 * \param position Where it hits, can be nullptr
 * \return true if the shield is raised towards the attacker
 */
bool deflectVRShieldHit(const Entity & attacker, const Vec3f * position);

//! Where the light of the torch held in a hand is (its flame), false if there is none (VR: the torch is held, see
//! updateVRCombat; the game lights the player position)
bool getVRTorchLight(Vec3f & position);

//! The torch hanging on the belt (put away at the hip), drawn at the hip: \ref g_playerCarriedItemHook
Entity * getVRCarriedItem(const Entity & entity, TransformInfo & transform);

//! \return true while a hand is at the torch on the belt: its grip takes the torch (not a click or grab)
[[nodiscard]] bool isVRHandAtBeltTorch(VRHand hand);

//! Put the lit torch away, unlit, on the belt (the hands are needed, e.g. for the book)
void hangVRTorchOnBelt();

/*!
 * Two-handed weapons can be held with both hands (just the look, no effect on the strikes): with one drawn, the grip
 * of the other hand at its handle (behind the weapon hand) holds it until released. The hand is then drawn on the
 * handle (see VRBody).
 *
 * \return true if this hand is at the handle or holds it: its grip is for the weapon (no grabbing, using, clicking or
 *         wheels)
 */
[[nodiscard]] bool isVRHandOnWeaponHandle(VRHand hand);

/*!
 * \param offset How far behind the weapon hand this hand holds the handle (along the weapon, m, controller space)
 * \return true while this hand holds the handle of the two-handed weapon in the other hand
 */
[[nodiscard]] bool getVRWeaponHandleOffset(VRHand hand, float & offset);

//! Swing detection and hit checks, in place of ManageCombatModeAnimations - once per frame in combat mode
void updateVRCombat();

/*!
 * Write a hit of the player on an NPC to the log, with the swing it came from, to tune the damage. Does nothing without VR.
 * Call it before the damage is done.
 *
 * \param ratio  The strike ratio used for the damage
 * \param damage 0 if the hit missed
 */
void logVRHit(const Entity & target, float ratio, float damage);

/*!
 * Write a blow of an enemy at the player to the log, to tune how well blows can be avoided. Only with the modern rules.
 *
 * \param result What it did, e.g. "hit the body"
 * \param moved  How long ago the weapon or the shield was moved into its way (s), negative for none
 */
void logVREnemyBlow(const Entity & enemy, std::string_view result, float moved = -1.f);

//! Forget the held torch and the archery state when the level is cleared (loading a save, changing level)
void resetVRCombatLevelState();

#endif // ARX_VR_VRCOMBAT_H
