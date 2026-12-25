/*
 * Copyright 2026 Arx Libertatis VR contributors <kazakov.s.fl@gmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include "vr/VRViewHeight.h"

namespace {

void check(bool condition, const char * name) {
	if(!condition) {
		std::cerr << "FAIL: " << name << '\n';
		std::exit(1);
	}
}

//! The largest change of the height and of the vertical speed in one frame, and how far the view is behind the player
struct Smoothness {
	
	float step = 0.f; // cm
	float jerk = 0.f; // cm/s
	float behind = 0.f; // cm
	
	void add(float height, float player, float dt) {
		if(m_frames > 0) {
			float speed = (height - m_height) / dt;
			step = std::max(step, std::abs(height - m_height));
			jerk = std::max(jerk, std::abs(speed - m_speed));
			m_speed = speed;
		}
		behind = std::max(behind, std::abs(height - player));
		m_height = height;
		m_frames++;
	}
	
private:
	
	int m_frames = 0;
	float m_height = 0.f;
	float m_speed = 0.f;
	
};

} // namespace

int main() {
	
	float stairsBehind[3];
	size_t rate = 0;
	
	for(int hz : { 72, 90, 120 }) {
		
		const float dt = 1.f / float(hz);
		
		// Up the stairs like measured in the game: 25 cm in one frame, a step every 0.18 s (y points down)
		vr::ViewHeight view;
		Smoothness stairs;
		glm::vec3 player(0.f);
		float highest = 0.f;
		for(int frame = 0; frame < 4 * hz; frame++) {
			float t = float(frame) * dt;
			player = glm::vec3(0.f, -25.f * std::floor(std::min(t, 2.f) / 0.18f), std::min(t, 2.f) * 266.f);
			view.update(player, false, dt);
			stairs.add(view.get(player), player.y, dt);
			highest = std::min(highest, view.get(player));
		}
		check(stairs.step < 3.f, "no jumps on stairs");
		check(stairs.jerk < 30.f, "even speed on stairs");
		check(stairs.behind < 45.f, "not far behind on stairs");
		check(highest >= player.y - 0.01f, "never above the player after the stairs");
		check(std::abs(view.get(player) - player.y) < 0.1f, "at the height of the player soon after the stairs");
		stairsBehind[rate++] = stairs.behind;
		
		// The top of a ladder: 200 cm/s, then 55 cm in one frame
		view.reset();
		Smoothness ladder;
		player = glm::vec3(0.f);
		for(int frame = 0; frame < 3 * hz; frame++) {
			if(frame < hz) {
				player.y -= 200.f * dt;
			} else if(frame == hz) {
				player.y -= 55.f;
			}
			view.update(player, false, dt);
			ladder.add(view.get(player), player.y, dt);
		}
		check(ladder.step < 7.f, "no jump at the top of a ladder");
		check(ladder.behind < 100.f, "not far behind on a ladder");
		
		// Level ground: exactly at the player
		view.reset();
		for(int frame = 0; frame < hz; frame++) {
			player = glm::vec3(float(frame) * 266.f * dt, 300.f, 0.f);
			view.update(player, false, dt);
			check(view.get(player) == player.y, "no change on level ground");
		}
		
		// A jump is not delayed
		for(int frame = 0; frame < hz / 5; frame++) {
			player.y -= 650.f * dt;
			view.update(player, true, dt);
			check(std::abs(view.get(player) - player.y) < 0.01f, "a jump moves the view at once");
		}
		
		// Nor is a teleport, also before the next update and in the same frame
		player.y += 500.f;
		check(view.get(player) == player.y, "no delay after a teleport before the update");
		view.update(player, false, dt);
		check(view.get(player) == player.y, "no delay after a teleport");
		
		// A step before a jump is still smoothed during the jump
		player.y -= 25.f;
		view.update(player, false, dt);
		float before = view.get(player) - player.y;
		player.y -= 9.f;
		view.update(player, true, dt);
		float after = view.get(player) - player.y;
		check(after > 0.f && after < before && before - after < 3.f, "a step is still smoothed in the air");
		
		// The view moves up evenly behind the player, then a jump: not faster than the player because it moved already
		view.reset();
		for(int frame = 0; frame < hz; frame++) {
			player.y -= 200.f * dt;
			view.update(player, false, dt);
		}
		before = view.get(player) - player.y;
		player.y -= 650.f * dt;
		view.update(player, true, dt);
		after = view.get(player) - player.y;
		check(after <= before && before - after < 1.f, "the speed of the view is not added to a jump");
		
		view.reset();
		check(view.get(player) == player.y, "at the height of the player after a reset");
		
		// Zero or negative dt leaves the smoothed height unchanged
		view.update(player, false, dt);
		player.y -= 25.f;
		view.update(player, false, dt);
		float height = view.get(player);
		view.update(player, false, 0.f);
		check(view.get(player) == height, "zero dt does not change height");
		view.update(player, false, -dt);
		check(view.get(player) == height, "negative dt does not change height");
		
	}
	
	check(std::abs(stairsBehind[0] - stairsBehind[2]) < 2.f, "the same at 72 and 120 Hz");
	
	std::cout << "VR view height tests passed at 72, 90 and 120 Hz\n";
}
