/*******************************************************************************

 * Copyright (c) 2026 Pixelwolf contributors
 * Licensed under the GNU General Public License version 3.
 *******************************************************************************/
#pragma once
#include <array>
#include <cmath>

namespace openblack::camera
{
struct PWCameraMotion
{
	float forward;
	float right;
	float pitch;
};

[[nodiscard]] constexpr PWCameraMotion ComputePWCameraMotion(bool w, bool s, bool a, bool d, bool ctrl, bool shift,
                                                              float delta)
{
	const auto longitudinal = static_cast<float>(w) - static_cast<float>(s);
	const auto lateral = static_cast<float>(d) - static_cast<float>(a);
	const auto speed = shift ? 2.0f : 1.0f;
	return {ctrl ? 0.0f : -longitudinal * delta * speed,
	        lateral * delta * speed,
	        ctrl ? longitudinal * delta : 0.0f};
}
// Translate along the actual view pitch instead of the horizontal plane.
inline std::array<float,2> PWForwardComponents(float movement,float pitch){
    return {movement*std::cos(pitch),movement*std::sin(pitch)};
}
} // namespace openblack::camera
