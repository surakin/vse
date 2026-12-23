// The game's enemies: they walk their routes, see what is in front of them and not through walls, hear shots, and do
// it all the same at any thread count.
#include "actor_components.h"
#include "game_rig.h"
#include "lang/scalar.h"
#include "math/vector.h"
#include "script/script_runtime.h"

#include <catch2/catch_test_macros.hpp>

using namespace vse;

namespace
{

constexpr u64 kEnemyTickNanos = 16'666'667;
constexpr f64 kEnemyDt = 1.0 / 60.0;

struct Watch : GameRig
{
    void Run(const game::PlayerControls& controls, u32 count, jobs::Scheduler* scheduler = nullptr)
    {
        for (u32 i = 0; i < count; ++i)
        {
            ++ticks;
            world.Tick(controls, kEnemyDt, kEnemyTickNanos, scheduler);
            world.Sync(1.0f);
        }
    }

    // The enemy that stands nearest to (x, z).
    u32 Near(f32 x, f32 z) const
    {
        u32 best = 0;
        f32 least = 1.0e9f;
        for (u32 i = 0; i < world.Enemies(); ++i)
        {
            const Vec3 at = world.EnemyPosition(i);
            const f32 far = (at.x - x) * (at.x - x) + (at.z - z) * (at.z - z);
            if (far < least)
            {
                best = i;
                least = far;
            }
        }
        return best;
    }

    // How far its facing is from the direction of `point`, in radians.
    f32 TurnedFrom(u32 enemy, const Vec3& point) const
    {
        const Vec3 at = world.EnemyPosition(enemy);
        const f32 turn = Atan2(point.x - at.x, point.z - at.z) - world.EnemyYaw(enemy);
        return Abs(Atan2(Sin(turn), Cos(turn)));
    }

    bool NoScriptFailed() { return world.Scripts().RecentErrors().Empty(); }
};

}  // namespace

TEST_CASE("Game: the enemies with routes walk them, facing the way they go", "[game][enemy]")
{
    Watch game;
    REQUIRE(game.Load());
    REQUIRE(game.world.Enemies() == 6);
    const u32 drone = game.Near(-6.0f, 0.0f);
    const u32 standing = game.Near(-7.0f, -34.0f);
    const Vec3 began = game.world.EnemyPosition(drone);
    const Vec3 stands = game.world.EnemyPosition(standing);
    game.Run(game::PlayerControls(), 240);
    CHECK(game.NoScriptFailed());
    const Vec3 before = game.world.EnemyPosition(drone);
    CHECK((before - began).Length() > 2.0f);
    CHECK_FALSE(game.world.EnemyAware(drone));
    game.Run(game::PlayerControls(), 1);
    const Vec3 after = game.world.EnemyPosition(drone);
    CHECK(game.TurnedFrom(drone, after + (after - before)) < 0.6f);
    CHECK((game.world.EnemyPosition(standing) - stands).Length() < 0.2f);
}

TEST_CASE("Game: a patrol goes on when a point of its route cannot be reached", "[game][enemy]")
{
    Watch game;
    REQUIRE(game.Load());
    const u32 drone = game.Near(-6.0f, 0.0f);
    // A body lies on the drone's first point, so that it cannot come within the reach that counts as there.
    const Vec3 point(6.0f, 0.0f, -7.0f);
    game.world.DamagePlayer(game::kPlayerHealth);
    game.world.PlacePlayer(point);
    game.Run(game::PlayerControls(), 1080);
    CHECK((game.world.EnemyPosition(drone) - point).Length() > 3.0f);
    CHECK(game.NoScriptFailed());
}

TEST_CASE("Game: an enemy sees the player in front of it, not behind it and not through a wall", "[game][enemy]")
{
    // The drone at (-6, 0) starts facing +z; the hub's wall is at z = 9.3 to 10.
    const auto notices = [](const Vec3& player)
    {
        Watch game;
        REQUIRE(game.Load());
        const u32 drone = game.Near(-6.0f, 0.0f);
        game.world.PlacePlayer(player);
        game.Run(game::PlayerControls(), 4);
        CHECK(game.NoScriptFailed());
        return game.world.EnemyAware(drone);
    };
    CHECK(notices(Vec3(-6.0f, 0.0f, 7.0f)));
    CHECK_FALSE(notices(Vec3(-6.0f, 0.0f, -7.0f)));
    CHECK_FALSE(notices(Vec3(-6.0f, 0.0f, 12.0f)));
}

