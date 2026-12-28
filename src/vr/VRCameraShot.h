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
#ifndef ARX_VR_VRCAMERASHOT_H
#define ARX_VR_VRCAMERASHOT_H

#include <cmath>

#include <glm/glm.hpp>

namespace vr {

/*!
 * Lines up the view with the cameras of cutscenes
 *
 * The user may have turned and walked since the view was recentered. The player's own view accounts for that, but a
 * camera shows its subject straight ahead of itself: without this, a user who had turned around looked at the wall behind
 * the camera, and one who had walked or sat down was that far away from it (#34).
 *
 * The view is lined up when a camera is turned on, at each cut, and after an interruption of the shot. In between the head
 * looks around freely, and the view turns and moves with the camera.
 */
class CameraShot {
	
public:
	
	// More than this in one frame is a cut, no camera moves or turns that fast
	static constexpr float CutDistance = 100.f; //!< cm
	static constexpr float CutAngle = 20.f; //!< degrees
	
	/*!
	 * After more than this without a frame (2D cinematic, menu, headset taken off) the user may have turned or walked
	 * away meanwhile. Short hitches do not end a shot.
	 */
	static constexpr float MaxGap = 1.f; //!< s
	
	//! Line up the view in the next update
	void reset() { m_valid = false; }
	
	/*!
	 * Once per frame that is seen from a camera
	 *
	 * \param camera     Identifies the camera
	 * \param position   The position of the camera
	 * \param cameraYaw  Where the camera looks (degrees)
	 * \param userYaw    Where the user looks now, relative to the tracking space (degrees)
	 * \param userOffset Where the head of the user is now in the tracking space
	 * \param elapsed    The time since the last call (s)
	 */
	void update(const void * camera, const glm::vec3 & position, float cameraYaw,
	            float userYaw, const glm::vec3 & userOffset, float elapsed) {
		
		if(!m_valid || elapsed > MaxGap || camera != m_camera || glm::distance(position, m_position) > CutDistance
		   || std::abs(std::remainder(cameraYaw - m_cameraYaw, 360.f)) > CutAngle) {
			m_userYaw = userYaw;
			m_userOffset = userOffset;
			m_valid = true;
		}
		
		m_camera = camera;
		m_position = position;
		m_cameraYaw = cameraYaw;
		
	}
	
	//! \return the yaw of the tracking space in the world, so that the user looked along the camera at the last cut
	[[nodiscard]] float heading() const { return m_cameraYaw - m_userYaw; }
	
	//! \return the point of the tracking space that is at the position of the camera
	[[nodiscard]] const glm::vec3 & offset() const { return m_userOffset; }
	
private:
	
	bool m_valid = false;
	const void * m_camera = nullptr;
	glm::vec3 m_position = glm::vec3(0.f); //!< In the last update
	float m_cameraYaw = 0.f; //!< In the last update
	float m_userYaw = 0.f; //!< At the last cut
	glm::vec3 m_userOffset = glm::vec3(0.f); //!< At the last cut
	
};

} // namespace vr

#endif // ARX_VR_VRCAMERASHOT_H
