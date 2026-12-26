/*
 * Copyright 2026 Arx Libertatis VR contributors <kazakov.s.fl@gmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef ARX_VR_VRBODYTRACKING_H
#define ARX_VR_VRBODYTRACKING_H

#include <algorithm>
#include <array>
#include <cmath>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace vr {

// All observations stay in OpenXR space (meters, Y up). Game turns and collisions
// must never feed back into the evidence for physical movement.
struct BodyObservation {
	glm::vec3 head = glm::vec3(0.f);
	glm::quat orientation = glm::quat(1.f, 0.f, 0.f, 0.f);
	std::array<glm::vec3, 2> hands = { glm::vec3(0.f), glm::vec3(0.f) };
	std::array<glm::quat, 2> rotations = { glm::quat(1.f, 0.f, 0.f, 0.f), glm::quat(1.f, 0.f, 0.f, 0.f) };
	std::array<bool, 2> tracked = {};
	//! The body turns with the user. Not with the keyboard and the mouse: they turn the player, the head only looks around
	bool turnsBody = true;
};

class BodyTracking {
public:
	// Rebase after recenter, a tracking discontinuity, or resuming gameplay.
	void reset(const BodyObservation & pose, glm::vec2 root, float bodyYaw = 0.f) {
		*this = BodyTracking();
		m_previous = pose;
		m_root = root;
		// Keep the avatar's heading in tracking space, including across pauses.
		// A reset must not calibrate a missed physical turn as the new neutral.
		m_yaw = bodyYaw;
		m_uprightNeckHeight = neck(pose).y;
		m_uprightValid = isLevel(pose); // Looking down puts the neck estimate up to 7 cm too high (log)
		m_valid = true;
	}

	// False means the new root is a rebase, not displacement to apply to physics.
	bool update(const BodyObservation & pose, float dt) {
		if(!m_valid) {
			reset(pose, horizontal(pose.head));
			return false;
		}
		glm::vec2 delta = horizontal(neck(pose) - neck(m_previous));
		// Never interpret a runtime relocation or a long absence as walking.
		if(dt <= 0.f || dt > 0.25f || glm::length(delta) > 0.25f
		   || std::abs(yawChange(m_previous.orientation, pose.orientation)) > 45.f) {
			reset(pose, m_root + horizontal(pose.head - m_previous.head), m_yaw);
			return false;
		}
		const float filter = 1.f - std::exp(-dt / 0.08f);
		float headTurn = yawChange(m_previous.orientation, pose.orientation);
		float turnFilter = headTurn * m_headSpeed < 0.f ? 1.f : filter;
		m_headSpeed += (headTurn / dt - m_headSpeed) * turnFilter;
		bool both = true;
		bool turning = std::abs(headTurn / dt) > 0.5f && headTurn * m_headSpeed > 0.f;
		for(size_t hand = 0; hand < 2; hand++) {
			bool continuous = pose.tracked[hand] && m_previous.tracked[hand]
			                  && glm::distance(pose.hands[hand], m_previous.hands[hand]) < 0.35f;
			both = both && continuous;
			float speed = continuous ? yawChange(m_previous.rotations[hand], pose.rotations[hand]) / dt : 0.f;
			m_handSpeed[hand] += (speed - m_handSpeed[hand]) * turnFilter;
			float share = std::abs(m_headSpeed) > 0.5f ? m_handSpeed[hand] / m_headSpeed : 0.f;
			turning = turning && continuous && speed * headTurn > 0.f && share > 0.45f && share < 2.2f;
		}

		// Accumulate displacement, not speed: slow deliberate turns count too.
		// Shared angular motion gives immediate response during coordinated turns.
		if(pose.turnsBody && turning) {
			m_turnIdle = 0.f;
			m_pendingYaw += headTurn;
			if(m_turning || std::abs(m_pendingYaw) >= 5.f) {
				m_yaw += m_pendingYaw;
				m_pendingYaw = 0.f;
				m_turning = true;
			}
		} else if(!pose.turnsBody || (m_turnIdle += dt) > 0.12f || !both) {
			m_pendingYaw = 0.f;
			m_turning = false;
		}
		followHeading(pose, both, headTurn, dt);

		// A stance is an absolute position, not an integral of whichever head
		// deltas happened to agree with the hands. In an upright posture the
		// user is the center even after short steps, pauses or hand gestures.
		glm::quat facing = glm::angleAxis(glm::radians(m_yaw), glm::vec3(0.f, 1.f, 0.f));
		glm::vec3 offset = facing * glm::vec3(0.f, 0.f, 0.08f);
		glm::vec2 center = horizontal(neck(pose) - offset);
		float distance = glm::length(center - m_root);
		float neckHeight = neck(pose).y;
		glm::vec3 right = pose.orientation * glm::vec3(1.f, 0.f, 0.f);
		/*
		 * Learn the relaxed height over the stance, never while a lean is held away from it, and only while looking
		 * about level: the neck estimate rises when looking down (60°: above the eyes), and a height learned so stayed
		 * 5 cm too high, every upright step was a bend and the feet stayed up to the maximum lean behind (log).
		 * Standing still and upright away from the feet for a while also counts as the stance, so that a height learned
		 * too high cannot keep them there.
		 */
		bool level = isLevel(pose);
		bool still = glm::length(delta) / dt < 0.03f && std::abs(right.y) < std::sin(glm::radians(8.f));
		m_stillTime = (level && still) ? m_stillTime + dt : 0.f;
		if(level && !m_uprightValid) {
			m_uprightNeckHeight = neckHeight;
			m_uprightValid = true;
		} else if(level && (distance < 0.02f || m_stillTime > 2.f)) {
			m_uprightNeckHeight += (neckHeight - m_uprightNeckHeight) * (1.f - std::exp(-dt * 2.f));
		}
		// While the head moves independently, start with a torso lean. Once the
		// motion stops, an upright posture must still recover the actual center.
		bool independentHeadMotion = both && glm::length(delta) / dt > 0.006f;
		for(size_t hand = 0; hand < 2; hand++) {
			glm::vec2 handDelta = horizontal(pose.hands[hand] - m_previous.hands[hand]);
			independentHeadMotion = independentHeadMotion
			                        && glm::dot(handDelta, delta) <= 0.25f * glm::dot(delta, delta);
		}
		/*
		 * The hands decide (user): when they came along with the head, relative to the neck where they were while the
		 * feet were under it, this is a step, not a bend - the neck being lower than the learned upright height
		 * alone kept the feet planted up to the maximum lean while the user stood 5 cm lower than at the rebase (log).
		 * The horizontal distance of each hand from the neck: it does not change when turning. Relative to the body
		 * heading, a heading lagging 20° behind the user moved the hands by 14 cm and every step was a bend (log).
		 */
		bool handsAlong = false;
		if(both) {
			glm::vec2 handDistance(glm::length(horizontal(pose.hands[0] - neck(pose))),
			                       glm::length(horizontal(pose.hands[1] - neck(pose))));
			if(m_handsFromNeckValid) {
				glm::vec2 change = glm::abs(handDistance - m_handsFromNeck);
				handsAlong = std::max(change.x, change.y) < 0.08f + 0.25f * distance;
			}
			// The arms move freely while the feet are under the neck
			if(distance < 0.02f || !m_handsFromNeckValid) {
				float rate = m_handsFromNeckValid ? 1.f - std::exp(-dt * 4.f) : 1.f;
				m_handsFromNeck += (handDistance - m_handsFromNeck) * rate;
				m_handsFromNeckValid = true;
			}
		} else {
			m_handsFromNeckValid = false;
		}
		/*
		 * Looking down says nothing about the height: the last level measurement holds. The hands always decide: with
		 * the measurement held, the user looking down most of the time stayed bent with the hands along (log).
		 */
		if(level && m_uprightValid) {
			m_lowered = m_uprightNeckHeight - neckHeight > 0.035f;
		}
		bool bent = m_lowered && !handsAlong;
		bool leaning = bent || std::abs(right.y) > std::sin(glm::radians(12.f)) || independentHeadMotion;
		if(leaning) {
			m_following = false;
		} else {
			// Two centimeters of sway do not shuffle the feet. Once a step is
			// apparent, settle all the way to the current center, not its old value.
			m_following = m_following || distance > 0.02f;
			if(m_following) {
				m_root += (center - m_root) * (1.f - std::exp(-dt * 20.f));
				if(glm::length(center - m_root) < 0.002f && glm::length(delta) / dt < 0.02f) {
					m_following = false;
				}
			}
		}

		// A reset must never absorb an old head/body gap into the neutral pose.
		// Keep a hard anatomical bound even during a bend or tracking recovery.
		glm::vec2 lean = center - m_root;
		const float maxLean = 0.35f;
		if(glm::length(lean) > maxLean) {
			m_root = center - lean * (maxLean / glm::length(lean));
		}
		m_previous = pose;
		return true;
	}

	[[nodiscard]] glm::vec2 root() const { return m_root; }
	[[nodiscard]] float yaw() const { return m_yaw; }

	//! How far the chest is turned from the head towards the hands, with the hands in front of the head
	static constexpr float HandsShare = 0.35f;

	//! Where the head faces (degrees, like yaw()), also looking down at the belt or straight up
	[[nodiscard]] static float headHeading(const BodyObservation & pose) {
		glm::vec3 forward = pose.orientation * glm::vec3(0.f, 0.f, -1.f);
		glm::vec3 up = pose.orientation * glm::vec3(0.f, 1.f, 0.f);
		return headingOf(horizontal(forward - up * forward.y));
	}

	/*!
	 * Where the chest faces according to the hands (degrees, like yaw()): so that each hand is about 20 cm to its side of
	 * it, whether it is far ahead or hangs down. The line between the hands and the middle between them are not enough:
	 * with the sword hand ahead of the other one they are up to 50° and 20° off.
	 *
	 * \return false if the hands do not tell: not tracked, one of them over the shoulder or at the neck, or crossed close
	 *         to the chest
	 */
	[[nodiscard]] static bool handsHeading(const BodyObservation & pose, float & heading) {
		const float ToSide = 0.2f;
		glm::vec2 facing(0.f);
		for(size_t hand = 0; hand < 2; hand++) {
			glm::vec3 fromNeck = pose.hands[hand] - neck(pose);
			glm::vec2 offset = horizontal(fromNeck);
			float distance = glm::length(offset);
			if(!pose.tracked[hand] || (fromNeck.y > -0.1f && distance < 0.25f)) {
				return false;
			}
			// Turn the direction to the hand back by the angle at which it is seen from the chest
			float side = std::min(ToSide / std::max(distance, 0.001f), 1.f);
			float ahead = std::sqrt(1.f - side * side);
			facing += offset * ahead + glm::vec2(offset.y, -offset.x) * (hand == 0 ? -side : side);
		}
		if(glm::length(facing) < 0.15f) {
			return false;
		}
		heading = headingOf(facing);
		return true;
	}

	/*!
	 * Where the user faces now (degrees, like yaw()): the head, turned a little to the hands when they are held in front
	 * of it. For a rebase after the body was not followed (cutscenes, pauses).
	 */
	[[nodiscard]] static float heading(const BodyObservation & pose) {
		float head = headHeading(pose);
		float hands;
		if(handsHeading(pose, hands)) {
			float handsFromHead = std::remainder(hands - head, 360.f);
			if(std::abs(handsFromHead) < 25.f) {
				return head + handsFromHead * HandsShare;
			}
		}
		return head;
	}

	// A rotating head moves the eyes around the neck even with planted feet.
	[[nodiscard]] static glm::vec3 neck(const BodyObservation & pose) {
		return pose.head + pose.orientation * glm::vec3(0.f, -0.10f, 0.08f);
	}

