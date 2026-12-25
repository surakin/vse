// The two views: what each makes of the input, and that the world cannot tell them apart.
#include "camera.h"
#include "game_rig.h"
#include "game_world.h"
#include "lang/scalar.h"
#include "view.h"

#include <catch2/catch_test_macros.hpp>

using namespace vse;

namespace
{

constexpr f32 kViewPi = 3.14159265f;
constexpr f32 kViewAspect = 16.0f / 9.0f;

// The same controls, drawn in one view throughout or switching every `every` ticks.
u64 RunViews(bool first_person, u32 every)
{
    GameRig game;
    REQUIRE(game.Load());
    bool held = first_person;
    for (u32 i = 0; i < 240; ++i)
    {
        game::PlayerControls controls;
        controls.move_z = -1.0f;
        controls.move_x = i > 120 ? -1.0f : 0.0f;
        controls.sprint = i > 60;
        controls.turning = true;
        controls.yaw = kViewPi - static_cast<f32>(i) * 0.01f;
        ++game.ticks;
        game.world.Tick(controls, 1.0 / 60.0, game.ticks * 16'666'667, nullptr);
        held = every != 0 && i % every == 0 ? !held : held;
        const renderer::Camera camera = game::FirstPersonCamera(game.world.PlayerPosition(), controls.yaw, 0.3f,
                                                                kViewAspect);
        game.world.Sync(0.5f, held ? &camera : nullptr);
        REQUIRE(game.world.WeaponDrawn() == held);
        REQUIRE(game.world.BodyDrawn() == !held);
    }
    return game.world.StateHash();
}

}  // namespace

TEST_CASE("game: the world is the same whichever view draws it, and however often the view changes", "[game]")
{
    const u64 above = RunViews(false, 0);
    CHECK(RunViews(true, 0) == above);
    CHECK(RunViews(false, 7) == above);
}

TEST_CASE("game: the view keeps the facing across a switch and moves as it looks", "[game]")
{
    game::PlayerView view;
    const Vec3 feet(0.0f, 0.0f, 0.0f);

    // From above: up the screen is north, and nothing aims until the pointer moves.
    view.Pointer(true, 0.9f, 0.5f);
    game::PlayerControls controls = view.Controls(0.0f, 1.0f, false, feet, kViewAspect);
    CHECK(controls.move_z == -1.0f);
    CHECK(!controls.aiming);
    CHECK(!controls.turning);
    view.Pointer(true, 0.8f, 0.5f);
    CHECK(view.Controls(0.0f, 0.0f, false, feet, kViewAspect).aiming);
    view.Look(500.0, 500.0, 0.01f);  // the mouse does not look from above
    CHECK(view.Pitch() == 0.0f);

    // Into first person facing east: ahead is east, right is south, and the look starts level.
    view.SetFirstPerson(true, kViewPi * 0.5f);
    CHECK(view.Yaw() == kViewPi * 0.5f);
    CHECK(view.Pitch() == 0.0f);
    controls = view.Controls(0.0f, 1.0f, true, feet, kViewAspect);
    CHECK(controls.move_x > 0.99f);
    CHECK(Abs(controls.move_z) < 0.001f);
    CHECK(controls.sprint);
    CHECK(controls.turning);
    CHECK(view.Controls(1.0f, 0.0f, false, feet, kViewAspect).move_z > 0.99f);
    CHECK(view.Camera(feet, kViewAspect).Forward().x > 0.99f);
    CHECK(Abs(view.Camera(feet, kViewAspect).position.y - 1.6f) < 0.001f);

    // The mouse to the right turns right (towards south), down looks down, and the pitch stops short of straight.
    view.Look(10.0, 10.0, 0.01f);
    CHECK(Abs(view.Yaw() - (kViewPi * 0.5f - 0.1f)) < 0.001f);
    CHECK(Abs(view.Pitch() + 0.1f) < 0.001f);
    CHECK(view.Camera(feet, kViewAspect).Forward().z > 0.05f);
    CHECK(view.Camera(feet, kViewAspect).Forward().y < -0.05f);
    view.Look(0.0, 100000.0, 0.01f);
    CHECK(view.Pitch() < -1.4f);
    CHECK(view.Pitch() > -1.55f);
    view.Look(100000.0, 0.0, 0.01f);
    CHECK(Abs(view.Yaw()) <= kViewPi + 0.001f);

    // Back above: the held pointer does not count as a move, so the facing stays until it does move.
    view.SetFirstPerson(false, 0.0f);
    view.Pointer(true, 0.2f, 0.2f);
    CHECK(!view.Controls(0.0f, 0.0f, false, feet, kViewAspect).aiming);
    view.Pointer(true, 0.2f, 0.2f);
    CHECK(!view.Controls(0.0f, 0.0f, false, feet, kViewAspect).aiming);
    view.Pointer(true, 0.3f, 0.2f);
    CHECK(view.Controls(0.0f, 0.0f, false, feet, kViewAspect).aiming);
}

TEST_CASE("game: from above, ahead is where the player faces", "[game]")
{
    game::PlayerView view;
    const Vec3 feet(0.0f, 0.0f, 0.0f);
    view.Pointer(true, 0.5f, 0.5f);
    view.Pointer(true, 0.9f, 0.5f);  // to the east of the player
    game::PlayerControls controls = view.Controls(0.0f, 1.0f, false, feet, kViewAspect);
    REQUIRE(controls.aiming);
    CHECK(controls.move_x > 0.9f);
    CHECK(Abs(controls.move_z) < 0.3f);
    controls = view.Controls(1.0f, 0.0f, false, feet, kViewAspect);  // its right is then south
    CHECK(controls.move_z > 0.9f);
}
