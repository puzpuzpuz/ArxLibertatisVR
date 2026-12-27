/*
 * Copyright 2026 Arx Libertatis VR contributors <kazakov.s.fl@gmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <cmath>
#include <cstdlib>
#include <iostream>

#include <glm/gtc/quaternion.hpp>

#include "vr/VRBodyTracking.h"
#include "vr/VRParry.h"
#include "vr/VRSwing.h"

namespace {

const float Pi = 3.14159265f;

void check(bool condition, const char * name) {
	if(!condition) {
		std::cerr << "FAIL: " << name << '\n';
		std::exit(1);
	}
}

//! A weapon that is moved by the hand, like in updateWeaponSwing in VRCombat
class Weapon {
	
public:
	
	explicit Weapon(int hz) : m_dt(1.f / float(hz)) { }
	
	//! Move the tip there with a smooth start and stop
	void move(const glm::vec3 & to, float duration) {
		const glm::vec3 from = m_tip;
		const int frames = int(std::lround(duration / m_dt));
		for(int frame = 1; frame <= frames; frame++) {
			const float part = 0.5f - 0.5f * std::cos(Pi * float(frame) / float(frames));
			update(glm::mix(from, to, part));
		}
	}
	
	//! Move the tip on a circle, without slowing down before the end
	void sweep(float radius, float angle, float duration) {
		const glm::vec3 center = m_tip - glm::vec3(radius, 0.f, 0.f);
		const int frames = int(std::lround(duration / m_dt));
		for(int frame = 1; frame <= frames; frame++) {
			const float at = glm::radians(angle) * (0.5f - 0.5f * std::cos(Pi * float(frame) / float(frames)));
			update(center + radius * glm::vec3(std::cos(at), std::sin(at), 0.f));
		}
	}
	
	void hold(float duration) {
		const int frames = int(std::lround(duration / m_dt));
		for(int frame = 0; frame < frames; frame++) {
			update(m_tip);
		}
	}
	
	vr::ParryTiming timing;
	float timed = 0.f; //!< s in which a blow would have been parried
	bool meets = false; //!< A blow is in the way: the next moment that is timed parries it
	bool parriedSwing = false; //!< The movement that parried was a swing already
	int strikes = 0; //!< Frames in which the weapon could hit an enemy
	
private:
	
	void update(const glm::vec3 & tip) {
		const glm::vec3 motion = tip - m_tip;
		m_tip = tip;
		vr::updateSwing(m_swing, tip, m_dt);
		timing.update(m_dt, m_swing.speed);
		timed += timing.isTimed() ? m_dt : 0.f;
		strikes += (m_swing.active && !m_swing.hit) ? 1 : 0;
		if(meets && timing.isTimed()) {
			meets = false;
			timing.spend();
			parriedSwing = m_swing.active;
			m_swing.parry(motion);
			strikes = 0;
		}
	}
	
	float m_dt;
	glm::vec3 m_tip = glm::vec3(0.f);
	vr::Swing m_swing;
	
};

void testWeapon(int hz) {
	
	const float frame = 1.f / float(hz);
	const glm::vec3 guard(0.4f, 0.3f, 0.f); // m from where the tip was
	
	// Moved into the way: from the start of the movement, for a moment
	for(float duration : { 0.2f, 0.3f, 0.4f }) {
		Weapon weapon(hz);
		weapon.hold(1.f);
		check(weapon.timed == 0.f, "a weapon that is held still must not parry");
		weapon.move(guard, duration);
		weapon.hold(1.f);
		check(std::abs(weapon.timed - vr::ParryTiming::Window) <= 1.5f * frame, "a weapon must parry just after its start");
		check(!weapon.timing.isTimed(), "a weapon that is held in the way must not parry");
		
		// Also the next time, after a while
		weapon.timed = 0.f;
		weapon.move(glm::vec3(0.f), duration);
		check(weapon.timed > 0.f, "the next movement must parry too");
	}
	
	// The hand trembles, or follows the enemy slowly
	{
		Weapon weapon(hz);
		for(int i = 0; i < 20; i++) {
			weapon.move(0.1f * guard, 0.2f);
			weapon.move(glm::vec3(0.f), 0.2f);
		}
		check(weapon.timed == 0.f, "a trembling hand must not parry");
	}
	
	// Waving the weapon, with a stop at each end or without
	for(float half : { 0.2f, 0.3f, 0.4f, 0.5f }) {
		Weapon weapon(hz);
		weapon.move(guard, half);
		weapon.move(-guard, half);
		weapon.timed = 0.f; // The first movement can parry
		for(int i = 0; i < 20; i++) {
			weapon.move(guard, half);
			weapon.move(-guard, half);
		}
		check(weapon.timed == 0.f, "waving the weapon must not parry");
	}
	
	// A movement that is spent, but not the one after it
	{
		Weapon weapon(hz);
		weapon.move(guard, 0.15f);
		check(weapon.timing.isTimed(), "a movement must parry before it is spent");
		weapon.timing.spend();
		check(!weapon.timing.isTimed(), "a movement must not parry after it hit or parried");
		weapon.hold(0.6f);
		weapon.move(glm::vec3(0.f), 0.15f);
		check(weapon.timing.isTimed(), "the movement after a spent one must parry");
	}
	
}

//! The movement that parried a blow hits no enemy, but the one back does: that is the riposte
void testSpentMovement(int hz) {
	
	bool parriedBefore = false; // Before the movement was a swing
	for(float distance : { 0.4f, 0.8f, 1.5f }) {
		for(float duration : { 0.2f, 0.3f, 0.4f }) {
			Weapon weapon(hz);
			weapon.hold(1.f);
			weapon.meets = true;
			weapon.move(glm::vec3(distance, 0.f, 0.f), duration);
			check(!weapon.meets, "a movement must parry a blow that is in the way");
			check(weapon.strikes == 0, "the movement that parried must not hit");
			parriedBefore = parriedBefore || !weapon.parriedSwing;
			weapon.move(glm::vec3(0.f), duration);
			check(weapon.strikes > 0, "the movement back from a parry must hit");
		}
	}
	check(parriedBefore, "a movement must also parry before it is a swing");
	
	vr::Swing resting;
	vr::updateSwing(resting, glm::vec3(0.f), 1.f / float(hz));
	vr::updateSwing(resting, glm::vec3(0.f), 1.f / float(hz));
	check(!resting.parry(glm::vec3(0.f)) && !resting.active, "a weapon at rest must not start a spent swing");
	
	// Already held in the way when the blades meet: the strike after it can start at once, in any direction
	for(float distance : { 0.3f, 0.5f, 0.8f }) {
		for(float held : { 0.05f, 0.1f }) {
			for(const glm::vec3 & strike : { glm::vec3(0.f, 0.f, 1.5f), glm::vec3(1.5f, 0.f, 0.f),
			                                 glm::vec3(-1.5f, 0.f, 0.f) }) {
				Weapon weapon(hz);
				weapon.hold(1.f);
				weapon.move(glm::vec3(distance, 0.f, 0.f), 0.15f);
				weapon.hold(held);
				weapon.meets = true;
				weapon.hold(0.05f);
				check(!weapon.meets, "a weapon that was just moved into the way must parry");
				weapon.move(glm::vec3(distance, 0.f, 0.f) + strike, 0.3f);
				check(weapon.strikes > 0, "a strike right after a parry with a weapon at rest must hit");
			}
		}
	}
	
	// Without a rest between them, also if the strike does not go back
	for(float distance : { 0.5f, 0.8f }) {
		for(float angle : { 45.f, 60.f, 90.f, 110.f, 150.f }) {
			Weapon weapon(hz);
			weapon.hold(1.f);
			weapon.meets = true;
			const glm::vec3 parried(distance, 0.f, 0.f);
			weapon.move(parried, 0.2f);
			check(!weapon.meets && weapon.strikes == 0, "the movement that parried must not hit");
			const float a = glm::radians(angle);
			weapon.move(parried + 1.5f * glm::vec3(std::cos(a), std::sin(a), 0.f), 0.3f);
			check(float(weapon.strikes) >= 0.2f * float(hz), "a strike that follows a parry without a rest must hit");
		}
	}
	
	// Slow parry (< SwingStartSpeed) that meets the blade while slowing down, followed immediately by a riposte
	for(float angle : { 0.f, 45.f, 90.f }) {
		const float dt = 1.f / float(hz);
		vr::Swing swing;
		vr::ParryTiming timing;
		glm::vec3 tip(0.f);
		const auto step = [&](const glm::vec3 & next) {
			const glm::vec3 motion = next - tip;
			tip = next;
			vr::updateSwing(swing, tip, dt);
			timing.update(dt, swing.speed);
			return motion;
		};
		// Accelerate to ~1.3 m/s (< SwingStartSpeed), then slow to ~0.7 m/s (>= MovementEndSpeed)
		const int frames = int(std::lround(0.24f * float(hz)));
		bool parried = false;
		for(int frame = 1; frame <= frames; frame++) {
			const float part = float(frame) / float(frames);
			const float speed = 1.3f * std::sin(Pi * (0.15f + 0.7f * part));
			const glm::vec3 motion = step(tip + glm::vec3(speed * dt, 0.f, 0.f));
			if(part > 0.75f && !parried && timing.isTimed() && swing.speed >= vr::MovementEndSpeed) {
				check(!swing.active, "the slow parry must stay below SwingStartSpeed");
				check(swing.parry(motion), "parrying while still moving must start the spent movement");
				timing.spend();
				parried = true;
			}
		}
		check(parried, "a slow parry must parry while slowing down");
		// Immediately accelerate into a riposte without resting below MovementEndSpeed
		const float a = glm::radians(angle);
		const glm::vec3 dir(std::cos(a), std::sin(a), 0.f);
		int strikes = 0;
		const int riposteFrames = int(std::lround(0.25f * float(hz)));
		for(int frame = 1; frame <= riposteFrames; frame++) {
			const float speed = 0.7f + 5.f * float(frame) / float(riposteFrames);
			step(tip + dir * (speed * dt));
			strikes += (swing.active && !swing.hit) ? 1 : 0;
		}
		check(strikes > 0, "a riposte right after a slow parry must hit");
	}
	
	// Arm at rest after a parry while stepping (room speed >= MovementEndSpeed): isMoving() is false
	{
		const float dt = 1.f / float(hz);
		vr::ParryTiming timing;
		for(int frame = 0; frame < int(std::lround(0.1f * float(hz))); frame++) {
			timing.update(dt, 1.5f);
		}
		check(timing.isTimed() && timing.isMoving(), "timing must report moving during a parry");
		timing.update(dt, 0.f);
		check(timing.isTimed() && !timing.isMoving(), "timing must report stopped once the arm rests");
	}
	
	// But one long sweep does not both parry and hit
	for(float radius : { 0.5f, 1.f, 1.3f }) {
		for(float angle : { 60.f, 90.f, 120.f, 160.f }) {
			for(float duration : { 0.25f, 0.35f, 0.5f, 0.7f }) {
				Weapon weapon(hz);
				weapon.hold(1.f);
				weapon.meets = true;
				weapon.sweep(radius, angle, duration);
				check(!weapon.meets, "a sweep must parry a blow that is in the way");
				check(weapon.strikes == 0, "a sweep that parried must not hit too");
			}
		}
	}
	
}

//! How long a shield stops all of the blows while it is moved up and down for 10 s (s)
float bobShield(float down, float up, int hz) {
	const float dt = 1.f / float(hz);
	vr::ShieldTiming timing;
	float timed = 0.f;
	for(int frame = 0; frame < 10 * hz; frame++) {
		timing.update(dt, std::fmod((float(frame) + 0.5f) * dt, down + up) >= down);
		timed += timing.isTimed() ? dt : 0.f;
	}
	return timed;
}

void testShield(int hz) {
	
	const float dt = 1.f / float(hz);
	
	vr::ShieldTiming timing;
	for(int frame = 0; frame < hz; frame++) {
		timing.update(dt, true);
		check(!timing.isTimed(), "a shield that was up from the start must not stop all of a blow");
	}
	for(int frame = 0; frame < hz; frame++) {
		timing.update(dt, false);
		check(!timing.isTimed(), "a lowered shield must not stop a blow");
	}
	float timed = 0.f;
	for(int frame = 0; frame < hz; frame++) {
		timing.update(dt, true);
		check(frame > 0 || timing.isTimed(), "a shield must stop all of a blow as soon as it is up");
		timed += timing.isTimed() ? dt : 0.f;
	}
	check(std::abs(timed - vr::ShieldTiming::Window) <= 1.5f * dt, "a shield must stop all of a blow just after it is up");
	check(!timing.isTimed(), "a shield that is held up must not stop all of a blow");
	
	timing.update(dt, false);
	timing.update(dt, true);
	check(!timing.isTimed(), "a shield that was down for a moment must not stop all of a blow");
	
	check(bobShield(0.2f, 0.2f, hz) == 0.f, "bobbing the shield must not stop all of the blows");
	check(bobShield(0.4f, 0.1f, hz) == 0.f, "bobbing the shield must not stop all of the blows");
	check(bobShield(0.6f, 0.4f, hz) > 2.f, "a shield that is raised again after a while must stop all of a blow");
	
}

//! The arm raises the shield, or only the enemy or the player moves (from the eyes, turned with the body)
void testShieldMotion(int hz) {
	
	const float dt = 1.f / float(hz);
	const vr::ShieldPose down = { glm::vec3(-25.f, 85.f, 10.f), glm::vec3(-1.f, 0.f, 0.f) };
	const vr::ShieldPose up = { glm::vec3(-5.f, 35.f, 40.f), glm::vec3(0.f, 0.f, 1.f) };
	const glm::vec3 front(0.f, 50.f, 150.f);
	const glm::vec3 side(150.f, 50.f, 20.f);
	
	check(vr::isShieldTowards(up, front), "a shield in front of the chest must be held towards an enemy in front");
	check(!vr::isShieldTowards(up, side), "a shield in front must not be held towards an enemy at the side");
	check(!vr::isShieldTowards(down, front) && !vr::isShieldTowards(down, side), "a lowered shield must not be held up");
	
	vr::ShieldMotion motion;
	check(!motion.getTiming(front, {}).isTimed(), "a shield that is not known must not stop all of a blow");
	for(int frame = 0; frame < hz; frame++) {
		motion.add(dt, down, {});
	}
	float timed = 0.f;
	for(int frame = 0; frame < 3 * hz; frame++) {
		motion.add(dt, up, {});
		timed += motion.getTiming(front, {}).isTimed() ? dt : 0.f;
		check(!motion.getTiming(side, {}).isTimed(), "a shield must not stop a blow from the side");
	}
	check(std::abs(timed - vr::ShieldTiming::Window) <= 1.5f * dt, "a shield must stop all of a blow just after it is up");
	
	// Held up all the time, only the enemy walks around the player or the player turns to it
	for(int frame = 0; frame <= hz; frame++) {
		motion.add(dt, up, {});
		const float angle = 0.5f * Pi * (1.f - float(frame) / float(hz)); // From the side to the front
		check(!motion.getTiming(glm::vec3(150.f * std::sin(angle), 50.f, 150.f * std::cos(angle)), {}).isTimed(),
		      "a shield that is held up must not stop all of a blow when the enemy comes in front of it");
	}
	
	// Not tracked for a while, or no time passes
	for(int frame = 0; frame < hz; frame++) {
		motion.hold(dt);
		motion.add(0.f, down, {});
	}
	motion.add(dt, up, {});
	check(!motion.getTiming(front, {}).isTimed(), "a shield that was not tracked must stay where it was");
	
	// Down again and up
	for(int frame = 0; frame < hz; frame++) {
		motion.add(dt, down, {});
		check(!motion.getTiming(front, {}).isTimed(), "a lowered shield must not stop a blow");
	}
	motion.add(dt, up, {});
	check(motion.getTiming(front, {}).isTimed(), "a shield that is raised again must stop all of a blow");
	motion.clear();
	motion.add(dt, up, {});
	check(!motion.getTiming(front, {}).isTimed(), "a shield that is only known now must not stop all of a blow");
	
}

//! Where the user holds the hands and looks while turning (degrees to the left)
struct Turn {
	float chest = 0.f; //!< And the arm with the shield, which is held still
	float head = 0.f;
	float sword = 0.f;
};

/*!
 * \param turn Of the user at a time (s)
 * \param up   When the shield is raised (s)
 * \param to   Where the enemy is (degrees to the left)
 * \return how long a blow of this enemy would have been stopped completely (s)
 */
