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
#include <deque>

#include <glm/glm.hpp>

#include "math/Segment.h"
#include "vr/VRSwing.h"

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
	static constexpr float EndSpeed = MovementEndSpeed; //!< m/s of the tip below which the movement is over
	
	/*!
	 * Call it once per frame
	 *
	 * \param speed Of the tip of the weapon, moved by the arm alone (m/s), see ArmSpeed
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
	
	//! \return true while the arm is still moving the weapon
	[[nodiscard]] bool isMoving() const { return m_moving; }
	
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

//! Where the shield of the player is, from the eyes (cm, y points down)
struct ShieldPose {
	glm::vec3 center = glm::vec3(0.f);
	glm::vec3 face = glm::vec3(0.f); //!< The direction it faces, away from the forearm it is strapped to
};

/*!
 * Is the shield held up towards an enemy: in front of the player in its direction, raised, and facing it?
 *
 * \param target The chest of the enemy, from the eyes like the shield
 */
inline bool isShieldTowards(const ShieldPose & shield, const glm::vec3 & target) {
	
	const float MaxAngle = glm::radians(60.f); // Between the shield and the enemy, seen from the eyes
	const float AboveEyes = 25.f; // cm: the top of the head
	const float BelowEyes = 70.f; // cm: the stomach
	const float MinFacing = 0.5f; // Cosine between the face of the shield and the direction to the enemy
	
	const glm::vec2 toTarget(target.x, target.z);
	const glm::vec2 toShield(shield.center.x, shield.center.z);
	if(glm::length(toTarget) < 1.f || glm::length(toShield) < 10.f
	   || glm::dot(glm::normalize(toShield), glm::normalize(toTarget)) < std::cos(MaxAngle)) {
		return false;
	}
	if(shield.center.y < -AboveEyes || shield.center.y > BelowEyes) {
		return false;
	}
	
	const glm::vec3 direction = target - shield.center;
	return glm::length(direction) >= 1.f && glm::dot(shield.face, glm::normalize(direction)) >= MinFacing;
}

//! Which way the player faces: horizontal directions in the world, of length 1
struct Facing {
	glm::vec3 chest = glm::vec3(0.f, 0.f, 1.f); //!< Estimated from the head and the hands, see BodyTracking
	glm::vec3 head = glm::vec3(0.f, 0.f, 1.f);
};

//! From the world to a player who faces this way: x to the side, z forward
inline glm::vec3 turnToFacing(const glm::vec3 & direction, const glm::vec3 & forward) {
	return glm::vec3(direction.x * forward.z - direction.z * forward.x, direction.y,
	                 direction.x * forward.x + direction.z * forward.z);
}

//! How far the head is turned to the left from the chest (degrees)
inline float getHeadTurn(const Facing & facing) {
	const glm::vec3 head = turnToFacing(facing.head, facing.chest);
	return glm::degrees(std::atan2(-head.x, head.z));
}

/*!
 * How fast the arm moves the weapon, without the movement of the whole body
 *
 * Turning or stepping with a weapon that is only held moves its tip faster than ParryTiming::StartSpeed: any blow that
 * met it just after that was parried completely. So the speed of the tip is measured as if the body made as much of the
 * movement as it can have made, and only the rest counts:
 *
 * - The neck tells how the body moves from one place to another.
 * - The other hand tells how it turns: in a turn it goes around the neck as fast as the weapon.
 * - With both hands on the handle, or if the other one is not tracked, nothing tells a turn from moving the weapon to
 *   the side. Then the body can have turned as fast as the head, or as fast as the weapon while the head already faces
 *   further to that side than the chest: the head turns first, and the estimated chest (see BodyTracking) follows late.
 */
class ArmSpeed {
	
public:
	
	static constexpr float HeadAhead = 15.f; //!< Degrees from the chest from which the body can still follow the head
	static constexpr float MinReach = 0.1f;  //!< m from the neck to the side: a hand nearer than that tells no turn
	
	//! Everything in the tracking space (m, y points up)
	struct Pose {
		glm::vec3 tip = glm::vec3(0.f);  //!< Of the weapon
		glm::vec3 neck = glm::vec3(0.f); //!< See BodyTracking::neck
		float heading = 0.f;             //!< Of the head (degrees), see BodyTracking::headHeading
		float headTurn = 0.f;            //!< From the chest, see getHeadTurn
		glm::vec3 otherHand = glm::vec3(0.f);
		bool otherHandFree = false;      //!< It is tracked, and not on the handle of the weapon
	};
	
	/*!
	 * Call it once per frame
	 *
	 * \return the speed (m/s), smoothed like Swing::speed: the same if the body does not move
	 */
	float update(float dt, const Pose & pose) {
		if(!m_known || dt <= 0.f) {
			m_speed = 0.f;
		} else {
			m_speed += (getSpeed(dt, m_previous, pose) - m_speed) * (1.f - std::exp(-dt / SwingSmoothTime));
		}
		m_previous = pose;
		m_known = true;
		return m_speed;
	}
	
private:
	
	//! How fast something here (from the neck) turns around the neck (radians per second to the left)
	static float getTurn(const glm::vec3 & at, const glm::vec3 & velocity) {
		const float distance2 = at.x * at.x + at.z * at.z;
		return (distance2 > MinReach * MinReach) ? (at.z * velocity.x - at.x * velocity.z) / distance2 : 0.f;
	}
	
