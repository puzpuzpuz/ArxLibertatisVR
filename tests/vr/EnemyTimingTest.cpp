/*
 * Copyright 2026 Arx Libertatis VR contributors <kazakov.s.fl@gmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <cmath>
#include <cstdlib>
#include <iostream>
#include "vr/VREnemyTiming.h"

namespace {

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
	
	std::cout << "ok\n";
	return 0;
}
