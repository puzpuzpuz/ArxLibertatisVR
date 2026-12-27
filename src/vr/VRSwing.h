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
#ifndef ARX_VR_VRSWING_H
#define ARX_VR_VRSWING_H

#include <algorithm>
#include <cmath>
#include <deque>

#include <glm/glm.hpp>

namespace vr {

const float SwingStartSpeed = 1.5f;  // m/s
const float SwingEndSpeed = 0.8f;    // m/s
const float SwingEndTime = 0.15f;    // s below the end speed
const float SwingTurnRatio = 0.3f;   // of the peak speed: the turning point of quick strikes
const float SwingTurnTime = 0.05f;   // s below the turning speed
const float SwingBackCosine = -0.5f; // of the angle to the last hit from which the tip goes back (120 degrees)
const float SwingSmoothTime = 0.016f; // s the measured speed is smoothed over
constexpr float MovementEndSpeed = 0.5f; // m/s below which any movement of a weapon is over, not only a swing
const float NextMovementSlower = 0.8f; // of the peak speed: slower than that after a parry...
const float NextMovementFaster = 1.1f; // ...and then this much faster again, it is the next movement
const float PunchFullSpeed = 3.5f;   // m/s for the full damage of a punch

/*!
 * How hard a swing is: from its peak speed and the distance it travelled so far (a short flick is a light hit,
 * a big fast swing a heavy one), in meters at the tracked point
 */
struct SwingScale {
	float lightSpeed;    // m/s, up to which a swing is a quick strike of the game
	float heavySpeed;    // m/s for a fully charged strike (a heavy hit)
	float lightDistance; // m, up to which a swing is a quick strike
	float heavyDistance; // m for a fully charged strike
};
const SwingScale WeaponSwing = { 9.f, 18.f, 0.8f, 2.f }; // Near the tip of the blade (measured: normal 7-10 m/s, 0.7-1 m)
const SwingScale FistSwing = { 5.f, 11.f, 0.4f, 1.2f };

/*!
 * The scale for a weapon of this length: with the same movement of the arm the tip of a longer weapon is faster and
 * travels further, which is not a harder swing (a long sword hit much harder than a bone just by its length)
 *
 * \param length From the grip to the tracked point near the tip (m)
 */
inline SwingScale getWeaponSwingScale(float length) {
	const float SwingScaleLength = 0.435f; // m, WeaponSwing is for this one: a bone, the first weapon of the game
	const float ArmLength = 0.4f; // m from the grip to the point the weapon turns around, between wrist and shoulder
	const float scale = (ArmLength + std::max(length, 0.f)) / (ArmLength + SwingScaleLength);
	return { WeaponSwing.lightSpeed * scale, WeaponSwing.heavySpeed * scale,
	         WeaponSwing.lightDistance * scale, WeaponSwing.heavyDistance * scale };
}

struct Swing {
	bool tracked = false;
	glm::vec3 previous = glm::vec3(0.f); // Tracking space, meters
	float speed = 0.f;
	bool active = false;
	bool hit = false;
	bool hard = false; // Fast enough for wear and sounds on walls and objects
	bool armed = false; // Weapons: the backswing was big enough to strike (see StrikeWindow)
	bool parried = false; // Weapons: it parried a blow, see parry()
	float lowSpeed = 0.f; // Weapons: the slowest since it parried and since the peak
	float movePeak = 0.f; // Weapons: the fastest of a movement below SwingStartSpeed (before active)
	float slowTime = 0.f;
	float peakSpeed = 0.f; // Of the current swing
	float distance = 0.f;  // Travelled in the current swing
	glm::vec3 hitMotion = glm::vec3(0.f); // Weapons: how the tip moved when it hit, zero before (see touch())
	glm::vec3 hitPosition = glm::vec3(0.f); // Weapons: where the tip was then
	
	//! The current swing hit something while the tip moved like this: when it comes back, it is the next swing
	void touch(const glm::vec3 & motion) {
		hitMotion = motion;
		hitPosition = previous;
	}
	
	//! The same for an enemy, the only one this swing hits
	void strike(const glm::vec3 & motion) {
		hit = true;
		touch(motion);
	}
	
	//! A new swing starts, after the point moved this far in this frame (m)
	void start(float step) {
		active = true;
		hit = false;
		hard = false;
		armed = false;
		parried = false;
		movePeak = 0.f;
		slowTime = 0.f;
		peakSpeed = speed;
		distance = step;
		hitMotion = glm::vec3(0.f);
	}
	
