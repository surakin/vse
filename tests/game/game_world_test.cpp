// The game's player on the null device: a scripted run walks the level the same at any thread count, walls stop it,
// and the top-down view finds what the pointer is over.
#include "camera.h"
#include "game_world.h"
#include "lang/scalar.h"
#include "math/vector.h"
#include "rhi/null/null_device.h"

#include <catch2/catch_test_macros.hpp>

using namespace vse;

namespace
{

constexpr u64 kTickNanos = 16'666'667;
constexpr f64 kDt = 1.0 / 60.0;

struct Game
{
    rhi::NullDevicePtr device = rhi::CreateNullDevice(rhi::NullDeviceOptions{});
    renderer::MaterialSystem materials{device.Get(), renderer::MaterialSystemDesc{}};
    renderer::GBufferTemplates templates = renderer::CreateGBufferTemplates(&materials);
    game::GameWorld world;
    u64 ticks = 0;

    bool Load() { return world.Load(StringView(GAME_PAK_FILE), device.Get(), &materials, templates, nullptr); }

    void Run(const game::PlayerControls& controls, u32 count, jobs::Scheduler* scheduler = nullptr)
    {
        for (u32 i = 0; i < count; ++i)
        {
            ++ticks;
            world.Tick(controls, kDt, ticks * kTickNanos, scheduler);
            world.Sync(1.0f);
        }
    }
};

game::PlayerControls Move(f32 x, f32 z, bool sprint = false)
{
    game::PlayerControls controls;
    controls.move_x = x;
    controls.move_z = z;
    controls.sprint = sprint;
    return controls;
}

struct Outcome
{
    Vec3 position;
    u64 hash = 0;
};

// North up the airlock's corridor into the hub, then around its pillar to the west corridor.
Outcome RunScript(u32 threads)
{
    jobs::Scheduler::Config config;
    config.participants = threads;
    config.pin = false;
    jobs::Scheduler scheduler(config);
    Game game;
    REQUIRE(game.Load());
    game.Run(Move(0.0f, -1.0f), 120, &scheduler);
    game.Run(Move(0.0f, -1.0f, true), 210, &scheduler);
    game.Run(Move(-1.0f, -1.0f), 40, &scheduler);
    game.Run(Move(-1.0f, 0.0f, true), 150, &scheduler);
    game.Run(Move(0.0f, 0.0f), 30, &scheduler);
    return {game.world.PlayerPosition(), game.world.StateHash()};
}

}  // namespace

TEST_CASE("game: a scripted run ends at the same place and state at 1, 4 and 16 threads", "[game]")
{
    const Outcome one = RunScript(1);
    CHECK(one.position.z < 4.0f);  // through the airlock's corridor into the hub
    CHECK(one.position.x < -4.0f);
    CHECK(Abs(one.position.y) < 0.05f);
    for (const u32 threads : {4u, 16u})
    {
        const Outcome other = RunScript(threads);
        CHECK(other.hash == one.hash);
        CHECK(other.position.x == one.position.x);
        CHECK(other.position.z == one.position.z);
    }
}

TEST_CASE("game: the player walks, sprints, is stopped by a wall and faces what it aims at", "[game]")
{
    Game game;
    REQUIRE(game.Load());
    const Vec3 start = game.world.PlayerPosition();
    CHECK(game.world.PlayerGait() == game::Gait::Idle);

    game.Run(Move(0.0f, -1.0f), 30);
    const f32 walked = start.z - game.world.PlayerPosition().z;
    CHECK(walked > 1.4f);
    CHECK(walked < 1.7f);
    CHECK(game.world.PlayerGait() == game::Gait::Walk);
    CHECK(Abs(Abs(game.world.PlayerYaw()) - 3.14159265f) < 0.01f);  // north

    game.Run(Move(0.0f, -1.0f, true), 30);
    CHECK(start.z - walked - game.world.PlayerPosition().z > 2.5f);
    CHECK(game.world.PlayerGait() == game::Gait::Sprint);

    // A diagonal is no faster than a straight line.
    const Vec3 before = game.world.PlayerPosition();
    game.Run(Move(1.0f, 1.0f), 15);
    const Vec3 step = game.world.PlayerPosition() - before;
    CHECK(Sqrt(step.x * step.x + step.z * step.z) < 0.85f);

    // Against the wall the body stands, so it is drawn standing; aiming turns it without moving it.
    game.Run(Move(1.0f, 0.0f, true), 240);
    // The wall's face is at x = 5.3, and the body's radius is 0.4.
    CHECK(game.world.PlayerPosition().x < 4.92f);
    CHECK(game.world.PlayerPosition().x > 4.7f);
    CHECK(game.world.PlayerGait() == game::Gait::Idle);
    game::PlayerControls aim;
    aim.aiming = true;
    aim.aim = game.world.PlayerPosition() + Vec3(-3.0f, 1.0f, 0.0f);
    game.Run(aim, 2);
    CHECK(Abs(game.world.PlayerYaw() + 1.57079633f) < 0.01f);
}

TEST_CASE("game: the drawn character is where the body is and faces where it aims, in the same tick", "[game]")
{
    Game game;
    REQUIRE(game.Load());
    game.Run(Move(0.0f, -1.0f, true), 20);
    CHECK(Abs(game.world.DrawnPosition().z - game.world.PlayerPosition().z) < 0.001f);
    CHECK(Abs(game.world.DrawnPosition().y - game.world.PlayerPosition().y) < 0.001f);
    game::PlayerControls aim;
    aim.aiming = true;
    aim.aim = game.world.PlayerPosition() + Vec3(3.0f, 1.0f, 0.0f);
    game.Run(aim, 1);
    CHECK(Abs(game.world.DrawnYaw() - 1.57079633f) < 0.01f);
}

TEST_CASE("game: the top-down view finds the point under the pointer and keeps the player in front of its near plane",
          "[game]")
{
    const Vec3 feet(3.0f, 0.0f, -7.0f);
    const renderer::Camera camera = game::TopDownCamera(feet, 16.0f / 9.0f);
    Vec3 middle;
    REQUIRE(game::PointUnderPointer(camera, 0.5f, 0.5f, 1.0f, &middle));
    CHECK(Abs(middle.x - feet.x) < 0.001f);
    CHECK(Abs(middle.z - feet.z) < 0.001f);
    Vec3 right;
    Vec3 up;
    REQUIRE(game::PointUnderPointer(camera, 0.9f, 0.5f, 1.0f, &right));
    REQUIRE(game::PointUnderPointer(camera, 0.5f, 0.1f, 1.0f, &up));
    CHECK(right.x > middle.x + 3.0f);  // screen right is east
    CHECK(up.z < middle.z - 2.0f);     // screen up is north
    CHECK(Abs(up.y - 1.0f) < 0.001f);

    const Vec3 head = feet + Vec3(0.0f, 1.9f, 0.0f);
    CHECK((head - camera.position).Dot(camera.Forward()) > camera.near_plane);
    // A 4 m wall 1.5 m on the camera's side of the player is cut; one 3 m behind the player is whole.
    const Vec3 front = feet + Vec3(0.0f, 4.0f, 1.5f);
    const Vec3 behind = feet + Vec3(0.0f, 4.0f, -3.0f);
    CHECK((front - camera.position).Dot(camera.Forward()) < camera.near_plane);
    CHECK((behind - camera.position).Dot(camera.Forward()) > camera.near_plane);
}
