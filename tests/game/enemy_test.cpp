// The game's enemies: they walk their routes, see what is in front of them and not through walls, hear shots, and do
// it all the same at any thread count.
#include "actor_components.h"
#include "game_rig.h"
#include "io/file.h"
#include "physics/query.h"
#include "string/string.h"
#include "temp_dir.h"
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

    // Runs until the enemy does `state`, `most` ticks at the longest.
    bool Until(u32 enemy, game::EnemyState state, u32 most)
    {
        for (u32 i = 0; i < most && world.EnemyDoing(enemy) != state; ++i)
        {
            Run(game::PlayerControls(), 1);
        }
        return world.EnemyDoing(enemy) == state;
    }

    bool Cued(game::Cue::Kind kind)
    {
        Vector<game::Cue> cues;
        world.TakeCues(&cues);
        for (const game::Cue& cue : cues)
        {
            if (cue.kind == kind)
            {
                return true;
            }
        }
        return false;
    }

    f32 From(u32 enemy, const Vec3& point) const
    {
        const Vec3 away = world.EnemyPosition(enemy) - point;
        return Sqrt(away.x * away.x + away.z * away.z);
    }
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
    CHECK(game.world.EnemyDoing(drone) == game::EnemyState::Patrol);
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

TEST_CASE("Game: a drone notices, is seen to wind up, and hits with its ray", "[game][enemy]")
{
    Watch game;
    REQUIRE(game.Load());
    const u32 drone = game.Near(-6.0f, 0.0f);
    game.world.PlacePlayer(Vec3(-6.0f, 0.0f, 6.0f));
    REQUIRE(game.Until(drone, game::EnemyState::Notice, 10));
    REQUIRE(game.Until(drone, game::EnemyState::Attack, 60));
    CHECK(game.world.Health() == game::kPlayerHealth);
    u32 ticks_wound = 0;
    bool wound_up = false;
    while (game.world.Health() == game::kPlayerHealth && ticks_wound < 120)
    {
        wound_up = wound_up || game.Cued(game::Cue::Kind::WindUp);
        game.Run(game::PlayerControls(), 1);
        ++ticks_wound;
    }
    CHECK(wound_up);
    CHECK(ticks_wound > 30);
    CHECK(game.world.Health() == game::kPlayerHealth - 15);
    CHECK(game.NoScriptFailed());
}

TEST_CASE("Game: a drone's ray can be stepped out of", "[game][enemy]")
{
    Watch game;
    REQUIRE(game.Load());
    game.world.PlacePlayer(Vec3(-6.0f, 0.0f, 6.0f));
    bool wound_up = false;
    for (u32 i = 0; i < 120 && !wound_up; ++i)
    {
        game.Run(game::PlayerControls(), 1);
        wound_up = game.Cued(game::Cue::Kind::WindUp);
    }
    REQUIRE(wound_up);
    game.world.PlacePlayer(Vec3(-3.0f, 0.0f, 6.0f));
    bool fired = false;
    for (u32 i = 0; i < 60; ++i)
    {
        game.Run(game::PlayerControls(), 1);
        fired = fired || game.Cued(game::Cue::Kind::EnemyShot);
    }
    CHECK(fired);
    CHECK(game.world.Health() == game::kPlayerHealth);
}

TEST_CASE("Game: a hurt drone comes on while it shoots, and one out of reach is chased", "[game][enemy]")
{
    Watch game;
    REQUIRE(game.Load());
    const u32 drone = game.Near(-6.0f, 0.0f);
    const Vec3 player(-6.0f, 0.0f, 8.0f);
    game.world.PlacePlayer(player);
    REQUIRE(game.Until(drone, game::EnemyState::Attack, 60));
    game.Run(game::PlayerControls(), 20);
    const f32 held = game.From(drone, player);
    CHECK(held > 7.0f);
    game.world.DamageEnemy(drone, 10);
    game.Run(game::PlayerControls(), 90);
    CHECK(game.From(drone, player) < held - 1.0f);

    // Behind the hub's wall: it goes to where it last saw the player.
    game.world.PlacePlayer(Vec3(-6.0f, 0.0f, 12.0f));
    CHECK(game.Until(drone, game::EnemyState::Chase, 90));
    CHECK(game.Until(drone, game::EnemyState::Patrol, 600));
    CHECK(game.NoScriptFailed());
}

TEST_CASE("Game: a skitterer rushes and claws", "[game][enemy]")
{
    Watch game;
    REQUIRE(game.Load());
    const u32 skitterer = game.Near(-28.0f, -2.0f);
    const Vec3 player(-28.0f, 0.0f, 4.0f);
    game.world.PlacePlayer(player);
    REQUIRE(game.Until(skitterer, game::EnemyState::Attack, 120));
    game.Run(game::PlayerControls(), 60);
    CHECK(game.From(skitterer, player) < 1.8f);
    CHECK(game.world.Health() < game::kPlayerHealth);
    CHECK(game.NoScriptFailed());
}

