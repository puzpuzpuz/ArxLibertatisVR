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
#ifndef ARX_VR_VRVIEWHEIGHT_H
#define ARX_VR_VRVIEWHEIGHT_H

#include <cmath>

#include <glm/glm.hpp>

namespace vr {

/*!
 * The height of the view while the player walks over uneven ground
 *
 * The collision lifts the player by a whole step in one frame: about 25 cm on stairs, up to 55 cm at the top of a ladder.
 * The view follows like on a critically damped spring instead: it moves evenly on stairs, starts and stops softly, and
 * never goes further than the player. On stairs it is about 30 cm behind.
 */
class ViewHeight {
	
public:
	
	static constexpr float SmoothTime = 0.2f; //!< s the view is behind while the height changes evenly
	static constexpr float TeleportDistance = 100.f; //!< cm in one frame, no movement is that fast
	
	//! Start at the height of the player in the next update
	void reset() { m_valid = false; }
	
	/*!
	 * Follow the player, once per frame after all movement
	 *
	 * \param player   The position of the player
	 * \param airborne Jumping or falling: the view moves with the player at once, this is no step
	 * \param dt       s since the last update
	 */
	void update(const glm::vec3 & player, bool airborne, float dt) {
		
		if(!m_valid || glm::distance(player, m_player) > TeleportDistance) {
			m_height = player.y;
			m_speed = 0.f;
			m_valid = true;
		} else if(airborne) {
			m_height += player.y - m_player.y;
			if(!m_airborne) {
				// The view moves with the player from now on: its own speed until now would be added to that
				m_speed = 0.f;
			}
		}
		m_airborne = airborne;
		m_player = player;
		if(dt <= 0.f) {
			return;
		}
		
		// The exact solution for a frame, so that it looks the same at any frame rate
		const float rate = 2.f / SmoothTime;
		const float decay = std::exp(-rate * dt);
		const float offset = m_height - player.y;
		const float change = (m_speed + rate * offset) * dt;
		m_height = player.y + (offset + change) * decay;
		m_speed = (m_speed - rate * change) * decay;
		
	}
	
	//! \return the height of the view for the player, who may have been teleported since the last update
	[[nodiscard]] float get(const glm::vec3 & player) const {
		return (m_valid && glm::distance(player, m_player) <= TeleportDistance) ? m_height : player.y;
	}
	
private:
	
	bool m_valid = false;
	bool m_airborne = false; //!< In the last update
	glm::vec3 m_player = glm::vec3(0.f); //!< In the last update
	float m_height = 0.f;
	float m_speed = 0.f; //!< cm/s, without the movement in the air
	
};

} // namespace vr

#endif // ARX_VR_VRVIEWHEIGHT_H