template <typename Function>
float turnWithShield(int hz, float length, Function turn, float up, float to) {
	
	const float dt = 1.f / float(hz);
	const auto rotate = [](float yaw, const glm::vec3 & v) {
		return glm::angleAxis(glm::radians(yaw), glm::vec3(0.f, 1.f, 0.f)) * v;
	};
	const auto toGame = [](const glm::vec3 & v) { return glm::vec3(v.x, -v.y, -v.z); }; // y down, z forward
	
	vr::BodyTracking tracking;
	vr::ShieldMotion motion;
	float timed = 0.f;
	for(int frame = 0; frame < int(length * float(hz)); frame++) {
		
		const float time = float(frame) * dt;
		const Turn now = turn(time);
		const bool raised = time >= up;
		const glm::vec3 neck(0.f, 1.6f, 0.f);
		const glm::vec3 shield = rotate(now.chest, raised ? glm::vec3(-0.05f, -0.35f, -0.4f)
		                                                  : glm::vec3(-0.25f, -0.85f, -0.1f));
		const glm::vec3 face = rotate(now.chest, raised ? glm::vec3(0.f, 0.f, -1.f) : glm::vec3(-1.f, 0.f, 0.f));
		
		vr::BodyObservation pose;
		pose.orientation = glm::angleAxis(glm::radians(now.head), glm::vec3(0.f, 1.f, 0.f));
		pose.head = neck - pose.orientation * glm::vec3(0.f, -0.1f, 0.08f);
		pose.hands = { neck + shield, neck + rotate(now.sword, glm::vec3(0.25f, -0.45f, -0.35f)) };
		pose.rotations = { glm::angleAxis(glm::radians(now.chest), glm::vec3(0.f, 1.f, 0.f)),
		                   glm::angleAxis(glm::radians(now.sword), glm::vec3(0.f, 1.f, 0.f)) };
		pose.tracked = { true, true };
		if(frame == 0) {
			tracking.reset(pose, glm::vec2(0.f), now.chest);
		} else {
			tracking.update(pose, dt);
		}
		
		vr::Facing facing;
		facing.chest = toGame(rotate(tracking.yaw(), glm::vec3(0.f, 0.f, -1.f)));
		facing.head = toGame(rotate(now.head, glm::vec3(0.f, 0.f, -1.f)));
		const vr::ShieldPose held = { toGame(neck + shield - pose.head) * 100.f, toGame(face) };
		const glm::vec3 target = toGame(rotate(to, glm::vec3(0.f, -0.5f, -1.5f))) * 100.f;
		motion.add(dt, held, facing);
		if(vr::isShieldTowards(held, target) && motion.getTiming(target, facing).isTimed()) {
			timed += dt;
		}
		
	}
	
	return timed;
}

