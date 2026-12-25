// The player's two views. See view.h.
#include "view.h"

#include "camera.h"
#include "lang/scalar.h"

namespace game
{

namespace
{

constexpr f32 kPi = 3.14159265f;
constexpr f32 kGunHeight = 1.0f;
constexpr f32 kShotFromEyes = 1.6f;
constexpr f32 kAimAtFeet = 0.3f;  // metres: nearer, the direction to it means nothing
constexpr f32 kMaxPitch = 85.0f * kPi / 180.0f;

}  // namespace

void PlayerView::SetFirstPerson(bool first_person, f32 player_yaw)
{
    if (first_person == first_person_)
    {
        return;
    }
    first_person_ = first_person;
    yaw_ = player_yaw;
    pitch_ = 0.0f;
    seen_ = false;
    aiming_ = false;
}

void PlayerView::Look(f64 dx, f64 dy, f32 radians)
{
    if (!first_person_)
    {
        return;
    }
    // Right and down are positive: a turn to the right lessens the yaw (about +Y from +Z).
    yaw_ -= static_cast<f32>(dx) * radians;
    yaw_ -= Floor((yaw_ + kPi) / (2.0f * kPi)) * 2.0f * kPi;
    pitch_ -= static_cast<f32>(dy) * radians;
    pitch_ = pitch_ > kMaxPitch ? kMaxPitch : pitch_ < -kMaxPitch ? -kMaxPitch : pitch_;
}

void PlayerView::Pointer(bool inside, f32 x, f32 y)
{
    // The pointer is held during mouse look: where it stands says nothing.
    if (first_person_ || !inside)
    {
        return;
    }
    aiming_ = aiming_ || (seen_ && (x != pointer_x_ || y != pointer_y_));
    seen_ = true;
    pointer_x_ = x;
    pointer_y_ = y;
}

PlayerControls PlayerView::Controls(f32 strafe, f32 forward, bool sprint, const Vec3& feet, f32 aspect) const
{
    PlayerControls controls;
    controls.sprint = sprint;
    if (first_person_)
    {
        const Vec3 ahead(Sin(yaw_), 0.0f, Cos(yaw_));
        const Vec3 right(-ahead.z, 0.0f, ahead.x);
        const Vec3 move = ahead * forward + right * strafe;
        controls.move_x = move.x;
        controls.move_z = move.z;
        controls.turning = true;
        controls.yaw = yaw_;
        controls.pitch = pitch_;
        controls.shot_height = kShotFromEyes;
        return controls;
    }
    controls.shot_height = kGunHeight;
    if (aiming_)
    {
        controls.aiming = PointUnderPointer(TopDownCamera(feet, aspect), pointer_x_, pointer_y_, kGunHeight,
                                            &controls.aim);
    }
    // Ahead is where the player faces: towards the pointer. Until it aims, or with the pointer on the player, up the
    // screen is ahead.
    Vec3 ahead(0.0f, 0.0f, -1.0f);
    if (controls.aiming)
    {
        const Vec3 toward(controls.aim.x - feet.x, 0.0f, controls.aim.z - feet.z);
        const f32 length = toward.Length();
        if (length > kAimAtFeet)
        {
            ahead = toward * (1.0f / length);
        }
    }
    const Vec3 right(-ahead.z, 0.0f, ahead.x);
    const Vec3 move = ahead * forward + right * strafe;
    controls.move_x = move.x;
    controls.move_z = move.z;
    return controls;
}

renderer::Camera PlayerView::Camera(const Vec3& feet, f32 aspect) const
{
    return first_person_ ? FirstPersonCamera(feet, yaw_, pitch_, aspect) : TopDownCamera(feet, aspect);
}

}  // namespace game
