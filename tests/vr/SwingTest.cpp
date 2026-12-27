/*
 * Copyright 2026 Arx Libertatis VR contributors <kazakov.s.fl@gmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <vector>
#include "vr/VRSwing.h"

namespace {

const float Pi = 3.14159265f;

void check(bool condition, const char * name) {
	if(!condition) {
		std::cerr << "FAIL: " << name << '\n';
		std::exit(1);
	}
}

//! A part of a movement along a line: speeds up to the peak and stops again
struct Move {
	float peak;     // m/s, negative for back
	float duration; // s
};

//! How far it went after this time of the movement (m), the same at any frame rate
float getDistance(const Move & move, float time) {
	return move.peak * move.duration / Pi * (1.f - std::cos(Pi * std::min(time / move.duration, 1.f)));
}

struct Hit {
	float time;
	float ratio;
};

//! A weapon swung like in updateWeaponSwing in VRCombat
class Weapon {
	
public:
	
	std::vector<Hit> hits;
	
	/*!
	 * \param length   To the tracked point (m)
	 * \param fullTime Of the game's strongest strike (s)
	 */
	Weapon(float length, float fullTime) : m_length(length), m_fullTime(fullTime) { }
	
	/*!
	 * Move the weapon in a frame
	 *
	 * \param tip      Where it is now
	 * \param touching The blade touched an enemy since the last frame
	 */
	void move(const glm::vec3 & tip, bool touching, float dt) {
		glm::vec3 motion = m_swing.tracked ? tip - m_swing.previous : glm::vec3(0.f);
		bool started = vr::updateSwing(m_swing, tip, dt);
		if(started) {
			m_swing.armed = false;
			m_window.clear();
		}
		if(m_pullBack.isStuck()) {
			m_pullBack.update(motion, started, touching);
		}
		if(m_pullBack.isPullBack(motion)) {
			m_window.clear();
		} else {
			m_window.add(dt, glm::length(motion), m_swing.speed);
		}
		m_recovery.update(dt, m_fullTime);
		m_time += dt;
		if(!m_swing.active) {
			return;
		}
		m_swing.armed = m_swing.armed || m_window.isBackswing();
		if(!m_swing.armed || m_swing.speed < 2.f || m_swing.hit || !touching) {
			return;
		}
		float ratio = std::min(vr::getStrikeRatio(m_swing, vr::getWeaponSwingScale(m_length)), m_recovery.getMaxRatio());
		m_recovery.strike(ratio, m_fullTime);
		m_pullBack.strike(motion);
		m_swing.strike(motion);
		hits.push_back({ m_time - dt, ratio });
	}
	
private:
	
	vr::Swing m_swing;
	vr::StrikeWindow m_window;
	vr::PullBack m_pullBack;
	vr::StrikeRecovery m_recovery;
	float m_length;
	float m_fullTime;
	float m_time = 0.f;
	
};

/*!
 * Swings a weapon along a line: an enemy is in the way, from 0 m to its thickness
 *
 * \param start    Where the tip starts (m), negative is in front of the enemy
 * \param length   Of the weapon to the tracked point (m)
 * \param fullTime Of the game's strongest strike (s)
 * \param second   Where a second enemy starts, as thick as the first one (m), 0 for none
 * \param arm      Where an arm of the first enemy starts, 0.1 m thick (m), 0 for none
 */
std::vector<Hit> strike(const std::vector<Move> & moves, float start, float length, float fullTime, int hz,
                        float thickness = 0.4f, float second = 0.f, float arm = 0.f) {
	
	const float dt = 1.f / float(hz);
	Weapon weapon(length, fullTime);
	float position = start;
	float previous = start;
	for(const Move & move : moves) {
		const float from = start;
		start += getDistance(move, move.duration);
		for(float t = 0.f; t < move.duration; t += dt) {
			position = from + getDistance(move, t);
			auto touches = [&](float front, float size) {
				return std::max(position, previous) > front && std::min(position, previous) < front + size;
			};
			bool touching = touches(0.f, thickness) || (second != 0.f && touches(second, thickness))
			                || (arm != 0.f && touches(arm, 0.1f));
			previous = position;
			weapon.move(glm::vec3(0.f, 0.f, -position), touching, dt);
		}
	}
	return weapon.hits;
}