float smoothStep(float t) {
	t = glm::clamp(t, 0.f, 1.f);
	return t * t * (3.f - 2.f * t);
}

//! The user turns to an enemy, or only looks around: the estimated chest comes later, and the head earlier
void testShieldTurn(int hz) {
	
	for(float angle : { 60.f, -90.f, 120.f, -180.f }) {
		for(float duration : { 0.25f, 0.35f, 0.7f }) {
			for(float lead : { 0.f, 0.1f, 0.3f, 0.7f }) {
				for(float lag : { 0.f, 0.2f }) {
					const auto turn = [=](float time) {
						Turn now;
						now.chest = angle * smoothStep((time - 1.f - lead) / duration);
						const float looking = angle * smoothStep((time - 1.f) / duration);
						now.head = now.chest + glm::clamp(looking - now.chest, -80.f, 80.f); // As far as the neck turns
						now.sword = angle * smoothStep((time - 1.f - lead - lag) / duration);
						return now;
					};
					check(turnWithShield(hz, 2.5f + lead + duration, turn, 0.f, angle) == 0.f,
					      "turning to an enemy with the shield up must not stop all of a blow");
				}
			}
		}
	}
	
	for(float away : { 60.f, -75.f }) {
		const auto look = [=](float time) {
			Turn now;
			now.head = away * (smoothStep((time - 1.f) / 0.2f) - smoothStep((time - 2.f) / 0.2f));
			return now;
		};
		check(turnWithShield(hz, 3.5f, look, 0.f, 0.f) == 0.f,
		      "looking around with the shield up must not stop all of a blow");
		check(turnWithShield(hz, 3.5f, look, 2.5f, 0.f) > 0.2f,
		      "a shield that is raised after looking around must stop all of a blow");
	}
	
	// Raised after the turn, with the head still a little to the side
	const auto turned = [](float time) {
		Turn now;
		now.chest = now.sword = 90.f * smoothStep((time - 1.f) / 0.35f);
		now.head = now.chest + 20.f;
		return now;
	};
	check(turnWithShield(hz, 3.f, turned, 1.4f, 90.f) > 0.2f,
	      "a shield that is raised after a turn must stop all of a blow");
	
}