	static float getSpeed(float dt, const Pose & from, const Pose & to) {
		
		const glm::vec3 neck = (to.neck - from.neck) / dt;
		const glm::vec3 inRoom = (to.tip - from.tip) / dt;
		const glm::vec3 velocity = inRoom - neck;
		const glm::vec3 at = (from.tip + to.tip - from.neck - to.neck) * 0.5f;
		
		// Also without the neck: the head alone can move too
		float speed = std::min(glm::length(inRoom), glm::length(velocity));
		const auto turn = [&](float rate) {
			speed = std::min(speed, glm::length(velocity - rate * glm::vec3(at.z, 0.f, -at.x)));
		};
		
		const glm::vec3 hand = (from.otherHand + to.otherHand - from.neck - to.neck) * 0.5f;
		if(from.otherHandFree && to.otherHandFree && glm::length(glm::vec2(hand.x, hand.z)) > MinReach) {
			turn(getTurn(hand, (to.otherHand - from.otherHand) / dt - neck));
			return speed;
		}
		
		turn(glm::radians(std::remainder(to.heading - from.heading, 360.f)) / dt);
		const float rate = getTurn(at, velocity);
		if(std::abs(to.headTurn) > HeadAhead && rate * to.headTurn > 0.f) {
			turn(rate);
		}
		
		return speed;
	}
	
	bool m_known = false;
	Pose m_previous;
	float m_speed = 0.f;
	
};

/*!
 * How the arm moved the shield in the last moments
 *
 * A shield that is held up all the time also comes between the player and an enemy when the player turns, or when the
 * enemy walks around the player. That is no raised shield, it would stop all of a blow without any timing. So the poses
 * are relative to the body of the player, and all of them are compared with where the enemy is when its blow lands.
 *
 * Nothing measures how far the body turned since then: the estimated chest comes up to half a second after a real turn,
 * and the head turns before it, or only looks around. Compared with the chest alone, most turns with the shield up
 * looked like raising it. So the shield was only down if it was down in all of these cases: the body turned as much as
 * the chest, as much as the head, or from where the chest was to where the head is now, which has already arrived.
 */
class ShieldMotion {
	
public:
	
	static constexpr float Duration = 2.f; //!< s that are remembered, more than enough for ShieldTiming
	
	//! Call it once per frame with the pose in the world
	void add(float dt, const ShieldPose & pose, const Facing & facing) {
		add({ dt, turn(pose, facing.chest), turn(pose, facing.head) });
	}
	
	//! Instead of \ref add if the pose is not known in this frame: it stays where it was
	void hold(float dt) {
		if(!m_samples.empty()) {
			add({ dt, m_samples.back().fromChest, m_samples.back().fromHead });
		}
	}
	
	void clear() { m_samples.clear(); }
	
	/*!
	 * \param target The enemy, see isShieldTowards
	 * \param facing Which way the player faces now
	 * \return when the shield was raised towards an enemy that is there now
	 */
	[[nodiscard]] ShieldTiming getTiming(const glm::vec3 & target, const Facing & facing) const {
		const glm::vec3 fromChest = turnToFacing(target, facing.chest);
		const glm::vec3 fromHead = turnToFacing(target, facing.head);
		ShieldTiming timing;
		for(const Sample & sample : m_samples) {
			timing.update(sample.duration, isShieldTowards(sample.fromChest, fromChest)
			                               || isShieldTowards(sample.fromHead, fromHead)
			                               || isShieldTowards(sample.fromChest, fromHead));
		}
		return timing;
	}
	
private:
	
	struct Sample {
		float duration;
		ShieldPose fromChest;
		ShieldPose fromHead;
	};
	
	static ShieldPose turn(const ShieldPose & pose, const glm::vec3 & forward) {
		return { turnToFacing(pose.center, forward), turnToFacing(pose.face, forward) };
	}
	
	void add(const Sample & added) {
		if(added.duration <= 0.f) {
			return;
		}
		m_samples.push_back(added);
		float total = 0.f;
		for(const Sample & sample : m_samples) {
			total += sample.duration;
		}
		while(m_samples.size() > 1 && total - m_samples.front().duration >= Duration) {
			total -= m_samples.front().duration;
			m_samples.pop_front();
		}
	}
	
	std::deque<Sample> m_samples;
	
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
 * Could the blade of an enemy still hit the player if it goes on as it moved from the last frame (index 0) to this one
 * (index 1)?
 *
 * A blow lasts for about half a second after its blade went past the player. A strike back at the enemy in this time
 * often comes near that blade, and was taken as a parry: it did nothing to an enemy whose blow was avoided. Simulated
 * with the strikes of the game, that was a quarter of the strikes back, with this rule it is about 2%, and as many blows
 * that land can be parried as before.
 *
 * \param duration s from the last frame to this one, 0 if the blade is only known now
 * \param head     Of the player
 * \param feet     Below the player
 */
inline bool isBladeComing(const glm::vec3 (&base)[2], const glm::vec3 (&tip)[2], float duration, const glm::vec3 & head,
                          const glm::vec3 & feet) {
	
	const float Ahead = 0.2f; // s
	const float Reach = 50.f; // cm from the line between head and feet: nearly all blows land up to there
	
	float along = 0.f;
	glm::vec3 closest;
	const float before = std::sqrt(closestSegmentSegment(base[0], tip[0], head, feet, along, closest));
	const float now = std::sqrt(closestSegmentSegment(base[1], tip[1], head, feet, along, closest));
	const float speed = (duration > 0.f) ? (before - now) / duration : 0.f; // cm/s towards the player
	
	return now - speed * Ahead <= Reach;
}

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
