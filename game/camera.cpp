// The top-down view. See camera.h.
#include "camera.h"

#include "lang/scalar.h"

namespace game
{

namespace
{

// Steep, so that the station's 4 m walls hide little of the floor behind them.
constexpr f32 kPitch = 70.0f * 3.14159265f / 180.0f;
constexpr f32 kDistance = 17.0f;
// Walls between the camera and the player are not drawn: the near plane stands just short of the player, and slices
// the tops off whatever rises toward the camera there (the lower, the nearer the camera). The player's head (16.2 m
// deep) stays behind it.
constexpr f32 kNear = kDistance - 2.0f;
constexpr f32 kEyeHeight = 1.6f;

}  // namespace

renderer::Camera TopDownCamera(const Vec3& feet, f32 aspect)
{
    const Vec3 target = feet + Vec3(0.0f, 1.0f, 0.0f);
    const Vec3 eye = target + Vec3(0.0f, Sin(kPitch), Cos(kPitch)) * kDistance;
    renderer::Camera camera;
    camera.SetLookAt(eye, target, Vec3(0.0f, 1.0f, 0.0f));
    camera.fov_y = 45.0f * 3.14159265f / 180.0f;
    camera.aspect = aspect;
    camera.near_plane = kNear;
    camera.far_plane = 200.0f;
    return camera;
}

renderer::Camera FirstPersonCamera(const Vec3& feet, f32 yaw, f32 pitch, f32 aspect)
{
    const Vec3 eye = feet + Vec3(0.0f, kEyeHeight, 0.0f);
    const Vec3 ahead(Sin(yaw) * Cos(pitch), Sin(pitch), Cos(yaw) * Cos(pitch));
    renderer::Camera camera;
    camera.SetLookAt(eye, eye + ahead, Vec3(0.0f, 1.0f, 0.0f));
    camera.fov_y = 70.0f * 3.14159265f / 180.0f;
    camera.aspect = aspect;
    camera.near_plane = 0.03f;
    camera.far_plane = 200.0f;
    return camera;
}

bool PointUnderPointer(const renderer::Camera& camera, f32 x, f32 y, f32 height, Vec3* point)
{
    // Vulkan's clip space: y down, so the pointer's rows are its rows.
    const f32 half = Tan(camera.fov_y * 0.5f);
    const Vec3 ray = camera.Forward() + camera.Right() * ((2.0f * x - 1.0f) * half * camera.aspect) +
                     camera.Up() * ((1.0f - 2.0f * y) * half);
    if (ray.y > -1e-4f)
    {
        return false;
    }
    *point = camera.position + ray * ((height - camera.position.y) / ray.y);
    return true;
}

}  // namespace game