//! How the user moves, and the arm with the weapon
struct Fight {
	float angle = 0.f;    //!< The body turns by this (degrees to the left)...
	float duration = 1.f; //!< ...in this time (s)...
	float lead = 0.f;     //!< ...and the head this much earlier (s)
	float look = 0.f;     //!< The head turns away from the body (degrees to the left)
	glm::vec3 step = glm::vec3(0.f);  //!< Of the whole body (m)
	glm::vec3 parry = glm::vec3(0.f); //!< How far the arm moves the tip of the weapon (m)
	float parryTime = 1.f;            //!< When it does that (s)
	bool twoHands = false; //!< Both on the handle
	bool shield = false;   //!< Held up in front of the chest, else the other hand hangs down
};

/*!
 * The body starts to move after 1 s
 *
 * \return how long a blow that meets the weapon would have been parried (s)
 */
float fightWithWeapon(int hz, const Fight & fight) {
	
	const float dt = 1.f / float(hz);
	const auto rotate = [](float yaw, const glm::vec3 & v) {
		return glm::angleAxis(glm::radians(yaw), glm::vec3(0.f, 1.f, 0.f)) * v;
	};
	const auto toFacing = [&](float yaw) {
		const glm::vec3 forward = rotate(yaw, glm::vec3(0.f, 0.f, -1.f));
		return glm::vec3(forward.x, 0.f, -forward.z); // z forward in the game
	};
	
	vr::BodyTracking tracking;
	vr::ArmSpeed arm;
	vr::ParryTiming timing;
	float timed = 0.f;
	for(int frame = 0; frame < int(3.f * float(hz)); frame++) {
		
		const float time = float(frame) * dt;
		const float chest = fight.angle * smoothStep((time - 1.f - fight.lead) / fight.duration);
		const float looking = fight.angle * smoothStep((time - 1.f) / fight.duration);
		const float head = chest + glm::clamp(looking - chest, -80.f, 80.f) + fight.look * smoothStep((time - 1.f) / 0.2f);
		const glm::vec3 neck = glm::vec3(0.f, 1.6f, 0.f) + fight.step * smoothStep((time - 1.f) / 0.4f);
		const glm::vec3 moved = fight.parry * smoothStep((time - fight.parryTime) / 0.3f);
		const glm::vec3 grip = neck + rotate(chest, glm::vec3(0.2f, -0.35f, -0.45f) + 0.4f * moved);
		const glm::vec3 other = fight.shield ? glm::vec3(-0.05f, -0.35f, -0.4f) : glm::vec3(-0.25f, -0.8f, -0.05f);
		
		vr::BodyObservation user;
		user.orientation = glm::angleAxis(glm::radians(head), glm::vec3(0.f, 1.f, 0.f));
		user.head = neck - user.orientation * glm::vec3(0.f, -0.1f, 0.08f);
		user.hands = { fight.twoHands ? grip + rotate(chest, glm::vec3(0.f, 0.f, 0.12f)) : neck + rotate(chest, other),
		               grip };
		user.rotations = { glm::angleAxis(glm::radians(chest), glm::vec3(0.f, 1.f, 0.f)),
		                   glm::angleAxis(glm::radians(chest), glm::vec3(0.f, 1.f, 0.f)) };
		user.tracked = { true, true };
		if(frame == 0) {
			tracking.reset(user, glm::vec2(0.f));
		} else {
			tracking.update(user, dt);
		}
		
		vr::Facing facing;
		facing.chest = toFacing(tracking.yaw());
		facing.head = toFacing(head);
		check(std::abs(std::remainder(vr::getHeadTurn(facing) - (head - tracking.yaw()), 360.f)) < 0.1f,
		      "the head must be turned to the same side as in the tracking space");
		
		vr::ArmSpeed::Pose pose;
		pose.tip = neck + rotate(chest, glm::vec3(0.1f, 0.1f, -0.95f) + moved);
		pose.neck = vr::BodyTracking::neck(user);
		pose.heading = vr::BodyTracking::headHeading(user);
		pose.headTurn = vr::getHeadTurn(facing);
		pose.otherHand = user.hands[0];
		pose.otherHandFree = !fight.twoHands;
		timing.update(dt, arm.update(dt, pose));
		timed += timing.isTimed() ? dt : 0.f;
		
	}
	
	return timed;
}

