/*
 * Copyright 2026 Arx Libertatis VR contributors <kazakov.s.fl@gmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <cmath>
#include <cstdlib>
#include <iostream>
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
			parriedSwing = !m_swing.parry(motion);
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
	check(!motion.getTiming(front).isTimed(), "a shield that is not known must not stop all of a blow");
	for(int frame = 0; frame < hz; frame++) {
		motion.add(dt, down);
	}
	float timed = 0.f;
	for(int frame = 0; frame < 3 * hz; frame++) {
		motion.add(dt, up);
		timed += motion.getTiming(front).isTimed() ? dt : 0.f;
		check(!motion.getTiming(side).isTimed(), "a shield must not stop a blow from the side");
	}
	check(std::abs(timed - vr::ShieldTiming::Window) <= 1.5f * dt, "a shield must stop all of a blow just after it is up");
	
	// Held up all the time, only the enemy walks around the player or the player turns to it
	for(int frame = 0; frame <= hz; frame++) {
		motion.add(dt, up);
		const float angle = 0.5f * Pi * (1.f - float(frame) / float(hz)); // From the side to the front
		check(!motion.getTiming(glm::vec3(150.f * std::sin(angle), 50.f, 150.f * std::cos(angle))).isTimed(),
		      "a shield that is held up must not stop all of a blow when the enemy comes in front of it");
	}
	
	// Not tracked for a while, or no time passes
	for(int frame = 0; frame < hz; frame++) {
		motion.hold(dt);
		motion.add(0.f, down);
	}
	motion.add(dt, up);
	check(!motion.getTiming(front).isTimed(), "a shield that was not tracked must stay where it was");
	
	// Down again and up
	for(int frame = 0; frame < hz; frame++) {
		motion.add(dt, down);
		check(!motion.getTiming(front).isTimed(), "a lowered shield must not stop a blow");
	}
	motion.add(dt, up);
	check(motion.getTiming(front).isTimed(), "a shield that is raised again must stop all of a blow");
	motion.clear();
	motion.add(dt, up);
	check(!motion.getTiming(front).isTimed(), "a shield that is only known now must not stop all of a blow");
	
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
