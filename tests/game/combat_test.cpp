// The game's weapons, health and pickups: the rules of the magazines, what a shot hits and what stops it, and what the
// scripts hear of it.
#include "animation/components.h"
#include "game_rig.h"
#include "game_world.h"
#include "script/entity_bindings.h"
#include "script/event_bus.h"
#include "script/script_runtime.h"
#include "string/string.h"

#include <catch2/catch_test_macros.hpp>

using namespace vse;

namespace
{

constexpr u64 kShotTickNanos = 16'666'667;
constexpr f64 kShotDt = 1.0 / 60.0;
constexpr f32 kNorth = 3.14159265f;
constexpr f32 kEast = 1.57079633f;

struct Fight : GameRig
{
    // `seconds` is one tick's length: a long one moves a projectile far in a step.
    void Run(const game::PlayerControls& controls, u32 count, f64 seconds = kShotDt)
    {
        for (u32 i = 0; i < count; ++i)
        {
            ++ticks;
            world.Tick(controls, seconds, kShotTickNanos, nullptr);
            world.Sync(1.0f);
        }
    }

    // The enemy nearest a point: the level names them, the tests place them.
    u32 EnemyAt(f32 x, f32 z) const
    {
        u32 found = 0;
        f32 nearest = 1.0e9f;
        for (u32 i = 0; i < world.Enemies(); ++i)
        {
            const Vec3 at = world.EnemyPosition(i);
            const f32 square = (at.x - x) * (at.x - x) + (at.z - z) * (at.z - z);
            if (square < nearest)
            {
                nearest = square;
                found = i;
            }
        }
        return found;
    }
};

game::PlayerControls Facing(f32 yaw, bool fire = false, u32 select = 0)
{
    game::PlayerControls controls;
    controls.turning = true;
    controls.yaw = yaw;
    controls.fire = fire;
    controls.select = select;
    return controls;
}

struct Heard
{
    u32 count = 0;
    i64 last = -1;
    String<HeapAllocator> kind{HeapAllocator::Default()};
};

void OnHealth(void* user, const script::EventRecord& event)
{
    Heard* heard = static_cast<Heard*>(user);
    ++heard->count;
    heard->last = event.payload.Find(StringView("health"))->AsInt();
}

void OnCount(void* user, const script::EventRecord&)
{
    ++static_cast<Heard*>(user)->count;
}

void OnNumber(void* user, const script::EventRecord& event)
{
    Heard* heard = static_cast<Heard*>(user);
    ++heard->count;
    heard->last = event.payload.AsInt();
}

void OnKind(void* user, const script::EventRecord& event)
{
    Heard* heard = static_cast<Heard*>(user);
    ++heard->count;
    heard->kind = String<HeapAllocator>(HeapAllocator::Default(), event.payload.Find(StringView("kind"))->Text());
}

const char* const kEar = R"LUA(
behavior('ear', {
  on_create = function(self)
    event.on('hit', function(me, payload) event.emit('heard', payload.health) end)
  end,
})
)LUA";

}  // namespace

TEST_CASE("Game: a weapon fires at its rate and reloads an empty magazine", "[game][combat]")
{
    game::Arsenal arsenal;
    u32 shots = 0;
    for (u32 i = 0; i < 60; ++i)
    {
        shots += arsenal.Tick(0, true, false) ? 1 : 0;
    }
    CHECK(shots == 3);
    for (u32 i = 0; i < 600 && arsenal.Magazine(game::Weapon::Rifle) != 0; ++i)
    {
        static_cast<void>(arsenal.Tick(0, true, false));
    }
    REQUIRE(arsenal.Magazine(game::Weapon::Rifle) == 0);
    CHECK_FALSE(arsenal.Tick(0, true, false));
    CHECK(arsenal.Reloading());
    for (u32 i = 0; i < game::SpecOf(game::Weapon::Rifle).reload; ++i)
    {
        CHECK_FALSE(arsenal.Tick(0, false, false));
    }
    CHECK(arsenal.Magazine(game::Weapon::Rifle) == 12);
    CHECK(arsenal.Reserve(game::Weapon::Rifle) == game::kUnlimited);
}