//! Only the arm parries: not a weapon that is held while the user turns or steps
void testArmSpeed(int hz) {
	
	const glm::vec3 steps[] = { glm::vec3(0.f, 0.f, -0.6f), glm::vec3(0.6f, 0.f, 0.f), glm::vec3(0.f, -0.4f, 0.f) };
	const glm::vec3 parries[] = { glm::vec3(0.5f, 0.f, 0.f), glm::vec3(-0.5f, 0.f, 0.f), glm::vec3(0.f, 0.5f, 0.f),
	                              glm::vec3(-0.3f, -0.3f, 0.f) };
	
	for(int other = 0; other < 3; other++) { // The other hand
		
		Fight held;
		held.twoHands = (other == 0);
		held.shield = (other == 1);
		
		for(const glm::vec3 & step : steps) {
			Fight fight = held;
			fight.step = step;
			check(fightWithWeapon(hz, fight) == 0.f, "stepping with a weapon that is held must not parry");
		}
		
		for(float angle : { 60.f, -90.f, 120.f, -180.f }) {
			for(float duration : { 0.25f, 0.5f, 1.f }) {
				for(float lead : { 0.f, 0.1f, 0.3f, 0.7f }) {
					if(held.twoHands && lead > 0.f) {
						continue; // Not all of these turns can be told from a parry
					}
					Fight fight = held;
					fight.angle = angle;
					fight.duration = duration;
					fight.lead = lead;
					check(fightWithWeapon(hz, fight) == 0.f, "turning with a weapon that is held must not parry");
				}
			}
		}
		
		for(const glm::vec3 & parry : parries) {
			Fight fight = held;
			fight.parry = parry;
			check(std::abs(fightWithWeapon(hz, fight) - vr::ParryTiming::Window) <= 1.5f / float(hz),
			      "the arm must be able to parry");
			fight.step = steps[0];
			check(fightWithWeapon(hz, fight) > 0.2f, "the arm must be able to parry while stepping");
			fight.step = glm::vec3(0.f);
			fight.look = 10.f;
			check(fightWithWeapon(hz, fight) > 0.2f, "the arm must be able to parry while looking around");
			fight.look = 0.f;
			fight.angle = 90.f;
			fight.duration = 0.5f;
			fight.parryTime = 1.1f;
			check(fightWithWeapon(hz, fight) > 0.2f, "the arm must be able to parry while turning");
		}
		
	}
	
	// Without any movement of the body it is the speed of the swing
	vr::Swing swing;
	vr::ArmSpeed arm;
	vr::ArmSpeed::Pose pose;
	pose.neck = glm::vec3(0.f, 1.6f, 0.f);
	pose.otherHand = glm::vec3(-0.3f, 1.f, -0.2f);
	pose.otherHandFree = true;
	for(int frame = 0; frame < hz; frame++) {
		const float dt = 1.f / float(hz);
		pose.tip = glm::vec3(std::sin(6.f * float(frame) * dt), 1.5f, -0.9f);
		vr::updateSwing(swing, pose.tip, dt);
		check(std::abs(arm.update(dt, pose) - swing.speed) < 0.001f, "the arm must be as fast as the weapon");
	}
	check(arm.update(0.f, pose) == 0.f, "a weapon that is only known now must not move");
	
}

