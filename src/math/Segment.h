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

#ifndef ARX_MATH_SEGMENT_H
#define ARX_MATH_SEGMENT_H

#include <glm/glm.hpp>

/*!
 * Closest points of the segments p1-q1 and p2-q2 (Ericson, Real-Time Collision Detection 5.1.9)
 *
 * \param s  The fraction of p1-q1 at its closest point
 * \param c2 The closest point of p2-q2
 * \return The squared distance
 */
inline float closestSegmentSegment(const glm::vec3 & p1, const glm::vec3 & q1, const glm::vec3 & p2,
                                   const glm::vec3 & q2, float & s, glm::vec3 & c2) {
	
	const float Epsilon = 1e-6f;
	const glm::vec3 d1 = q1 - p1;
	const glm::vec3 d2 = q2 - p2;
	const glm::vec3 r = p1 - p2;
	const float a = glm::dot(d1, d1);
	const float e = glm::dot(d2, d2);
	const float f = glm::dot(d2, r);
	float t = 0.f;
	s = 0.f;
	if(a <= Epsilon && e <= Epsilon) {
		c2 = p2;
		return glm::dot(r, r);
	}
	if(a <= Epsilon) {
		t = glm::clamp(f / e, 0.f, 1.f);
	} else {
		const float c = glm::dot(d1, r);
		if(e <= Epsilon) {
			s = glm::clamp(-c / a, 0.f, 1.f);
		} else {
			const float b = glm::dot(d1, d2);
			const float denominator = a * e - b * b;
			s = (denominator != 0.f) ? glm::clamp((b * f - c * e) / denominator, 0.f, 1.f) : 0.f;
			t = (b * s + f) / e;
			if(t < 0.f) {
				t = 0.f;
				s = glm::clamp(-c / a, 0.f, 1.f);
			} else if(t > 1.f) {
				t = 1.f;
				s = glm::clamp((b - c) / a, 0.f, 1.f);
			}
		}
	}
	c2 = p2 + d2 * t;
	const glm::vec3 between = p1 + d1 * s - c2;
	return glm::dot(between, between);
}

#endif // ARX_MATH_SEGMENT_H