/*!
 * Slashes left and right through an enemy 0.4 m wide without a break, the tip draws a flat figure eight 1.6 m wide
 *
 * \param duration Of each slash (s)
 * \param height   How far the tip goes up and down (m), 0 for a straight line
 */
std::vector<Hit> slash(int slashes, float duration, float height, float length, float fullTime, int hz) {
	
	const float dt = 1.f / float(hz);
	Weapon weapon(length, fullTime);
	float previous = -0.8f;
	for(float time = 0.f; time < duration * float(slashes); time += dt) {
		float angle = Pi * time / duration;
		glm::vec3 tip(-0.8f * std::cos(angle), height * std::sin(2.f * angle), 0.f);
		weapon.move(tip, std::min(previous, tip.x) < 0.2f && std::max(previous, tip.x) > -0.2f, dt);
		previous = tip.x;
	}
	return weapon.hits;
}

/*!
 * Swings the weapon around the player at an even speed, from 0 degrees, past enemies 0.4 m wide
 *
 * \param radius   Of the circle the tip draws (m)
 * \param angle    How far it goes (degrees)
 * \param duration For that (s)
 * \param enemies  Where they are (degrees), again after each full circle
 */
std::vector<Hit> sweep(float radius, float angle, float duration, const std::vector<float> & enemies, int hz) {
	
	const float dt = 1.f / float(hz);
	const float halfWidth = 0.2f / radius * 180.f / Pi;
	Weapon weapon(0.53f, vr::StrikeRecovery::WeaponStrikeTime + 1.5f);
	float previous = 0.f;
	for(float time = 0.f; time <= duration; time += dt) {
		const float now = angle * time / duration;
		bool touching = false;
		for(float enemy : enemies) {
			for(float at = enemy; at - halfWidth < angle; at += 360.f) {
				touching = touching || (previous < at + halfWidth && now > at - halfWidth);
			}
		}
		const float a = now * Pi / 180.f;
		weapon.move(glm::vec3(-radius * std::cos(a), 0.f, -radius * std::sin(a)), touching, dt);
		previous = now;
	}
	return weapon.hits;
}

/*!
 * One swing of the tip, seen by the game at this frame rate
 *
 * \param phase When the first frame is, as a part of a frame: from 0 to 1
 * \param armed Set to whether it is fast and wide enough to strike
 * \return its strike ratio
 */
float swingOnce(const Move & move, int hz, float phase, bool & armed) {
	
	const float dt = 1.f / float(hz);
	vr::Swing swing;
	vr::StrikeWindow window;
	glm::vec3 tip(0.f);
	armed = false;
	vr::updateSwing(swing, tip, dt);
	for(float time = phase * dt; time < move.duration + dt; time += dt) {
		tip.x = getDistance(move, time);
		float distance = glm::distance(tip, swing.previous);
		if(vr::updateSwing(swing, tip, dt)) {
			window.clear();
		}
		window.add(dt, distance, swing.speed);
		armed = armed || (swing.active && window.isBackswing());
	}
	return vr::getStrikeRatio(swing, vr::WeaponSwing);
}

/*!
 * Punches like updateFistSwings in VRCombat: an enemy is in the way, touched from 0 m (up to thickness, 0 for deep)
 *
 * \param start     Where the fist starts (m), negative is in front of the enemy
 * \param thickness Of the enemy along the punch (m), 0 for unbounded
 */