void testRiposte(int hz) {
	
	const float dt = 1.f / float(hz);
	
	vr::Riposte riposte;
	check(!riposte.isReady() && !riposte.update(dt) && !riposte.isReady(), "there must be no riposte without a parry");
	
	for(int again = 0; again < 2; again++) {
		riposte.start();
		check(riposte.isReady(), "the riposte must be ready at once");
		float ready = 0.f;
		float cue = -1.f;
		int cues = 0;
		for(int frame = 0; frame < 2 * hz; frame++) {
			if(riposte.update(dt)) {
				cue = float(frame + 1) * dt;
				cues++;
			}
			ready += riposte.isReady() ? dt : 0.f;
		}
		check(std::abs(ready - vr::Riposte::Time) <= 1.5f * dt, "the riposte must be possible for as long at any frame rate");
		check(cues == 1 && std::abs(cue - vr::Riposte::CueTime) <= 1.5f * dt, "the hand must feel once that it is ready");
	}
	
	riposte.start();
	riposte.update(dt);
	riposte.end();
	check(!riposte.isReady(), "there must be only one riposte");
	for(int frame = 0; frame < hz; frame++) {
		check(!riposte.update(dt), "nothing must be felt after the riposte landed");
	}
	
}

//! A sword of the player held upright, and the blade of an enemy that passes it from the left to the right
void testMeeting(int hz) {
	
	const glm::vec3 base[2] = { glm::vec3(0.f, -100.f, 0.f), glm::vec3(0.f, -100.f, 0.f) };
	const glm::vec3 tip[2] = { glm::vec3(0.f, -190.f, 0.f), glm::vec3(0.f, -190.f, 0.f) };
	
	for(float distance : { 0.f, 15.f, 25.f }) {
		const float dx = 1500.f / float(hz); // 15 m/s: up to 42 cm from frame to frame
		int met = 0;
		for(float x = -201.f; x < 200.f; x += dx) {
			const glm::vec3 otherBase[2] = { glm::vec3(x, -130.f, 100.f), glm::vec3(x + dx, -130.f, 100.f) };
			const glm::vec3 otherTip[2] = { glm::vec3(x, -130.f, distance), glm::vec3(x + dx, -130.f, distance) };
			glm::vec3 point(1000.f);
			if(vr::findBladeMeeting(base, tip, otherBase, otherTip, vr::ParryDistance, point)) {
				if(!met) {
					check(glm::distance(point, glm::vec3(0.f, -130.f, 0.5f * distance)) < 0.6f * vr::ParryDistance,
					      "the blades must meet between them");
					check(point.x < 0.f, "the blades must meet on the side the blow comes from");
				}
				met++;
			}
		}
		check((met > 0) == (distance < vr::ParryDistance), "blades must meet if they pass near enough, also between frames");
	}
	
}