TEST_CASE("Game: an enemy that sees the player stops and turns to it, and goes back to its route", "[game][enemy]")
{
    Watch game;
    REQUIRE(game.Load());
    const u32 drone = game.Near(-6.0f, 0.0f);
    const Vec3 player(-2.0f, 0.0f, 5.0f);
    game.world.PlacePlayer(player);
    game.Run(game::PlayerControls(), 60);
    REQUIRE(game.world.EnemyAware(drone));
    CHECK(game.TurnedFrom(drone, player) < 0.2f);
    const Vec3 held = game.world.EnemyPosition(drone);
    game.Run(game::PlayerControls(), 60);
    CHECK((game.world.EnemyPosition(drone) - held).Length() < 0.3f);

    // Gone from the level: after a while it walks again.
    game.world.PlacePlayer(Vec3(0.0f, 0.0f, 26.0f));
    game.Run(game::PlayerControls(), 480);
    CHECK_FALSE(game.world.EnemyAware(drone));
    CHECK((game.world.EnemyPosition(drone) - held).Length() > 2.0f);
    CHECK(game.NoScriptFailed());
}

TEST_CASE("Game: a shot is heard around walls, and only so far", "[game][enemy]")
{
    Watch game;
    REQUIRE(game.Load());
    const u32 drone = game.Near(-6.0f, 0.0f);
    const u32 far = game.Near(-7.0f, -34.0f);
    const Vec3 player(0.0f, 0.0f, 16.0f);
    game.world.PlacePlayer(player);
    game.Run(game::PlayerControls(), 2);
    REQUIRE_FALSE(game.world.EnemyAware(drone));
    game::PlayerControls fire;
    fire.fire = true;
    fire.turning = true;
    game.Run(fire, 1);
    Vector<game::Cue> cues;
    game.world.TakeCues(&cues);
    game.Run(game::PlayerControls(), 60);
    CHECK(game.world.EnemyAware(drone));
    CHECK(game.TurnedFrom(drone, player) < 0.2f);
    CHECK_FALSE(game.world.EnemyAware(far));
    u32 alerts = 0;
    cues.Clear();
    game.world.TakeCues(&cues);
    for (const game::Cue& cue : cues)
    {
        alerts += cue.kind == game::Cue::Kind::Alert ? 1 : 0;
    }
    CHECK(alerts >= 1);
    CHECK(game.NoScriptFailed());
}

TEST_CASE("Game: a dead enemy walks and thinks no more", "[game][enemy]")
{
    Watch game;
    REQUIRE(game.Load());
    const u32 drone = game.Near(-6.0f, 0.0f);
    game.world.PlacePlayer(Vec3(-6.0f, 0.0f, 6.0f));
    game::PlayerControls fire;
    fire.turning = true;
    fire.yaw = 3.14159265f;
    fire.shot_height = 1.0f;
    for (u32 i = 0; i < 300 && game.world.EnemyHealth(drone) != 0; ++i)
    {
        fire.fire = i % 2 == 0;
        game.Run(fire, 1);
    }
    REQUIRE(game.world.EnemyHealth(drone) == 0);
    CHECK_FALSE(game.world.EnemyAware(drone));
    u32 described_dead = 0;
    game.world.Entities().Query<ecs::Read<game::ActorBody>>().ForEach([&](const game::ActorBody& body)
                                                                      { described_dead += body.health == 0 ? 1 : 0; });
    CHECK(described_dead == 1);
    const Vec3 fell = game.world.EnemyPosition(drone);
    game.Run(game::PlayerControls(), 180);
    CHECK((game.world.EnemyPosition(drone) - fell).Length() == 0.0f);
    CHECK(game.NoScriptFailed());
}

TEST_CASE("Game: the enemies do the same at any thread count", "[game][enemy]")
{
    const auto play = [](u32 threads)
    {
        jobs::Scheduler::Config config;
        config.participants = threads;
        config.pin = false;
        jobs::Scheduler scheduler(config);
        Watch game;
        REQUIRE(game.Load());
        game.Run(game::PlayerControls(), 120, &scheduler);
        game.world.PlacePlayer(Vec3(0.0f, 0.0f, 8.0f));
        game::PlayerControls fire;
        fire.fire = true;
        fire.turning = true;
        fire.yaw = 3.14159265f;
        game.Run(fire, 30, &scheduler);
        game.Run(game::PlayerControls(), 240, &scheduler);
        CHECK(game.NoScriptFailed());
        CHECK(game.world.EnemyAware(game.Near(-6.0f, 0.0f)));
        return game.world.StateHash();
    };
    const u64 one = play(1);
    CHECK(play(4) == one);
    CHECK(play(16) == one);
}