TEST_CASE("Game: a trooper shoots, and backs off when hurt with nowhere to hide", "[game][enemy]")
{
    Watch game;
    REQUIRE(game.Load());
    const u32 trooper = game.Near(24.0f, 2.0f);
    const Vec3 player(21.0f, 0.0f, 0.0f);  // in the room with it
    game.world.PlacePlayer(player);
    REQUIRE(game.Until(trooper, game::EnemyState::Attack, 120));
    for (u32 i = 0; i < 120 && game.world.Health() == game::kPlayerHealth; ++i)
    {
        game.Run(game::PlayerControls(), 1);
    }
    CHECK(game.world.Health() < game::kPlayerHealth);

    const f32 near = game.From(trooper, player);
    game.world.DamageEnemy(trooper, 10);
    REQUIRE(game.Until(trooper, game::EnemyState::Cover, 10));
    game.Run(game::PlayerControls(), 90);
    CHECK(game.From(trooper, player) > near + 1.0f);
    CHECK(game.NoScriptFailed());
}

TEST_CASE("Game: a hurt trooper goes where the walls hide it, and comes out again", "[game][enemy]")
{
    Watch game;
    REQUIRE(game.Load());
    const u32 trooper = game.Near(24.0f, 2.0f);
    const Vec3 player(15.0f, 0.0f, 0.0f);  // in the corridor, looking in through the door
    game.world.PlacePlayer(player);
    game.Run(game::PlayerControls(), 2);
    game.world.DamageEnemy(trooper, 10);
    REQUIRE(game.Until(trooper, game::EnemyState::Cover, 10));
    game.Run(game::PlayerControls(), 180);
    const Vec3 at = game.world.EnemyPosition(trooper);
    const Vec3 eye = at + Vec3(0.0f, 1.5f, 0.0f);
    const Vec3 way = player + Vec3(0.0f, 1.3f, 0.0f) - eye;
    physics::PhysicsQueryFilter walls;
    walls.layer_mask = 1u << game::kWallLayer;
    physics::PhysicsHit hit;
    INFO("at " << at.x << " " << at.z);
    CHECK(physics::RayCast(game.world.Physics(), Vec3d(eye.x, eye.y, eye.z), way * (1.0f / way.Length()), way.Length(),
                           walls, &hit));
    CHECK(game.Until(trooper, game::EnemyState::Chase, 300));
    CHECK(game.NoScriptFailed());
}

TEST_CASE("Game: a fight with all three kinds is the same at any thread count", "[game][enemy]")
{
    const auto play = [](u32 threads)
    {
        jobs::Scheduler::Config config;
        config.participants = threads;
        config.pin = false;
        jobs::Scheduler scheduler(config);
        Watch game;
        REQUIRE(game.Load());
        for (const Vec3& place : {Vec3(-6.0f, 0.0f, 6.0f), Vec3(21.0f, 0.0f, 0.0f), Vec3(-28.0f, 0.0f, 4.0f)})
        {
            game.world.DamagePlayer(-1);
            game.world.PlacePlayer(place);
            game.Run(game::PlayerControls(), 150, &scheduler);
            for (u32 i = 0; i < game.world.Enemies(); ++i)
            {
                game.world.DamageEnemy(i, 5);
            }
            game.Run(game::PlayerControls(), 60, &scheduler);
        }
        CHECK(game.NoScriptFailed());
        return game.world.StateHash();
    };
    const u64 one = play(1);
    CHECK(play(4) == one);
    CHECK(play(16) == one);
}

// A folder with copies of the game's scripts, to be edited.
struct ScriptFolder
{
    io_test::TempDir dir;
    String<HeapAllocator> enemy{HeapAllocator::Default()};
    String<HeapAllocator> fsm{HeapAllocator::Default()};

    ScriptFolder()
    {
        enemy = Read("enemy.lua");
        fsm = Read("fsm.lua");
    }

    static String<HeapAllocator> Read(const char* name)
    {
        io::Path assets;
        REQUIRE(io::Path::Parse(StringView(GAME_ASSETS_DIR), io::NativePathStyle(), &assets));
        Vector<u8> text;
        REQUIRE(io::ReadFile(assets.Join("scripts").Join(name), &text).Ok());
        return String<HeapAllocator>(HeapAllocator::Default(),
                                     StringView(reinterpret_cast<const char*>(text.Data()), text.Size()));
    }