//! The blade of an enemy that passes in front of the player from the left to the right, or stays there
void testComing(int hz) {
	
	const float dt = 1.f / float(hz);
	const glm::vec3 head(0.f, -160.f, 0.f), feet(0.f);
	const auto isComing = [&](float from, float to, float duration) {
		const glm::vec3 base[2] = { glm::vec3(from, -120.f, 120.f), glm::vec3(to, -120.f, 120.f) };
		const glm::vec3 tip[2] = { glm::vec3(from, -120.f, 30.f), glm::vec3(to, -120.f, 30.f) };
		return vr::isBladeComing(base, tip, duration, head, feet);
	};
	
	for(float speed : { 300.f, 800.f, 2000.f }) { // cm/s
		const float dx = speed * dt;
		for(float x = -300.f; x < 300.f; x += dx) {
			const bool coming = isComing(x, x + dx, dt);
			if(x + dx > -40.f && x + dx < 0.f) {
				check(coming, "a blade in front of the player must still be able to hit");
			}
			if(x > 40.f) {
				check(!coming, "a blade that went past the player must not be able to hit");
			}
		}
	}
	
	check(isComing(20.f, 20.f, 0.f), "a blade that starts at the player must be able to hit");
	check(!isComing(100.f, 100.f, 0.f), "a blade that starts far from the player must not be able to hit");
	check(!isComing(80.f, 80.f, dt), "a blade that stays beside the player must not be able to hit");
	
}