	/*!
	 * The weapon parried a blow while the tip moved like this: this movement hits no enemy anymore
	 *
	 * Also if it is not a swing yet: a slash parries as soon as it starts, and once it got faster it was a new swing that
	 * could still hit. But only until the weapon rests: often it is already held in the way when the blades meet, and the
	 * strike back right after that must hit. The same for a strike back that follows without a rest: in the corner between
	 * the two movements the tip gets slower and then faster again. In one long sweep it does not, that goes on to be spent.
	 *
	 * \return true if a swing starts with it
	 */
	bool parry(const glm::vec3 & motion) {
		const bool starts = !active;
		if(starts) {
			if(speed < MovementEndSpeed) {
				return false; // It is over
			}
			const float peak = std::max(speed, movePeak);
			start(glm::length(motion));
			peakSpeed = peak;
		}
		strike(motion);
		parried = true;
		lowSpeed = speed;
		return starts;
	}
	
};

/*!
 * Update the swing of a tracked point (tracking space, meters)
 *
 * \return true when a swing starts
 */
inline bool updateSwing(Swing & swing, const glm::vec3 & position, float dt) {
	
	if(!swing.tracked || dt <= 0.f) {
		swing = Swing();
		swing.tracked = true;
		swing.previous = position;
		return false;
	}
	
	const glm::vec3 from = swing.previous;
	const glm::vec3 motion = position - from;
	const float step = glm::length(motion);
	swing.previous = position;
	/*
	 * A little smoothing against tracking jitter, over the same time at any frame rate: with the same share of every frame
	 * the same swing was slower, and so weaker, at a lower frame rate
	 */
	swing.speed += (step / dt - swing.speed) * (1.f - std::exp(-dt / SwingSmoothTime));
	
	if(!swing.active) {
		if(swing.speed > SwingStartSpeed) {
			swing.start(step);
			return true;
		}
		swing.movePeak = (swing.speed < MovementEndSpeed) ? 0.f : std::max(swing.movePeak, swing.speed);
		return false;
	}
	
	/*
	 * Slashing back and forth in a curve (a figure eight) the tip never slows down much, so only the first slash hit: the
	 * swing also ends when the tip goes back after a hit. Pulling the weapon out does that too, see PullBack.
	 *
	 * The direction alone is not enough: in a wide sweep around the player it turns as far, but there the tip still moves
	 * away from where it hit, and the sweep hit a second enemy as the next swing.
	 */
	const bool turned = glm::dot(motion, swing.hitMotion) < SwingBackCosine * step * glm::length(swing.hitMotion);
	if(turned && glm::dot(motion, swing.hitPosition - from) >= 0.f) {
		swing.active = false;
		return false;
	}
	
	if(swing.parried) {
		const bool next = swing.lowSpeed < swing.peakSpeed * NextMovementSlower
		                  && swing.speed > swing.lowSpeed * NextMovementFaster;
		if(next || swing.speed < MovementEndSpeed) {
			swing.active = false; // The riposte can follow at once
			return false;
		}
		swing.lowSpeed = (swing.speed >= swing.peakSpeed) ? swing.speed : std::min(swing.lowSpeed, swing.speed);
	}
	
	swing.peakSpeed = std::max(swing.peakSpeed, swing.speed);
	swing.distance += step;
	
	/*
	 * The swing ends when the hand stops, or when it slows down a lot compared to the peak: at the turning point of
	 * quick strikes (jab, pull back, jab), which do not stop long enough, so that each one can hit
	 */
	if(swing.speed < SwingEndSpeed || swing.speed < swing.peakSpeed * SwingTurnRatio) {
		swing.slowTime += dt;
		float endTime = (swing.speed < SwingEndSpeed) ? SwingEndTime : SwingTurnTime;
		if(swing.slowTime > endTime) {
			swing.active = false;
		}
	} else {
		swing.slowTime = 0.f;
	}
	
	return false;
}

/*!
 * Strike ratio (damage multiplier), like the charge of the game's strikes
 *
 * The game has no stamina: a strike is quick (ratio 0.1, about 0.2 for a normal click) or charged up to 1.5 s (ratio 1, a
 * heavy hit). Here normal swings are normal clicks, short taps weaker, only big and fast swings are heavy hits.
 * How soon after the last hit it may be a heavy one: see StrikeRecovery.
 */
inline float getStrikeRatio(const Swing & swing, const SwingScale & scale) {
	float speed = glm::clamp((swing.peakSpeed - scale.lightSpeed) / (scale.heavySpeed - scale.lightSpeed), 0.f, 1.f);
	float distance = glm::clamp((swing.distance - scale.lightDistance) / (scale.heavyDistance - scale.lightDistance),
	                            0.f, 1.f);
	// A normal swing is like a normal click of the game (about 0.2: the strike start animation charges a little),
	// only taps are weaker
	float normal = 0.1f + 0.1f * glm::clamp(swing.peakSpeed / scale.lightSpeed, 0.f, 1.f);
	return normal + (1.f - normal) * speed * speed * distance * distance;
}

/*!
 * Damage of a punch at an NPC, as a part of the full attack
 *
 * The game's punches always do the full damage to NPCs, however short the click, but take about a second each (see
 * StrikeRecovery::PunchTime). So does a normal punch here, only light ones and touches are weaker.
 */
inline float getPunchRatio(const Swing & swing) {
	float speed = glm::clamp((swing.peakSpeed - SwingStartSpeed) / (PunchFullSpeed - SwingStartSpeed), 0.f, 1.f);
	return 0.1f + 0.9f * speed;
}

/*!
 * Update a swing of the fist while it touches something
 *
 * Unlike a weapon the fist needs no backswing and often stays at a close enemy all the time. So only moving it towards
 * the enemy is a punch: drawing it back before or after one landed instead of the punch itself. And a punch that starts
 * at the enemy only lands at its full speed: hard punches were as weak as a touch.
 *
 * \param motion  Of the fist in this frame, any length
 * \param towards The direction from the player to what the fist touches, any length, in the same space
 * \return true if a punch lands now
 */
inline bool updatePunch(Swing & swing, const glm::vec3 & motion, const glm::vec3 & towards) {
	const float BuildUpDistance = 0.3f; // m, after that it lands even if it is still getting faster
	if(glm::dot(motion, towards) < 0.f) {
		swing.speed = 0.f; // Drawing the fist back is no part of the punch
		swing.peakSpeed = 0.f;
		swing.distance = 0.f;
		return false;
	}
	if(swing.peakSpeed <= SwingStartSpeed) {
		return false; // Resting at the enemy
	}
	return swing.speed < swing.peakSpeed || swing.peakSpeed >= PunchFullSpeed || swing.distance >= BuildUpDistance;
}

/*!
 * The recent movement of the weapon tip
 *
 * A weapon swing only strikes after a real backswing, judged from the last moment of the movement of the tip
 * (Duration): either a short one that is very fast (a flick of 10 cm) or a wide one that can be slower, and
 * anything in between. Moving the arm around with the weapon, adjusting the grip, a twitch or the weapon resting on
 * an enemy start swings too but do not strike. The whole swing counted before: slow movements added up, and 3 m/s
 * at the tip were reached by just moving the arm (user).
 */
class StrikeWindow {
	
public:
	
