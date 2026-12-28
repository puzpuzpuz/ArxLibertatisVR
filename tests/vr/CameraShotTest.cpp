/*
 * Copyright 2026 Arx Libertatis VR contributors <kazakov.s.fl@gmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <cmath>
#include <cstdlib>
#include <iostream>
#include "vr/VRCameraShot.h"

namespace {

void check(bool condition, const char * name) {
	if(!condition) {
		std::cerr << "FAIL: " << name << '\n';
		std::exit(1);
	}
}

//! The angle between two directions (degrees)
float between(float a, float b) {
	return std::abs(std::remainder(a - b, 360.f));
}

//! Where the user sees the world: the head turned by userYaw in the tracking space
float viewYaw(const vr::CameraShot & shot, float userYaw) {
	return shot.heading() + userYaw;
}

} // namespace

int main() {
	
	const int first = 0;
	const int second = 0;
	const glm::vec3 position(1000.f, -100.f, 2000.f);
	
	for(int hz : { 36, 72, 90, 120 }) {
		
		const float dt = 1.f / float(hz);
		
		for(float turned : { 0.f, 45.f, 90.f, 180.f, -135.f, 350.f }) {
			
			// The user turned and walked before the cutscene
			vr::CameraShot shot;
			glm::vec3 walked(turned * 0.01f, 1.6f, -0.5f);
			shot.update(&first, position, 30.f, turned, walked, dt);
			check(between(viewYaw(shot, turned), 30.f) < 0.01f, "the view looks along the camera");
			check(shot.offset() == walked, "the view is at the camera");
			
			// Looking around and walking during the shot moves the view
			shot.update(&first, position, 30.f, turned + 40.f, walked + glm::vec3(0.2f, -0.1f, 0.f), dt);
			check(between(viewYaw(shot, turned + 40.f), 70.f) < 0.01f, "the head looks around during a shot");
			check(shot.offset() == walked, "the head moves during a shot");
			
			// A camera that flies and pans is followed, without lining up the view again
			glm::vec3 moving = position;
			float yaw = 30.f;
			for(int frame = 0; frame < 2 * hz; frame++) {
				moving.x += 500.f * dt;
				yaw = std::fmod(yaw + 170.f * dt, 360.f); // through 360 degrees
				shot.update(&first, moving, yaw, turned + 40.f, walked, dt);
				check(between(viewYaw(shot, turned + 40.f), yaw + 40.f) < 0.01f, "the view turns with the camera");
			}
			
			// Each kind of cut
			float user = turned + 40.f;
			glm::vec3 there(1.f, 1.15f, 2.f); // sat down since the last one: the height is lined up too
			shot.update(&first, moving + glm::vec3(0.f, 0.f, 300.f), yaw, user, there, dt);
			check(between(viewYaw(shot, user), yaw) < 0.01f && shot.offset() == there, "a camera that jumps is a cut");
			
			user += 40.f;
			moving.z += 300.f;
			shot.update(&first, moving, yaw + 90.f, user, there, dt);
			check(between(viewYaw(shot, user), yaw + 90.f) < 0.01f, "a camera that turns to another target is a cut");
			
			user += 40.f;
			shot.update(&second, moving, yaw + 90.f, user, there, dt);
			check(between(viewYaw(shot, user), yaw + 90.f) < 0.01f, "another camera is a cut");
			
			user += 40.f;
			shot.reset();
			shot.update(&second, moving, yaw + 90.f, user, there, dt);
			check(between(viewYaw(shot, user), yaw + 90.f) < 0.01f, "lined up again after a reset");
			
			// Looking aside during a hitch, then the shot is interrupted (cinematic, menu, headset taken off)
			user += 40.f;
			shot.update(&second, moving, yaw + 90.f, user, there, 0.5f);
			check(between(viewYaw(shot, user), yaw + 130.f) < 0.01f, "a hitch is not a cut");
			
			user += 90.f;
			there.x += 1.f;
			shot.update(&second, moving, yaw + 90.f, user, there, 30.f);
			check(between(viewYaw(shot, user), yaw + 90.f) < 0.01f && shot.offset() == there,
			      "lined up again after an interruption");
			
		}
		
	}
	
	std::cout << "VR camera shot tests passed\n";
	return 0;
}