TEST_CASE("Game: the repeater's ammunition runs out, and ammunition found before the weapon is kept", "[game][combat]")
{
    game::Arsenal arsenal;
    static_cast<void>(arsenal.Tick(2, false, false));
    CHECK(arsenal.Current() == game::Weapon::Rifle);  // not carried yet

    CHECK(arsenal.AddAmmunition(game::Weapon::Repeater, 4));
    arsenal.Give(game::Weapon::Repeater, 1);
    CHECK(arsenal.Current() == game::Weapon::Repeater);
    CHECK(arsenal.Magazine(game::Weapon::Repeater) == 30);
    CHECK(arsenal.Reserve(game::Weapon::Repeater) == 5);

    u32 shots = 0;
    for (u32 i = 0; i < 1000; ++i)
    {
        shots += arsenal.Tick(0, true, false) ? 1 : 0;
    }
    CHECK(shots == 35);
    CHECK(arsenal.Magazine(game::Weapon::Repeater) == 0);
    CHECK(arsenal.Reserve(game::Weapon::Repeater) == 0);
    CHECK_FALSE(arsenal.Reloading());

    CHECK(arsenal.AddAmmunition(game::Weapon::Repeater, 200));
    CHECK(arsenal.Reserve(game::Weapon::Repeater) == 120);
    CHECK_FALSE(arsenal.AddAmmunition(game::Weapon::Repeater, 1));
    CHECK_FALSE(arsenal.AddAmmunition(game::Weapon::Rifle, 1));
}

TEST_CASE("Game: the rifle hits what is ahead at once, and the dead stop nothing", "[game][combat]")
{
    Fight game;
    REQUIRE(game.Load());
    REQUIRE(game.world.Enemies() == 6);
    const u32 drone = game.EnemyAt(-6.0f, 0.0f);
    game.world.PlacePlayer(Vec3(-6.0f, 0.0f, 6.0f));
    game.Run(Facing(kNorth), 2);

    Heard hits;
    Heard kills;
    game.world.Scripts().Events().Subscribe("hit", &OnHealth, &hits);
    game.world.Scripts().Events().Subscribe("killed", &OnCount, &kills);

    game.Run(Facing(kNorth, true), 1);
    CHECK(game.world.EnemyHealth(drone) == 66);
    game.Run(Facing(kNorth, true), 40);
    game.Run(Facing(kNorth), 1);  // an event arrives the tick after
    CHECK(game.world.EnemyHealth(drone) == 0);
    CHECK(hits.count == 3);
    CHECK(hits.last == 0);
    CHECK(kills.count == 1);

    game.Run(Facing(kNorth, true), 40);
    CHECK(hits.count == 3);  // the body is gone: shots pass
}

TEST_CASE("Game: a shot the wrong way misses", "[game][combat]")
{
    Fight game;
    REQUIRE(game.Load());
    game.world.PlacePlayer(Vec3(-6.0f, 0.0f, 6.0f));
    game.Run(Facing(0.0f, true), 90);
    CHECK(game.world.Weapons().Magazine(game::Weapon::Rifle) < 12);
    for (u32 i = 0; i < game.world.Enemies(); ++i)
    {
        CHECK(game.world.EnemyHealth(i) >= 60);
        CHECK(game.world.EnemyHealth(i) != 66);
    }
}