	static constexpr float Duration = 0.25f;     //!< s
	static constexpr float FastSpeed = 6.f;      //!< m/s peak at the tip...
	static constexpr float FastDistance = 0.1f;  //!< ...for a backswing this short (m)
	static constexpr float WideSpeed = 4.f;      //!< m/s peak at the tip...
	static constexpr float WideDistance = 0.6f;  //!< ...for a backswing this wide
	
	/*!
	 * Forget the movement so far
	 *
	 * Also when a new swing starts: the strike before it is no backswing. Pulling the weapon back out of an enemy
	 * was a second strike, with the speed of the first one.
	 */
	void clear() { m_samples.clear(); }
	
	//! Add the movement of a frame: its duration (s), path (m) and speed (m/s)
	void add(float duration, float distance, float speed) {
		m_samples.push_back({ duration, distance, speed });
		float total = 0.f;
		for(const Sample & sample : m_samples) {
			total += sample.duration;
		}
		while(m_samples.size() > 1 && total - m_samples.front().duration >= Duration) {
			total -= m_samples.front().duration;
			m_samples.pop_front();
		}
	}
	
	/*!
	 * Is the recent movement of the weapon tip a backswing that strikes: the faster it was, the shorter it may be (from
	 * FastDistance at FastSpeed to WideDistance at WideSpeed, none slower)
	 */
	[[nodiscard]] bool isBackswing() const {
		float distance = 0.f;
		float peak = 0.f;
		for(const Sample & sample : m_samples) {
			distance += sample.distance;
			peak = std::max(peak, sample.speed);
		}
		if(peak < WideSpeed) {
			return false;
		}
		float fast = glm::clamp((peak - WideSpeed) / (FastSpeed - WideSpeed), 0.f, 1.f);
		return distance >= WideDistance + (FastDistance - WideDistance) * fast;
	}
	
private:
	