std::vector<Hit> punch(const std::vector<Move> & moves, float start, int hz, float thickness = 0.f) {
	
	const float dt = 1.f / float(hz);
	const glm::vec3 towards(0.f, 0.f, -1.f);
	vr::Swing swing;
	vr::StrikeRecovery recovery;
	std::vector<Hit> hits;
	float position = start;
	float time = 0.f;
	for(const Move & move : moves) {
		const float from = start;
		start += getDistance(move, move.duration);
		for(float t = 0.f; t < move.duration; t += dt, time += dt) {
			position = from + getDistance(move, t);
			glm::vec3 fist(0.f, 0.f, -position);
			glm::vec3 motion = swing.tracked ? fist - swing.previous : glm::vec3(0.f);
			vr::updateSwing(swing, fist, dt);
			recovery.update(dt, vr::StrikeRecovery::PunchTime);
			bool touching = position > 0.f && (thickness <= 0.f || position < thickness);
			if(!swing.active || swing.hit || !touching || !vr::updatePunch(swing, motion, towards)) {
				continue;
			}
			float ratio = std::min(vr::getPunchRatio(swing), recovery.getMaxRatio());
			recovery.strike(ratio, vr::StrikeRecovery::PunchTime);
			swing.hit = true;
			hits.push_back({ time, ratio });
		}
	}
	return hits;
}

//! Swing at the enemy and back out again and again, for this long
std::vector<Move> fight(const Move & in, const Move & out, float seconds) {
	std::vector<Move> moves;
	for(float time = 0.f; time < seconds; time += in.duration + out.duration + 0.2f) {
		moves.push_back(in);
		moves.push_back({ 0.f, 0.1f });
		moves.push_back(out);
		moves.push_back({ 0.f, 0.1f });
	}
	return moves;
}

float sum(const std::vector<Hit> & hits) {
	float total = 0.f;
	for(const Hit & hit : hits) {
		total += hit.ratio;
	}
	return total;
}

} // namespace