    void Write(const char* name, StringView text)
    {
        io::FilePtr file;
        REQUIRE(io::File::Open(dir.Path().Join(name), io::OpenMode::Write, io::kOpenNone, &file).Ok());
        REQUIRE(file->Write(text.Data(), text.Length(), 0).Ok());
        REQUIRE(file->Close().Ok());
    }

    void WriteAll()
    {
        Write("enemy.lua", enemy.View());
        Write("fsm.lua", fsm.View());
    }
};

// `text` with the one place that says `from` saying `to`.
String<HeapAllocator> Edited(StringView text, StringView from, StringView to)
{
    const usize at = text.Find(from);
    REQUIRE(at < text.Length());
    String<HeapAllocator> out(HeapAllocator::Default(), text.Substring(0, at));
    out.Append(to);
    out.Append(text.Substring(at + from.Length(), text.Length() - at - from.Length()));
    return out;
}

TEST_CASE("Game: a changed script is taken up by the running game", "[game][enemy]")
{
    ScriptFolder scripts;
    Watch game;
    REQUIRE(game.Load());
    CHECK_FALSE(game.world.WatchScripts(scripts.dir.Path().View()));  // nothing there yet
    scripts.WriteAll();
    REQUIRE(game.world.WatchScripts(scripts.dir.Path().View()));
    CHECK(game.world.PollScripts() == 0);  // nothing has changed
    game.Run(game::PlayerControls(), 5);

    // The drone is made to be blind: the player in front of it goes unnoticed.
    const String<HeapAllocator> blind = Edited(scripts.enemy.View(), "  if distance > type.sight then return nil end",
                                               "  if true then return nil end");
    scripts.Write("enemy.lua", blind.View());
    CHECK(game.world.PollScripts() == 1);
    game.world.PlacePlayer(Vec3(-6.0f, 0.0f, 6.0f));
    game.Run(game::PlayerControls(), 30);
    CHECK_FALSE(game.world.EnemyAware(game.Near(-6.0f, 0.0f)));
    CHECK(game.NoScriptFailed());
}

TEST_CASE("Game: a changed script changes what the living enemies do about a shot", "[game][enemy]")
{
    ScriptFolder scripts;
    scripts.WriteAll();
    Watch game;
    REQUIRE(game.Load());
    REQUIRE(game.world.WatchScripts(scripts.dir.Path().View()));
    game.world.PlacePlayer(Vec3(0.0f, 0.0f, 16.0f));
    game.Run(game::PlayerControls(), 5);
    // Deaf.
    scripts.Write("enemy.lua", Edited(scripts.enemy.View(), "type.hearing then", "type.hearing - 1000 then").View());
    CHECK(game.world.PollScripts() == 1);
    game::PlayerControls fire;
    fire.fire = true;
    fire.turning = true;
    game.Run(fire, 1);
    game.Run(game::PlayerControls(), 30);
    CHECK_FALSE(game.world.EnemyAware(game.Near(-6.0f, 0.0f)));
    CHECK(game.NoScriptFailed());
}

TEST_CASE("Game: a script that cannot be taken up says why, and no good change is lost with it", "[game][enemy]")
{
    ScriptFolder scripts;
    scripts.WriteAll();
    Watch game;
    REQUIRE(game.Load());
    REQUIRE(game.world.WatchScripts(scripts.dir.Path().View()));
    game.Run(game::PlayerControls(), 5);

    scripts.Write("enemy.lua", Edited(scripts.enemy.View(), "behavior('enemy', {", "behavior('enemy', {{").View());
    CHECK(game.world.PollScripts() == 0);
    CHECK(game.world.ScriptProblem().Length() > 20);

    // One that compiles and fails as it loads, with a good change to the other beside it.
    scripts.Write("fsm.lua", Edited(scripts.fsm.View(), "return fsm", "return fsm  -- changed").View());
    String<HeapAllocator> failing(HeapAllocator::Default(), scripts.enemy.View());
    failing.Append(StringView("\nerror('not this one')\n"));
    scripts.Write("enemy.lua", failing.View());
    CHECK(game.world.PollScripts() == 0);
    CHECK(game.world.ScriptProblem().Length() > 0);
    // Mended, as an editor on another system might write it: both are taken up.
    String<HeapAllocator> mended(HeapAllocator::Default(), StringView("\xEF\xBB\xBF"));
    mended.Append(Edited(scripts.enemy.View(), "require('fsm')", "require(\"fsm\")").View());
    scripts.Write("enemy.lua", mended.View());
    CHECK(game.world.PollScripts() == 2);
    CHECK(game.world.ScriptProblem().Length() == 0);
    game.world.PlacePlayer(Vec3(-6.0f, 0.0f, 6.0f));
    game.Run(game::PlayerControls(), 30);
    CHECK(game.world.EnemyAware(game.Near(-6.0f, 0.0f)));
    CHECK(game.NoScriptFailed());
}