	struct Sample {
		float duration;
		float distance;
		float speed;
	};
	std::deque<Sample> m_samples;
	
};

/*!
 * Pulling the weapon back out of the enemy it hit
 *
 * Nothing stops the hand, so the blade is inside of the enemy after a hit. The way back out was a second hit when it was
 * fast enough, also to the side: after a slash the weapon is pulled towards the player. A strike back through the enemy
 * comes from the other side of it, so it still counts, and so does the next strike in the same direction, even if the
 * enemy is too close to get the blade out in between. Once it is well out of the enemy, it can hit another one on the way
 * back.
 */
class PullBack {
	
public:
	
	/*!
	 * m the tip moves without touching an enemy until it is out: it can leave the body and touch an arm of the same enemy
	 * right after, and enemies move when they are hit
	 */
	static constexpr float OutDistance = 0.3f;
	//! Cosine of the angle to the last hit up to which a swing is the next strike (60 degrees)
	static constexpr float SameDirection = 0.5f;
	
	//! An NPC was hit while the tip moved like this
	void strike(const glm::vec3 & motion) {
		m_stuck = true;
		m_out = 0.f;
		m_motion = motion;
	}
	
	/*!
	 * Call it every frame while it \ref isStuck, before the other checks
	 *
	 * \param started  A swing starts: when it does so out of the enemy, it is a new strike from there
	 * \param touching The blade touches an NPC
	 */
	void update(const glm::vec3 & motion, bool started, bool touching) {
		m_out = touching ? 0.f : m_out + glm::length(motion);
		if(!touching && (started || m_out > OutDistance)) {
			release();
		}
	}
	
	void release() { m_stuck = false; }
	
	//! \return true from the hit until the blade is out of the NPC
	[[nodiscard]] bool isStuck() const { return m_stuck; }
	
	//! \return true if the tip moving like this pulls the weapon back
	[[nodiscard]] bool isPullBack(const glm::vec3 & motion) const {
		return m_stuck && glm::dot(m_motion, motion) < SameDirection * glm::length(m_motion) * glm::length(motion);
	}
	
private:
	
	bool m_stuck = false;
	float m_out = 0.f; // m moved without touching an NPC
	glm::vec3 m_motion = glm::vec3(0.f);
	
};

/*!
 * How much strength the player has for the next hit
 *
 * The game's heavy strikes take time: the strike animations, and holding the button to charge. A swing takes none of it,
 * so heavy hits landed several times as often as in the game, and enemies made for much later (the king and his guards)
 * were killed with the first long sword (user). Now a hit is as strong as its swing, but takes that much strength, which
 * comes back in the time the game needs for its strongest strike. So the damage over time of heavy hits is at most that of
 * the game's fully charged strikes, however fast the swings follow each other. Only a very fast series of the weakest
 * hits (MinRatio) can do more. A light hit takes little: it does not spoil the heavy one after it. The first hit of a
 * fight is not limited.
 *
 * It is the player who gets tired, not the hand: hits with either hand count. Putting a weapon away does not speed up
 * recovery from a hit landed with it.
 */
class StrikeRecovery {
	
public:
	
	static constexpr float WeaponStrikeTime = 1.6f; //!< s, the game's strike animations without the charge
	static constexpr float PunchTime = 1.1f;        //!< s, those of a punch, which the game does not charge
	static constexpr float MinRatio = 0.1f;         //!< The game's weakest strike, always possible
	static constexpr float GlanceCost = 0.5f;       //!< Part of the strength taken by a hit that the armor turned aside
	
	/*!
	 * \param dt       s since the last update
	 * \param fullTime How long the game takes for the strongest strike (s)
	 */
	void update(float dt, float fullTime) {
		if(dt > 0.f && fullTime > 0.f) {
			float time = std::max(fullTime, m_recoveryTime);
			m_strength = std::min(m_strength + dt / time, 1.f);
			if(m_strength >= 1.f) {
				m_recoveryTime = 0.f;
			}
		}
	}
	
	//! \return the largest strike ratio now
	[[nodiscard]] float getMaxRatio() const { return std::max(m_strength, MinRatio); }
	
	//! \return how much of the strength is there, from 0 (just after the strongest hit) to 1
	[[nodiscard]] float getStrength() const { return m_strength; }
	
	//! A hit landed with this strike ratio, using a weapon with this full recovery time (s)
	void strike(float ratio, float fullTime = 0.f) {
		m_strength = std::max(m_strength - ratio, 0.f);
		if(ratio > 0.f) {
			m_recoveryTime = std::max(m_recoveryTime, fullTime);
		}
	}
	
	//! The next hit can be a heavy one
	void reset() {
		m_strength = 1.f;
		m_recoveryTime = 0.f;
	}
	
private:
	
	float m_strength = 1.f;
	float m_recoveryTime = 0.f; //!< Recovery time of hits still being recovered from (s)
	
};

} // namespace vr

#endif // ARX_VR_VRSWING_H
