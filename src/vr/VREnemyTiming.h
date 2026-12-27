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
#ifndef ARX_VR_VRENEMYTIMING_H
#define ARX_VR_VRENEMYTIMING_H

#include <algorithm>
#include <cmath>

#include <glm/vec3.hpp>

namespace vr {

/*!
 * The chance that something happens in one frame, which the game decides anew in every frame with a fixed chance
 *
 * Enemies strike after winding up and sidestep like this. At the frame rate of a headset they did so several times as
 * often as at the 30 frames per second taken here for the game, so there was less time to see a strike coming.
 *
 * \param chance In a frame of the game
 * \param dt     How long this frame takes (s)
 */
inline float getFrameChance(float chance, float dt) {
	const float GameFrameRate = 30.f;
	return 1.f - std::pow(1.f - chance, std::max(dt, 0.f) * GameFrameRate);
}

/*!
 * The strikes of the player that enemies try to dodge
 *
 * In the game the next strike comes after the animations of the last one. Swings can follow each other several times as
 * fast, enemies would do nothing but dodge: they notice a strike as often as in the game, and not the ones in between.
 *
 * Swings can also go on without an end: waving the weapon around without hitting anything is a single one, and so are
 * punches with both hands in turn. Enemies dodge the start of it, and again each time a strike of the game would be over.
 */
class NoticedStrike {
	
public:
	
	static constexpr float MaxTime = 0.5f; //!< s a strike is noticed at most, normal swings are shorter
	
	/*!
	 * Call it once per frame
	 *
	 * \param striking The player strikes in this frame
	 * \param interval How long a strike takes in the game (s)
	 */
	void update(float dt, bool striking, float interval) {
		dt = std::max(dt, 0.f);
		m_time += dt;
		m_strikeTime = (striking && m_striking) ? m_strikeTime + dt : 0.f;
		const bool next = !m_striking || m_strikeTime >= interval;
		if(striking && next && m_time >= interval) {
			m_noticed = true;
			m_time = 0.f;
		}
		m_striking = striking;
		m_noticed = m_noticed && striking && m_time < MaxTime;
	}
	
	//! \return true during a strike that enemies notice
	[[nodiscard]] bool isNoticed() const { return m_noticed; }
	
private:
	
	bool m_striking = false;
	bool m_noticed = false;
	float m_strikeTime = 0.f; // s the player strikes without a break
	float m_time = 1000.f; // s since the last noticed strike started, the first one is always noticed
	
};

/*!
 * How far enemies turn towards the player during a blow (degrees)
 *
 * In the game they turn at 330°/s, also in the middle of a blow: it always follows the player, there is no way to step
 * out of it. At half or a third of that it still follows most of a sidestep.
 *
 * \param dt How long this frame takes (s)
 */
inline float getStrikeTurn(float dt) {
	const float TurnSpeed = 30.f; // degrees per second
	return TurnSpeed * std::max(dt, 0.f);
}

/*!
 * The blade of an enemy during a blow: where it was in the last frame and where it is now
 *
 * The tip of a sword moves up to 20 m/s, 28 cm in a frame at 72 Hz: checked only where it is in each frame, it could
 * pass through an arm or the head in between.
 */
class EnemyBlade {
	
public:
	
	static constexpr float Radius = 12.f;     //!< cm from the middle of the blade that still hit
	static constexpr float HeadRadius = 10.f; //!< cm, of the player's head around the line from the eyes to the neck
	static constexpr double MaxGap = 0.1;     //!< s, after a longer time it is another blow, not the same movement
	
	//! Call it once per frame of the blow, with the time of the game (s)
	void update(double time, const glm::vec3 & base, const glm::vec3 & tip) {
		const double gap = time - m_time;
		if(m_tracked && gap == 0.0) {
			return; // Again in the same frame
		}
		const bool moved = m_tracked && gap > 0.0 && gap <= MaxGap; // Loading a save turns the time back
		m_base[0] = moved ? m_base[1] : base;
		m_tip[0] = moved ? m_tip[1] : tip;
		m_base[1] = base;
		m_tip[1] = tip;
		m_time = time;
		m_tracked = true;
	}
	
	//! The hand holding it, in the last frame (0) and in this one (1)
	[[nodiscard]] const glm::vec3 & base(size_t frame) const { return m_base[frame]; }
	//! Its farthest point from the hand
	[[nodiscard]] const glm::vec3 & tip(size_t frame) const { return m_tip[frame]; }
	
private:
	
	bool m_tracked = false;
	double m_time = 0.0;
	glm::vec3 m_base[2] = { glm::vec3(0.f), glm::vec3(0.f) };
	glm::vec3 m_tip[2] = { glm::vec3(0.f), glm::vec3(0.f) };
	
};

} // namespace vr

#endif // ARX_VR_VRENEMYTIMING_H
