#pragma once
//! The player's two views: what each makes of the keys, the pointer and the mouse, and the camera each draws with. The
//! world is given movement and a facing and cannot tell which view they came from.

#include "game_world.h"
#include "math/vector.h"
#include "renderer/camera.h"
#include "types.h"

namespace game
{

using namespace vse;

class PlayerView
{
public:
    bool FirstPerson() const { return first_person_; }

    /// Changes the view; nothing when it is the one already shown. Into first person the look starts level, the way the
    /// player faces; back to the top, the facing is kept until the pointer moves.
    void SetFirstPerson(bool first_person, f32 player_yaw);

    /// The mouse's motion this frame, in pixels, turned by `radians` a pixel; first person only.
    void Look(f64 dx, f64 dy, f32 radians);
    /// Where the pointer is, 0 to 1 across and down the view; `inside` false when it is not over the window.
    void Pointer(bool inside, f32 x, f32 y);

    /// The controls of one tick.
    ///
    /// - Param strafe: -1 (left) to 1.
    /// - Param forward: -1 to 1: ahead in first person, up the screen from above.
    PlayerControls Controls(f32 strafe, f32 forward, bool sprint, const Vec3& feet, f32 aspect) const;

    renderer::Camera Camera(const Vec3& feet, f32 aspect) const;

    f32 Yaw() const { return yaw_; }
    f32 Pitch() const { return pitch_; }

private:
    bool first_person_ = false;
    f32 yaw_ = 0.0f;
    f32 pitch_ = 0.0f;
    bool seen_ = false;    // a pointer position is held
    bool aiming_ = false;  // it has moved since
    f32 pointer_x_ = 0.0f;
    f32 pointer_y_ = 0.0f;
};

}  // namespace game