private:
	/*!
	 * Keep the chest between where the head and where the hands point.
	 *
	 * The shared turns in update() miss a part of most turns made while fighting: the wrists turn on their own, a hand
	 * lags behind or is not tracked. What was missed added up, and it was only corrected with both hands held level in
	 * front of the head: a shoulder stayed in front of the user, and after half a turn the body faced backwards, with
	 * each arm on the shoulder of the other side, until the menu was opened (user).
	 */
	void followHeading(const BodyObservation & pose, bool both, float headTurn, float dt) {

		const float DeadZone = 8.f;        // Degrees the chest may be off from the head...
		const float HandsDeadZone = 15.f;  // ...and to the same side from the hands, which tell less exactly
		const float HeadDeadZone = 30.f;   // The same from the head alone, while a hand is not tracked
		const float HandsTime = 0.4f;      // s until a correction starts...
		const float HeadTime = 1.f;        // ...and with the head alone, which also just looks around
		const float NeckLimit = 80.f;      // Degrees the head can turn from the chest...
		const float LooseNeckLimit = 50.f; // ...and once a hand was not tracked for HeadTime
		const float PastHead = 10.f;       // Degrees the chest turns past the head to reach the hands
		const float MaxSpeed = 180.f;      // Degrees per second, faster only to stay with the head

		if(!pose.turnsBody) {
			return;
		}

		float headError = std::remainder(headHeading(pose) - m_yaw, 360.f);
		float hands = 0.f;
		bool handsTell = both && handsHeading(pose, hands);
		float handsFromHead = handsTell ? std::remainder(hands - headHeading(pose), 360.f) : 0.f;
		if(std::abs(handsFromHead) > 100.f) {
			handsTell = false; // Reaching behind the back
			handsFromHead = 0.f;
		}
		// A hand is often lost for a moment, also while looking over the shoulder: that alone does not turn the chest
		m_handsLost = both ? 0.f : m_handsLost + dt;
		// Along the same arc as the head, also at the ±180° boundary
		float handError = headError + handsFromHead;

		/*
		 * Only looking around or only moving the hands does not turn the chest: it is wrong if it is off from both, to
		 * the same side.
		 */
		bool off = handsTell ? (headError * handError > 0.f && std::abs(headError) > DeadZone
		                        && std::abs(handError) > HandsDeadZone)
		                     : !both && std::abs(headError) > HeadDeadZone;
		// Signed and fading instead of starting again: opposite swings cancel, a brief swing does not reset a real turn
		const float rate = handsTell ? 1.f / HandsTime : 1.f / HeadTime;
		if(off) {
			m_headingEvidence = glm::clamp(m_headingEvidence + std::copysign(rate * dt, headError), -1.f, 1.f);
		} else {
			float decay = dt / HandsTime;
			m_headingEvidence = std::abs(m_headingEvidence) > decay
			                    ? m_headingEvidence - std::copysign(decay, m_headingEvidence)
			                    : 0.f;
		}

		/*
		 * With the hands in front of the head, the shoulders are about parallel to the head, turned a little to the hands
		 * (one of them is mostly ahead, which does not turn the chest as much). With the hands further to the side the
		 * user looks away from them, the chest stays with the hands.
		 * Only if it gets to the hands first: if it gets to the head first, it stops about there. Bending down to an item
		 * with the other hand trailing behind, the hands are 85° off, and looking 10° to that side turned the body to them.
		 */
		float share = glm::mix(HandsShare, 1.f, glm::smoothstep(30.f, 60.f, std::abs(handsFromHead)));
		float toHands = handsFromHead * share;
		float direction = m_recovering ? m_recoveringError : headError;
		if(direction * toHands > 0.f) {
			toHands = glm::clamp(toHands, -PastHead, PastHead);
		}
		float error = headError + toHands;
		bool canRecover = handsTell || m_handsLost >= HeadTime;
		if(!m_recovering && off && canRecover && std::abs(m_headingEvidence) >= 1.f && m_headingEvidence * headError > 0.f) {
			m_recovering = true;
			m_recoveringError = error;
		}
		float turn = 0.f;
		if(m_recovering) {
			// Once started, settle fully instead of leaving the dead zone behind
			if(!canRecover) {
				m_recovering = false;
			} else if(std::abs(error) < 0.1f || error * m_recoveringError < 0.f) {
				m_recovering = false;
				m_headingEvidence = 0.f;
			} else {
				turn = glm::clamp(error * (1.f - std::exp(-dt * 8.f)), -MaxSpeed * dt, MaxSpeed * dt);
				m_recoveringError = error;
			}
		}

		// The neck does not turn further: the chest comes along at once, it can never face backwards
		float twist = std::abs(headError - turn) - (m_handsLost < HeadTime ? NeckLimit : LooseNeckLimit);
		if(twist > 0.f) {
			float limit = MaxSpeed * dt + std::abs(headTurn);
			turn = glm::clamp(turn + std::copysign(twist, headError - turn), -limit, limit);
		}

		if(turn != 0.f) {
			m_yaw += turn;
			m_pendingYaw = 0.f; // The correction already includes any uncommitted shared turn
		}
	}

	//! The yaw of a horizontal direction (x, z)
	[[nodiscard]] static float headingOf(glm::vec2 direction) {
		return glm::degrees(std::atan2(-direction.x, -direction.y));
	}
	[[nodiscard]] static glm::vec2 horizontal(glm::vec3 v) { return glm::vec2(v.x, v.z); }
	//! Looking within 25° of level
	[[nodiscard]] static bool isLevel(const BodyObservation & pose) {
		return std::abs((pose.orientation * glm::vec3(0.f, 0.f, -1.f)).y) < std::sin(glm::radians(25.f));
	}
	[[nodiscard]] static float yawChange(glm::quat from, glm::quat to) {
		// World-space swing/twist: no choice of controller axis, hence no axis
		// switching discontinuity when a controller points down or rolls over.
		glm::quat change = glm::normalize(to * glm::inverse(from));
		if(change.w * change.w + change.y * change.y < 0.00001f) {
			return 0.f;
		}
		return std::remainder(glm::degrees(2.f * std::atan2(change.y, change.w)), 360.f);
	}

	bool m_valid = false;
	BodyObservation m_previous;
	glm::vec2 m_root = glm::vec2(0.f);
	float m_headSpeed = 0.f;
	std::array<float, 2> m_handSpeed = {};
	float m_pendingYaw = 0.f;
	float m_turnIdle = 0.f;
	float m_headingEvidence = 0.f; //!< That the chest faces the wrong way (signed), a correction starts at ±1
	bool m_recovering = false;
	float m_recoveringError = 0.f; //!< Degrees left of the correction in the last frame
	float m_handsLost = 0.f; //!< s since both hands were last tracked
	float m_uprightNeckHeight = 0.f;
	bool m_uprightValid = false;
	bool m_lowered = false; //!< The neck was below the upright height when last looking level
	float m_stillTime = 0.f;
	bool m_following = false;
	glm::vec2 m_handsFromNeck = glm::vec2(0.f); //!< Horizontal distance of each hand from the neck while the feet are under it
	bool m_handsFromNeckValid = false;
	bool m_turning = false;
	float m_yaw = 0.f;
};

} // namespace vr

#endif // ARX_VR_VRBODYTRACKING_H