int main() {
	
	const float Bone = 0.435f; // m to the tracked point
	const float ShortSword = 0.53f;
	const float LongSword = 0.68f;
	const float FullTime = vr::StrikeRecovery::WeaponStrikeTime + 1.5f;
	
	// 36: a headset at 72 Hz that shows every frame twice
	for(int hz : { 36, 72, 90, 120 }) {
		
		// One hard swing through the enemy, then pulling the weapon back out slowly: one hit
		std::vector<Hit> hits = strike({ { 12.f, 0.2f }, { 0.f, 0.1f }, { -3.5f, 0.5f } }, -1.3f, ShortSword, FullTime, hz);
		check(hits.size() == 1, "pulling the weapon back must not be a second hit");
		
		// The same right away, without a stop between the swing and pulling back
		hits = strike({ { 15.f, 0.25f }, { -3.5f, 0.5f } }, -1.2f, ShortSword, FullTime, hz);
		check(hits.size() == 1, "pulling the weapon back at once must not be a second hit");
		
		// However fast it is
		hits = strike({ { 12.f, 0.2f }, { 0.f, 0.1f }, { -9.f, 0.25f } }, -1.3f, ShortSword, FullTime, hz);
		check(hits.size() == 1, "pulling the weapon back fast must not be a second hit");
		
		// A real strike back through the enemy counts: it comes from the other side
		hits = strike({ { 12.f, 0.25f }, { 0.f, 0.15f }, { -12.f, 0.25f } }, -1.f, ShortSword, FullTime, hz);
		check(hits.size() == 2, "a backhand strike must hit");
		
		// Also when the swing before it stopped right behind the enemy
		hits = strike({ { 12.f, 0.2f }, { 0.f, 0.2f }, { -12.f, 0.25f } }, -1.f, ShortSword, FullTime, hz);
		check(hits.size() == 2, "a backhand strike from right behind the enemy must hit");
		
		// So does a strike from inside of one enemy back at another one behind the start
		hits = strike({ { 12.f, 0.14f }, { 0.f, 0.2f }, { -14.f, 0.25f } }, -0.8f, ShortSword, FullTime, hz, 0.4f, -1.8f);
		check(hits.size() == 2, "a strike back must hit another enemy");
		
		// But not the arm of the same enemy beside its body
		hits = strike({ { 12.f, 0.14f }, { 0.f, 0.2f }, { -14.f, 0.25f } }, -0.8f, ShortSword, FullTime, hz, 0.4f, 0.f, -0.3f);
		check(hits.size() == 1, "pulling the weapon back past an arm must not be a second hit");
		
		// An enemy so close that the blade does not leave it: every strike forward counts
		hits = strike(fight({ 9.f, 0.12f }, { -9.f, 0.12f }, 4.f), 0.05f, ShortSword, FullTime, hz, 1.f);
		check(hits.size() == 10, "every strike at a very close enemy must hit, and no pulling back");
		
		// Small fast strikes and wide slower ones still count, moving the weapon against the enemy does not
		hits = strike({ { 7.f, 0.12f } }, -0.2f, ShortSword, FullTime, hz);
		check(hits.size() == 1, "a short fast strike must hit");
		hits = strike({ { 5.f, 0.4f } }, -0.8f, ShortSword, FullTime, hz);
		check(hits.size() == 1, "a wide slower strike must hit");
		hits = strike({ { 3.f, 0.5f } }, -0.5f, ShortSword, FullTime, hz);
		check(hits.empty(), "moving the weapon against the enemy must not hit");
		
		// Slashing back and forth without a break: every slash hits, along a line and in a curve
		for(float duration : { 0.25f, 0.3f, 0.4f, 0.5f }) {
			for(float height : { 0.f, 0.05f, 0.1f, 0.2f, 0.3f, 0.5f }) {
				hits = slash(10, duration, height, ShortSword, FullTime, hz);
				check(hits.size() == 10, "every slash back and forth must hit");
			}
		}
		
		// One wide sweep around the player is one swing, also if it turns far after the hit: it hits only the first enemy
		for(float radius : { 0.7f, 0.95f, 1.2f }) {
			for(float duration : { 0.25f, 0.3f, 0.35f }) {
				for(float first : { 40.f, 60.f, 90.f }) {
					for(float second : { 130.f, 150.f, 170.f }) {
						hits = sweep(radius, 180.f, duration, { first, second }, hz);
						check(hits.size() == 1, "a wide sweep must hit only one enemy");
					}
				}
			}
		}
		
		// Swinging the weapon round and round hits once each time it comes around
		for(float radius : { 0.5f, 0.7f, 0.95f }) {
			for(float duration : { 0.4f, 0.5f }) {
				hits = sweep(radius, 5.f * 360.f, 5.f * duration, { 90.f }, hz);
				check(hits.size() == 5, "every full circle must hit");
			}
		}
		
		// Punches: one for each jab, not another one for pulling the fist back, also if it stays at the enemy
		for(float pause : { 0.1f, 0.2f, 0.3f }) {
			hits = punch({ { 5.f, 0.12f }, { 0.f, pause }, { -4.f, 0.15f }, { 0.f, 0.3f } }, -0.1f, hz);
			check(hits.size() == 1, "pulling the fist back must not be a second punch");
		}
		std::vector<Move> jabs;
		std::vector<Move> slowJabs;
		std::vector<Move> windUps;
		for(int i = 0; i < 10; i++) {
			jabs.insert(jabs.end(), { { 5.f, 0.12f }, { 0.f, 0.2f }, { -5.f, 0.12f }, { 0.f, 0.2f } });
			slowJabs.insert(slowJabs.end(), { { 5.f, 0.12f }, { 0.f, 0.2f }, { -3.f, 0.2f }, { 0.f, 0.6f } });
			windUps.insert(windUps.end(), { { -3.f, 0.15f }, { 0.f, 0.1f }, { 6.f, 0.12f }, { 0.f, 0.15f },
			                                { -0.5f, 0.55f }, { 0.f, 0.3f } });
		}
		for(float start : { -0.3f, -0.1f, 0.05f, 0.5f }) {
			
			hits = punch(jabs, start, hz);
			check(hits.size() == 10, "every jab must hit, however close the enemy is");
			check(sum(hits) < 1.f + 10.f * 0.64f / vr::StrikeRecovery::PunchTime + 0.1f,
			      "fast punches must not do more damage than those of the game");
			
			// At the pace of the game's punches normal ones do the full damage
			hits = punch(slowJabs, start, hz);
			check(hits.size() == 10 && sum(hits) > 9.5f, "a normal punch must do the full damage");
			
			// Drawing the fist back first is not the punch, also if it touches the enemy all the time
			hits = punch(windUps, std::max(start, -0.1f), hz);
			check(hits.size() == 10 && sum(hits) > 9.5f, "a punch after drawing the fist back must hit");
			check(hits[0].time > 0.25f && hits[0].time < 0.4f, "drawing the fist back must not hit");
			
			// Trembling at the enemy after drawing the fist back fast is no punch either
			hits = punch({ { 5.f, 0.12f }, { 0.f, 0.2f }, { -8.f, 0.08f }, { 1.5f, 0.05f }, { -1.5f, 0.05f }, { 1.5f, 0.05f },
			               { 0.f, 0.3f } }, std::max(start, 0.3f), hz);
			check(hits.size() == 1, "a trembling fist must not hit");
			
			// The harder the stronger, also if the punch starts at the enemy
			float touch = sum(punch({ { 1.8f, 0.3f }, { 0.f, 0.3f } }, start, hz));
			float light = sum(punch({ { 2.6f, 0.25f }, { 0.f, 0.3f } }, start, hz));
			float hard = sum(punch({ { 8.f, 0.1f }, { 0.f, 0.3f } }, start, hz));
			check(touch < 0.3f && touch < light && light < 0.7f && hard > 0.95f, "a harder punch must be stronger");
			
		}
		
		/*
		 * A fast punch crossing a thin target while still speeding up must still land at full strength. Not at 36 Hz: there
		 * the fist can be in front of the target in one frame and behind it in the next one.
		 */
		if(hz >= 72) {
			hits = punch({ { 8.f, 0.1f }, { 0.f, 0.2f } }, -0.05f, hz, 0.2f);
			check(hits.size() == 1 && hits[0].ratio > 0.95f, "a fast punch through a thin target must hit");
		}
		
		// The first strike of a fight can be a heavy one
		hits = strike({ { 24.f, 0.3f } }, -2.4f, ShortSword, FullTime, hz);
		check(hits.size() == 1 && hits[0].ratio > 0.95f, "the first heavy strike must not be limited");
		
		/*
		 * Hard swings for 30 s: at most the damage of the game's fully charged strikes in that time. Normal swings do
		 * nearly as much as before.
		 */
		const float Seconds = 30.f;
		const float most = 1.f + Seconds / FullTime;
		hits = strike(fight({ 24.f, 0.3f }, { -24.f, 0.3f }, Seconds), -2.4f, ShortSword, FullTime, hz);
		check(hits.size() > 50, "every hard swing must hit");
		check(sum(hits) < most * 1.05f, "hard swings must not do more damage than the game's charged strikes");
		check(sum(hits) > most * 0.9f, "hard swings must do the damage of the game's charged strikes");
		hits = strike(fight({ 8.f, 0.35f }, { -8.f * 0.35f / 0.9f, 0.9f }, Seconds), -1.f, ShortSword, FullTime, hz);
		check(hits.size() > 18 && hits.back().ratio > 0.17f, "normal swings must not be limited");
		
	}
	
	// The same swing is as strong at any frame rate, whenever its frames are, and a flick of 0.1 s strikes
	for(const Move & move : { Move{ 7.f, 0.1f }, Move{ 9.f, 0.18f }, Move{ 16.f, 0.22f }, Move{ 18.f, 0.25f } }) {
		bool armed = false;
		const float expected = swingOnce(move, 90, 0.f, armed);
		check(armed, "a fast swing must strike");
		for(int hz : { 36, 72, 90, 120 }) {
			for(float phase = 0.f; phase < 1.f; phase += 0.1f) {
				float ratio = swingOnce(move, hz, phase, armed);
				check(armed, "a fast swing must strike at any frame rate");
				check(std::abs(ratio - expected) < 0.05f, "a swing must be as strong at any frame rate");
			}
		}
	}
	
	// Pulling the weapon back out to the side is no strike either, a strike at another angle is one
	const glm::vec3 slash(-0.1f, 0.f, 0.f);
	vr::PullBack pullBack;
	check(!pullBack.isPullBack(-slash), "nothing to pull back before the first hit");
	pullBack.strike(slash);
	check(pullBack.isPullBack(-slash), "going back is pulling back");
	check(pullBack.isPullBack(glm::vec3(-0.02f, 0.f, 0.1f)), "going to the side is pulling back");
	check(!pullBack.isPullBack(glm::vec3(-0.1f, 0.1f, 0.f)), "a strike at another angle is not pulling back");
	check(!pullBack.isPullBack(glm::vec3(0.f)), "not moving is not pulling back");
	
	// The same movement of the arm is as strong with any weapon: the tip is faster by the length
	auto swingWith = [](float length) {
		const float ArmLength = 0.4f;
		vr::Swing swing;
		swing.peakSpeed = 15.f * (ArmLength + length) / (ArmLength + 0.435f);
		swing.distance = 1.6f * (ArmLength + length) / (ArmLength + 0.435f);
		return vr::getStrikeRatio(swing, vr::getWeaponSwingScale(length));
	};
	check(std::abs(swingWith(LongSword) - swingWith(Bone)) < 0.001f, "a longer weapon must not make a swing stronger");
	vr::SwingScale scale = vr::getWeaponSwingScale(Bone);
	check(std::abs(scale.heavySpeed - vr::WeaponSwing.heavySpeed) < 0.001f, "the bone must keep the measured scale");
	
	// The strength: a light hit takes little of it, a heavy one all, and it comes back
	vr::StrikeRecovery recovery;
	check(recovery.getMaxRatio() == 1.f, "full strength at first");
	recovery.strike(0.1f);
	check(std::abs(recovery.getMaxRatio() - 0.9f) < 0.001f, "a tap must not spoil the heavy strike after it");
	recovery.strike(1.f);
	check(recovery.getMaxRatio() == vr::StrikeRecovery::MinRatio, "the weakest strike is always possible");
	recovery.update(1.f, 2.f);
	check(std::abs(recovery.getMaxRatio() - 0.5f) < 0.001f, "half of the strength after half of the time");
	recovery.update(-1.f, 2.f);
	recovery.update(1.f, 0.f);
	check(std::abs(recovery.getMaxRatio() - 0.5f) < 0.001f, "no time or no strike time changes nothing");
	recovery.update(10.f, 2.f);
	check(recovery.getMaxRatio() == 1.f, "not more than the full strength");
	recovery.strike(1.f);
	recovery.reset();
	check(recovery.getMaxRatio() == 1.f, "full strength after a reset");
	
	// A hit that the armor turned aside takes half of it: the next one can still be strong
	check(recovery.getStrength() == 1.f, "the gauge must show the full strength");
	recovery.strike(1.f * vr::StrikeRecovery::GlanceCost, FullTime);
	check(std::abs(recovery.getMaxRatio() - 0.5f) < 0.001f, "a glancing blow must take less strength than a hit");
	recovery.strike(1.f);
	check(recovery.getStrength() == 0.f, "the gauge must be empty after the strongest hit");
	recovery.reset();
	
	// Putting a weapon away does not speed up recovery from its hit to the pace of punches
	recovery.strike(1.f, FullTime);
	recovery.update(1.f, 0.f);
	check(recovery.getMaxRatio() == vr::StrikeRecovery::MinRatio, "no strike time still changes nothing");
	recovery.update(vr::StrikeRecovery::PunchTime, vr::StrikeRecovery::PunchTime);
	check(recovery.getMaxRatio() < 0.5f, "sheathing a weapon must not speed up recovery");
	recovery.update(FullTime, vr::StrikeRecovery::PunchTime);
	check(recovery.getMaxRatio() == 1.f, "full strength after the weapon's recovery time");
	recovery.strike(1.f, vr::StrikeRecovery::PunchTime);
	recovery.update(vr::StrikeRecovery::PunchTime, vr::StrikeRecovery::PunchTime);
	check(recovery.getMaxRatio() == 1.f, "punches recover at their own pace once the weapon hit is recovered");
	
	std::cout << "ok\n";
	return 0;
}