TEST_CASE("Game: a wall stops a shot, and a projectile does not pass through it in one long step", "[game][combat]")
{
    Fight game;
    REQUIRE(game.Load());
    const u32 trooper = game.EnemyAt(24.0f, 2.0f);
    // South of the control room, outside its wall.
    game.world.PlacePlayer(Vec3(24.0f, 0.0f, 14.0f));
    game.Run(Facing(kNorth, true), 1);
    CHECK(game.world.EnemyHealth(trooper) == 120);

    // From inside the room the same shot lands.
    game.world.PlacePlayer(Vec3(24.0f, 0.0f, 6.0f));
    game.Run(Facing(kNorth), 30);
    game.Run(Facing(kNorth, true), 1);
    CHECK(game.world.EnemyHealth(trooper) == 86);

    // Eighteen metres in one step, the room's south wall on the way: a projectile that skipped it would still fly.
    game.world.PlacePlayer(Vec3(22.0f, 0.0f, 2.0f));
    game.world.GiveRepeater(30);
    game.Run(Facing(0.0f, true, 2), 1, 1.0);
    CHECK(game.world.Weapons().Magazine(game::Weapon::Repeater) == 29);
    CHECK(game.world.Projectiles() == 0);
}

TEST_CASE("Game: the repeater's projectile flies to what it hits", "[game][combat]")
{
    Fight game;
    REQUIRE(game.Load());
    const u32 drone = game.EnemyAt(-6.0f, 0.0f);
    game.world.PlacePlayer(Vec3(-6.0f, 0.0f, 6.0f));
    game.world.GiveRepeater(0);
    game.Run(Facing(kNorth, true), 1);
    CHECK(game.world.Projectiles() == 1);
    CHECK(game.world.EnemyHealth(drone) == 100);
    game.Run(Facing(kNorth), 30);
    CHECK(game.world.EnemyHealth(drone) == 88);
    CHECK(game.world.Projectiles() == 0);
}

TEST_CASE("Game: what lies about is taken when it is of use", "[game][combat]")
{
    Fight game;
    REQUIRE(game.Load());
    Heard taken;
    game.world.Scripts().Events().Subscribe("pickup", &OnKind, &taken);

    // Full health leaves the health where it is.
    game.world.PlacePlayer(Vec3(26.0f, 0.0f, -2.0f));
    game.Run(Facing(kNorth), 2);
    CHECK(taken.count == 0);
    game.world.DamagePlayer(60);
    game.Run(Facing(kNorth), 2);
    CHECK(game.world.Health() == 90);
    CHECK(taken.count == 1);
    CHECK(taken.kind.View() == StringView("health"));

    game.world.PlacePlayer(Vec3(-31.0f, 0.0f, 1.0f));
    game.Run(Facing(kNorth), 2);
    CHECK(game.world.Weapons().Has(game::Weapon::Repeater));
    CHECK(game.world.Weapons().Current() == game::Weapon::Repeater);
    CHECK(game.world.Weapons().Reserve(game::Weapon::Repeater) == 30);

    game.world.PlacePlayer(Vec3(22.0f, 0.0f, -3.0f));
    game.Run(Facing(kNorth), 2);
    CHECK(game.world.Weapons().Reserve(game::Weapon::Repeater) == 60);
    CHECK(taken.count == 3);
}

TEST_CASE("Game: the dead neither move nor fire", "[game][combat]")
{
    Fight game;
    REQUIRE(game.Load());
    game.world.DamagePlayer(1000);
    CHECK(game.world.Health() == 0);
    CHECK(game.world.PlayerGait() == game::Gait::Dead);
    const Vec3 at = game.world.PlayerPosition();
    game::PlayerControls controls = Facing(kEast, true);
    controls.move_x = 1.0f;
    game.Run(controls, 30);
    CHECK(game.world.PlayerPosition().x == at.x);
    CHECK(game.world.Weapons().Magazine(game::Weapon::Rifle) == 12);
    CHECK(game.world.PlayerGait() == game::Gait::Dead);
}