void testSegments() {
	
	float along = -1.f;
	glm::vec3 closest;
	const glm::vec3 o(0.f), x(10.f, 0.f, 0.f);
	
	check(closestSegmentSegment(o, x, glm::vec3(4.f, 3.f, -5.f), glm::vec3(4.f, 3.f, 5.f), along, closest) == 9.f
	      && std::abs(along - 0.4f) < 0.0001f && closest == glm::vec3(4.f, 3.f, 0.f), "segments that cross");
	check(closestSegmentSegment(o, x, glm::vec3(13.f, 4.f, 0.f), glm::vec3(20.f, 4.f, 0.f), along, closest) == 25.f
	      && along == 1.f && closest == glm::vec3(13.f, 4.f, 0.f), "segments one after the other");
	check(closestSegmentSegment(o, x, glm::vec3(0.f, 2.f, 0.f), glm::vec3(10.f, 2.f, 0.f), along, closest) == 4.f,
	      "parallel segments");
	check(closestSegmentSegment(o, o, glm::vec3(3.f, 0.f, 0.f), glm::vec3(3.f, 0.f, 0.f), along, closest) == 9.f,
	      "two points");
	check(closestSegmentSegment(o, x, glm::vec3(5.f, 2.f, 0.f), glm::vec3(5.f, 2.f, 0.f), along, closest) == 4.f
	      && along == 0.5f, "a segment and a point");
	check(closestSegmentSegment(glm::vec3(5.f, 2.f, 0.f), glm::vec3(5.f, 2.f, 0.f), o, x, along, closest) == 4.f
	      && closest == glm::vec3(5.f, 0.f, 0.f), "a point and a segment");
	
}

} // namespace

int main() {
	
	testSegments();
	
	for(int hz : { 36, 72, 90, 120 }) {
		testWeapon(hz);
		testSpentMovement(hz);
		testShield(hz);
		testShieldMotion(hz);
		testShieldTurn(hz);
		testArmSpeed(hz);
		testRiposte(hz);
		testMeeting(hz);
		testComing(hz);
	}
	
	// A dagger that is moved with the hand is slower than a swing, but has to parry
	check(vr::ParryTiming::StartSpeed < vr::SwingStartSpeed, "a movement must parry before it is a swing");
	check(vr::WeaponGuardShare < 0.4f, "a weapon must take less than any shield");
	
	std::cout << "ok\n";
	return 0;
}
