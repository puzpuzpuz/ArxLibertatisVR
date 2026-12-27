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

#ifndef ARX_VR_VRPARRY_H
#define ARX_VR_VRPARRY_H

#include <algorithm>
#include <cmath>

#include <glm/glm.hpp>

#include "math/Segment.h"

namespace vr {

/*!
 * How near the blade of an enemy comes to the weapon of the player to meet it (cm)
 *
 * More than the distance at which it hits the body (EnemyBlade::Radius), or the blow lands before the blades meet.
 */
const float ParryDistance = 20.f;

//! The part of the damage that the weapon takes when it is only held in the way: less than any shield does
const float WeaponGuardShare = 0.3f;

/*!
 * When the player started to move the weapon: only a weapon that was just moved into the way of a blow parries it, one
 * that is held there softens it
 *
 * Every start of a movement counts, also one that comes too soon after the last one to parry. Otherwise striking
 * without a break, or waving the weapon, would parry a good part of the blows without looking at them.
 */
class ParryTiming {
	
public:
	
	static constexpr float Window = 0.3f; //!< s from the start of a movement in which it parries
	static constexpr float Pause = 0.6f;  //!< s from the start of a movement until the next one can parry
	/*!
	 * m/s of the tip from which it moves: less than a swing (SwingStartSpeed), as a dagger moved into the way with the
	 * hand is not faster than that
	 */
	static constexpr float StartSpeed = 1.f;
	static constexpr float EndSpeed = 0.5f; //!< m/s of the tip below which the movement is over
	
	/*!
	 * Call it once per frame
	 *
	 * \param speed Of the tip of the weapon (m/s), see Swing::speed
	 */
	void update(float dt, float speed) {
		m_time += std::max(dt, 0.f);
		const bool moving = speed > (m_moving ? EndSpeed : StartSpeed);
		if(moving && !m_moving) {
			m_ready = m_time >= Pause;
			m_time = 0.f;
		}
		m_moving = moving;
	}
	
	//! This movement hit an enemy or parried a blow: it does not parry another one
	void spend() { m_ready = false; }
	
	//! \return true if a blow that the weapon meets now is parried
	[[nodiscard]] bool isTimed() const { return m_ready && m_time <= Window; }
	
	//! \return how long ago the last movement started (s)
	[[nodiscard]] float getTime() const { return m_time; }
	
private:
	
	bool m_moving = false;
	bool m_ready = false;
	float m_time = 1000.f;
	
};

/*!
 * When the player raised the shield towards an enemy: only one that was just raised stops all of a blow, one that is
 * held up takes a part of it
 */
class ShieldTiming {
	
public:
	
	static constexpr float Window = 0.3f; //!< s after raising it in which it stops all of a blow
	static constexpr float Down = 0.5f;   //!< s it has to be down before, so that bobbing it up and down does not help
	
	//! Call it once per frame
	void update(float dt, bool raised) {
		dt = std::max(dt, 0.f);
		m_time += dt;
		if(raised) {
			if(m_down >= Down) {
				m_time = 0.f;
			}
			m_down = 0.f;
		} else {
			m_down += dt;
		}
		m_raised = raised;
	}
	
	//! \return true if a blow that lands now is stopped
	[[nodiscard]] bool isTimed() const { return m_raised && m_time <= Window; }
	
	//! \return how long ago the shield was raised after it was down (s)
	[[nodiscard]] float getTime() const { return m_time; }
	
private:
	
	bool m_raised = false;
	float m_down = 0.f;    // s it is down, at first unknown
	float m_time = 1000.f;
	
};

//! After a parry or a timed shield block: the next hit of the player within a moment is a critical one
class Riposte {
	
public:
	
	static constexpr float Time = 1.f;      //!< s to land the hit
	static constexpr float CueTime = 0.15f; //!< s until the hand feels that it is ready: after the pulse of the parry
	
	void start() { m_time = 0.f; }
	
	//! It landed
	void end() { m_time = Time; }
	
	/*!
	 * Call it once per frame
	 *
	 * \return true once, when the player should feel that the riposte is ready
	 */
	bool update(float dt) {
		const float before = m_time;
		m_time = std::min(m_time + std::max(dt, 0.f), Time);
		return isReady() && before < CueTime && m_time >= CueTime;
	}
	
	[[nodiscard]] bool isReady() const { return m_time < Time; }
	
private:
	
	float m_time = Time; // s since the parry
	
};

/*!
 * Two blades that move from where they were in the last frame (index 0) to where they are now (index 1): do they come
 * this close to each other?
 *
 * \param point Set to the middle between them where they first do
 */
inline bool findBladeMeeting(const glm::vec3 (&base)[2], const glm::vec3 (&tip)[2], const glm::vec3 (&otherBase)[2],
                             const glm::vec3 (&otherTip)[2], float distance, glm::vec3 & point) {
	
	const float StepDistance = 4.f; // cm the blades move at most from one check to the next
	const float movement = std::max(glm::distance(base[0], base[1]), glm::distance(tip[0], tip[1]));
	const float otherMovement = std::max(glm::distance(otherBase[0], otherBase[1]),
	                                     glm::distance(otherTip[0], otherTip[1]));
	const int steps = glm::clamp(int(std::ceil((movement + otherMovement) / StepDistance)), 1, 32);
	for(int step = 0; step <= steps; step++) {
		const float t = float(step) / float(steps);
		const glm::vec3 from = glm::mix(base[0], base[1], t);
		const glm::vec3 to = glm::mix(tip[0], tip[1], t);
		const glm::vec3 otherFrom = glm::mix(otherBase[0], otherBase[1], t);
		const glm::vec3 otherTo = glm::mix(otherTip[0], otherTip[1], t);
		float along = 0.f;
		glm::vec3 closest;
		if(closestSegmentSegment(from, to, otherFrom, otherTo, along, closest) <= distance * distance) {
			point = (glm::mix(from, to, along) + closest) * 0.5f;
			return true;
		}
	}
	
	return false;
}

} // namespace vr

#endif // ARX_VR_VRPARRY_H
