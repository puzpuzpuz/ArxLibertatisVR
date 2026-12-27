/*
 * Copyright 2026 Arx Libertatis VR contributors <kazakov.s.fl@gmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include "vr/VREnemyTiming.h"
#include "vr/VRSwing.h"

namespace {

const float Pi = 3.14159265f;

void check(bool condition, const char * name) {
	if(!condition) {
		std::cerr << "FAIL: " << name << '\n';
		std::exit(1);
	}
}

//! How long it takes on average until something with this chance in every frame of the game happens (s)
float getAverageWait(float chance, int hz) {
	const float dt = 1.f / float(hz);
	float average = 0.f;
	float waiting = 1.f; // The chance that it did not happen yet
	for(int frame = 1; frame < 100000; frame++) {
		float now = waiting * vr::getFrameChance(chance, dt);
		average += now * float(frame) * dt;
		waiting -= now;
	}
	return average;
}

//! Strikes one after the other for 30 s: how many of them enemies notice
int countNoticed(float strike, float pause, float interval, int hz) {
	const float dt = 1.f / float(hz);
	vr::NoticedStrike noticed;
	int count = 0;
	bool before = false;
	for(int frame = 0; frame < 30 * hz; frame++) {
		noticed.update(dt, std::fmod(float(frame) * dt, strike + pause) < strike, interval);
		count += (noticed.isNoticed() && !before);
		before = noticed.isNoticed();
	}
	return count;
}

//! What enemies notice of a movement that goes on for 30 s
struct Noticed {
	int count = 0;
	float longest = 0.f; // s without a break
	
	void add(bool noticed, float dt) {
		count += (noticed && m_current == 0.f);
		m_current = noticed ? m_current + dt : 0.f;
		longest = std::max(longest, m_current);
	}
	
private:
	
	float m_current = 0.f;
	
};

//! Waving the weapon around in a figure eight without hitting anything, like in updateWeaponSwing in VRCombat
Noticed wave(float duration, int hz) {
	const float dt = 1.f / float(hz);
	vr::Swing swing;
	vr::StrikeWindow window;
	vr::NoticedStrike noticed;
	Noticed result;
	for(int frame = 0; frame < 30 * hz; frame++) {
		float angle = Pi * float(frame) * dt / duration;
		glm::vec3 tip(-0.8f * std::cos(angle), 0.2f * std::sin(2.f * angle), 0.f);
		float distance = swing.tracked ? glm::distance(tip, swing.previous) : 0.f;
		if(vr::updateSwing(swing, tip, dt)) {
			swing.armed = false;
			window.clear();
		}
		window.add(dt, distance, swing.speed);
		swing.armed = swing.active && (swing.armed || window.isBackswing());
		noticed.update(dt, swing.armed, vr::StrikeRecovery::WeaponStrikeTime);
		result.add(noticed.isNoticed(), dt);
	}
	return result;
}

//! Punches in the air with both hands in turn, one every period (s), like in updateFistSwings in VRCombat
Noticed box(float period, int hz) {
	const float dt = 1.f / float(hz);
	const float jab = 0.35f; // s out and back
	vr::Swing hands[2];
	vr::NoticedStrike noticed;
	Noticed result;
	for(int frame = 0; frame < 30 * hz; frame++) {
		bool striking = false;
		for(int hand = 0; hand < 2; hand++) {
			float time = std::fmod(float(frame) * dt + float(hand) * period, 2.f * period);
			float reach = (time < jab) ? 0.3f * (1.f - std::cos(2.f * Pi * time / jab)) : 0.f;
			vr::updateSwing(hands[hand], glm::vec3(0.f, 0.f, -reach), dt);
			striking = striking || (hands[hand].active && hands[hand].peakSpeed >= vr::PunchFullSpeed);
		}
		noticed.update(dt, striking, vr::StrikeRecovery::PunchTime);
		result.add(noticed.isNoticed(), dt);
	}
	return result;
}

} // namespace

int main() {
	
	// The chances of the game at its frame rate, and as often per second at any other
	for(float chance : { 0.03f, 0.1f, 0.15f }) {
		check(std::abs(vr::getFrameChance(chance, 1.f / 30.f) - chance) < 0.0001f, "the chance of the game at 30 fps");
		const float expected = getAverageWait(chance, 30);
		for(int hz : { 36, 72, 90, 120 }) {
			// A frame more or less is the only difference
			check(std::abs(getAverageWait(chance, hz) - expected) < 1.f / 30.f, "as often per second at any frame rate");
		}
	}
	check(vr::getFrameChance(0.1f, 0.f) == 0.f, "nothing happens in no time");
	check(vr::getFrameChance(0.1f, -1.f) == 0.f, "nothing happens in negative time");
	
	for(int hz : { 36, 72, 90, 120 }) {
		
		// Slow strikes are all noticed, of fast ones as many as the game's strikes can follow each other
		check(countNoticed(0.2f, 1.8f, 1.6f, hz) == 15, "enemies must notice every slow strike");
		int fast = countNoticed(0.2f, 0.2f, 1.6f, hz);
		check(fast >= 14 && fast <= 19, "enemies must notice fast strikes as often as those of the game");
		
		// Also if they go on without a break: otherwise enemies would dodge all the time, or only once
		const float MaxTime = vr::NoticedStrike::MaxTime + 1.5f / float(hz); // In whole frames
		for(float duration : { 0.25f, 0.4f, 0.6f }) {
			Noticed waving = wave(duration, hz);
			check(waving.count >= 17 && waving.count <= 19, "waving the weapon must be noticed as often as strikes");
			check(waving.longest < MaxTime, "waving the weapon must not be noticed all the time");
		}
		for(float period : { 0.2f, 0.3f, 0.4f, 0.5f }) {
			Noticed boxing = box(period, hz);
			check(boxing.count >= 18 && boxing.count <= 28, "punches in turn must be noticed as often as those of the game");
			check(boxing.longest < MaxTime, "punches in turn must not be noticed all the time");
		}
		
	}
	
	// During a blow, an enemy turns as far in a second at any frame rate, and not far enough to follow a sidestep
	check(vr::getStrikeTurn(-1.f) == 0.f, "an enemy must not turn in negative time");
	for(int hz : { 36, 72, 90, 120 }) {
		float turned = 0.f;
		for(int frame = 0; frame < hz / 2; frame++) {
			turned += vr::getStrikeTurn(1.f / float(hz));
		}
		check(std::abs(turned - 0.5f * vr::getStrikeTurn(1.f)) < 0.01f, "an enemy must turn as fast at any frame rate");
		const float sidestep = std::atan2(50.f, 110.f) * 180.f / Pi; // 50 cm to the side, 110 cm away, in half a second
		check(turned < 0.75f * sidestep, "a sidestep must get out of the blow");
	}
	
	// An enemy strikes from where its weapon reaches the player, and always from where it stops walking
	const float GameDistance = 220.f;
	struct Weapon { float length; float reach; }; // cm, and from where half of the blows hit (simulated)
	for(const Weapon & weapon : { Weapon{ 44.f, 140.f }, Weapon{ 76.f, 170.f }, Weapon{ 86.f, 170.f },
	                              Weapon{ 108.f, 200.f } }) {
		const float distance = vr::getStrikeDistance(weapon.length, 100.f, GameDistance);
		check(distance < weapon.reach, "an enemy must not strike from where most blows fall short");
		check(distance > weapon.reach - 30.f, "an enemy must not come closer than needed to strike");
	}
	for(float stop : { 0.f, 100.f, 150.f, 199.f }) {
		check(vr::getStrikeDistance(0.f, stop, GameDistance) > stop, "an enemy must strike from where it stops");
	}
	check(vr::getStrikeDistance(200.f, 100.f, GameDistance) == GameDistance, "not farther than in the game");
	check(vr::getStrikeDistance(50.f, 400.f, GameDistance) == GameDistance, "not farther than in the game");
	
	// The blade of an enemy is followed from frame to frame of the same blow
	for(int hz : { 36, 72, 90, 120 }) {
		const double dt = 1.0 / double(hz);
		const double start = 100000.0; // s, after a day of playing
		vr::EnemyBlade blade;
		glm::vec3 last(0.f);
		for(int frame = 0; frame < hz; frame++) {
			const float angle = Pi * float(frame) / float(hz);
			const glm::vec3 base(10.f, -100.f, 0.f);
			const glm::vec3 tip = base + 90.f * glm::vec3(std::cos(angle), 0.f, std::sin(angle));
			for(int again = 0; again < 2; again++) { // Asking twice in a frame changes nothing
				blade.update(start + double(frame) * dt, base, tip);
				check(blade.tip(1) == tip && blade.base(1) == base, "the blade must be where it is now");
				check(blade.tip(0) == (frame == 0 ? tip : last), "the blade must come from where it was in the last frame");
			}
			last = tip;
		}
		// The next blow, and one after loading a save: not from where the last one ended
		for(double time : { start + 2.0, 50.0 }) {
			const glm::vec3 tip(0.f, -50.f, float(time));
			blade.update(time, glm::vec3(0.f), tip);
			check(blade.tip(0) == tip && blade.tip(1) == tip, "a new blow must not start at the end of the last one");
		}
	}
	
	// Only from its start until its end
	vr::NoticedStrike noticed;
	check(!noticed.isNoticed(), "nothing to notice before the first strike");
	noticed.update(0.01f, true, 1.6f);
	check(noticed.isNoticed(), "the first strike must be noticed");
	noticed.update(0.01f, true, 1.6f);
	check(noticed.isNoticed(), "a strike must be noticed until its end");
	noticed.update(0.01f, false, 1.6f);
	check(!noticed.isNoticed(), "a strike must not be noticed after its end");
	noticed.update(1.f, true, 1.6f);
	check(!noticed.isNoticed(), "a strike right after a noticed one must not be noticed");
	noticed.update(1.f, true, 1.6f);
	check(!noticed.isNoticed(), "a strike must be noticed from its start or not at all");
	noticed.update(0.01f, false, 1.6f);
	noticed.update(0.01f, true, 1.6f);
	check(noticed.isNoticed(), "the next strike must be noticed after a while");
	noticed.update(vr::NoticedStrike::MaxTime, true, 1.6f);
	check(!noticed.isNoticed(), "a strike must not be noticed until its end if it goes on");
	noticed.update(1.f, true, 1.6f);
	check(!noticed.isNoticed(), "a strike that goes on must not be noticed again too soon");
	noticed.update(0.2f, true, 1.6f);
	check(noticed.isNoticed(), "a strike that goes on must be noticed again like the next one");
	
	std::cout << "ok\n";
	return 0;
}