TEST_CASE("Game: a script hears a hit", "[game][combat]")
{
    Fight game;
    REQUIRE(game.Load());
    game.world.Scripts().AddScript("ear", CopyShared(ByteSpan(reinterpret_cast<const byte*>(kEar), CStrLength(kEar))));
    const ecs::Entity ear = game.world.Entities().Create(ecs::LocalTransform{}, ecs::WorldTransform{});
    REQUIRE(game.world.Entities().Add(ear, script::ScriptComponent("ear", script::Value())) == ecs::Status::Ok);
    game.world.PlacePlayer(Vec3(-6.0f, 0.0f, 6.0f));
    game.Run(Facing(kNorth), 2);
    Heard heard;
    game.world.Scripts().Events().Subscribe("heard", &OnNumber, &heard);
    game.Run(Facing(kNorth, true), 1);
    game.Run(Facing(kNorth), 4);
    CHECK(heard.count == 1);
    CHECK(heard.last == 66);
}

TEST_CASE("Game: a fight comes out the same at any thread count", "[game][combat]")
{
    const auto fight = [](u32 threads)
    {
        jobs::Scheduler::Config config;
        config.participants = threads;
        config.pin = false;
        jobs::Scheduler scheduler(config);
        Fight game;
        REQUIRE(game.Load());
        game.world.PlacePlayer(Vec3(-6.0f, 0.0f, 8.0f));
        game.world.GiveRepeater(30);
        for (u32 i = 0; i < 240; ++i)
        {
            ++game.ticks;
            game.world.Tick(Facing(kNorth, true), kShotDt, kShotTickNanos, &scheduler);
        }
        CHECK(game.world.EnemyHealth(game.EnemyAt(-6.0f, 0.0f)) == 0);
        return game.world.StateHash();
    };
    const u64 one = fight(1);
    CHECK(fight(4) == one);
    CHECK(fight(16) == one);
}

TEST_CASE("Game: an empty magazine reloads by itself, and found ammunition never passes the most carried",
          "[game][combat]")
{
    game::Arsenal arsenal;
    for (u32 i = 0; i < 600 && arsenal.Magazine(game::Weapon::Rifle) != 0; ++i)
    {
        static_cast<void>(arsenal.Tick(0, true, false));
    }
    static_cast<void>(arsenal.Tick(0, false, false));  // the trigger let go
    CHECK(arsenal.Reloading());

    CHECK(arsenal.AddAmmunition(game::Weapon::Repeater, 120));
    arsenal.Give(game::Weapon::Repeater, 30);
    CHECK(arsenal.Reserve(game::Weapon::Repeater) == 120);
    arsenal.Give(game::Weapon::Repeater, 30);
    CHECK(arsenal.Reserve(game::Weapon::Repeater) == 120);
}

TEST_CASE("Game: a player put somewhere is drawn there at once", "[game][combat]")
{
    Fight game;
    REQUIRE(game.Load());
    game.Run(Facing(kNorth), 2);
    game.world.PlacePlayer(Vec3(-6.0f, 0.0f, 6.0f));
    game.world.Sync(0.5f);
    CHECK(game.world.DrawnPosition().x == -6.0f);
    CHECK(game.world.DrawnPosition().z == 6.0f);
}

TEST_CASE("Game: an enemy that comes while the game runs is posed before it is drawn", "[game][combat]")
{
    GameRig game;
    REQUIRE(game.Load());
    REQUIRE(game.world.AddCrowd(4) == 4);
    usize unposed = 0;
    usize skins = 0;
    auto query = game.world.Entities().Query<ecs::Read<animation::SkeletonInstance>>();
    query.ForEach(
        [&](const animation::SkeletonInstance& skin)
        {
            ++skins;
            unposed += skin.palette.Size() == 0 ? 1u : 0u;
        });
    CHECK(skins >= 10);  // the player's two and four enemies'
    CHECK(unposed == 0);
}

TEST_CASE("Game: the weapon in hand is part of the state", "[game][combat]")
{
    Fight one;
    Fight other;
    REQUIRE(one.Load());
    REQUIRE(other.Load());
    one.world.GiveRepeater(30);
    other.world.GiveRepeater(30);
    one.Run(Facing(kNorth), 1);
    other.Run(Facing(kNorth, false, 1), 1);
    CHECK(one.world.StateHash() != other.world.StateHash());
}
