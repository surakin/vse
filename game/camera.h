#pragma once
//! The top-down view: it looks down on the player from the south, and finds what the pointer is over.

#include "math/vector.h"
#include "renderer/camera.h"
#include "types.h"

namespace game
{

using namespace vse;

/// The camera that follows `feet`, for a view of aspect `aspect`.
renderer::Camera TopDownCamera(const Vec3& feet, f32 aspect);

/// The point at gun height under the pointer.
///
/// - Param camera: the view drawn.
/// - Param x: the pointer, 0 at the left edge of the view and 1 at the right.
/// - Param y: 0 at the top and 1 at the bottom.
/// - Param height: the plane's height.
/// - Param point: receives the point.
/// - Returns: false when the ray does not come down to the plane.
bool PointUnderPointer(const renderer::Camera& camera, f32 x, f32 y, f32 height, Vec3* point);

}  // namespace game
