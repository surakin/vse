// The level's rules: doors that open to whoever comes, crates that are shoved about, the access code, the reactor,
// winning and losing, and a fresh start.
#include "actor_components.h"
#include "bytes/byte_writer.h"
#include "game_watch.h"
#include "navigation/nav_query.h"

#include <catch2/catch_test_macros.hpp>

using namespace vse;

namespace
{

const Vec3 kCard(-35.0f, 0.0f, 0.0f);
const Vec3 kTerminal(0.0f, 0.0f, -29.0f);  // in front of the reactor's console

// The door nearest to (x, z).
u32 DoorAt(const game::GameWorld& world, f32 x, f32 z)
{
    u32 best = 0;
    f32 least = 1.0e9f;
    for (u32 i = 0; i < world.Doors(); ++i)
    {
        const Vec3 at = world.DoorPosition(i);
        const f32 far = (at.x - x) * (at.x - x) + (at.z - z) * (at.z - z);
        if (far < least)
        {
            best = i;
            least = far;
        }
    }
    return best;
}

// The way from `from` to `to` over the navigation mesh, as points; empty when there is none all the way.
Vector<Vec3> Way(const nav::NavMesh& mesh, const Vec3& from, const Vec3& to)
{
    nav::NavMeshQuery query(&mesh, 2048);
    const nav::Filter filter;
    const Vec3 around(1.0f, 1.0f, 1.0f);
    nav::PolyRef start;
    nav::PolyRef end;
    Vec3 start_at;
    Vec3 end_at;
    Vector<Vec3> way;
    Vector<nav::PolyRef> path;
    if (query.FindNearestPoly(from, around, filter, &start, &start_at) != nav::Status::Ok ||
        query.FindNearestPoly(to, around, filter, &end, &end_at) != nav::Status::Ok ||
        query.FindPath(start, end, start_at, end_at, filter, &path, nullptr) != nav::Status::Ok)
    {
        return way;
    }
    Vector<nav::StraightPoint> points;
    if (query.FindStraightPath(start_at, end_at, Span<const nav::PolyRef>(path.Data(), path.Size()), 0, &points) !=
        nav::Status::Ok)
    {
        return way;
    }
    for (const nav::StraightPoint& point : points)
    {
        way.Push(point.pos);
    }
    return way;
}

// Whether the way passes within `reach` of `point`, over the floor.
bool Passes(const Vector<Vec3>& way, const Vec3& point, f32 reach)
{
    for (usize i = 1; i < way.Size(); ++i)
    {
        for (u32 step = 0; step <= 100; ++step)
        {
            const Vec3 at = way[i - 1] + (way[i] - way[i - 1]) * (static_cast<f32>(step) / 100.0f);
            if ((at.x - point.x) * (at.x - point.x) + (at.z - point.z) * (at.z - point.z) < reach * reach)
            {
                return true;
            }
        }
    }
    return false;
}

void Calm(game::GameWorld& world)
{
    for (u32 i = 0; i < world.Enemies(); ++i)
    {
        world.DamageEnemy(i, 1000);
    }
}

// Stands at the terminal in Storage and uses it.
void TakeCard(Watch& game, jobs::Scheduler* scheduler = nullptr)
{
    game.world.PlacePlayer(kCard);
    game.Run(game::PlayerControls(), 1, scheduler);  // the scripts are up
    game::PlayerControls use;
    use.use = true;
    game.Run(use, 1, scheduler);
    game.Run(game::PlayerControls(), 4, scheduler);
}

// Holds the reactor: the code is taken and the terminal there used.
void Start(Watch& game)
{
    TakeCard(game);
    Calm(game.world);
    game.world.PlacePlayer(kTerminal);
    game::PlayerControls use;
    use.use = true;
    game.Run(use, 1);
}

}  // namespace

TEST_CASE("Game: a door opens to whoever comes and shuts behind them", "[game][rules]")
{
    Watch game;
    REQUIRE(game.Load());
    REQUIRE(game.world.Doors() == 4);
    Calm(game.world);
    const u32 door = DoorAt(game.world, 0.0f, 14.0f);
    game.Run(game::PlayerControls(), 2);
    CHECK(game.world.DoorOpenness(door) == 0.0f);
    game::PlayerControls north;
    north.move_z = -1.0f;
    bool opened = false;
    for (u32 i = 0; i < 600 && game.world.PlayerPosition().z > 9.0f; ++i)
    {
        game.Run(north, 1);
        opened = opened || game.world.DoorOpenness(door) == 1.0f;
    }
    CHECK(opened);
    CHECK(game.world.PlayerPosition().z < 12.0f);  // through it
    game.world.PlacePlayer(Vec3(0.0f, 0.0f, 24.0f));
    game.Run(game::PlayerControls(), 90);
    CHECK(game.world.DoorOpenness(door) == 0.0f);
    Vector<game::Cue> cues;
    game.world.TakeCues(&cues);
    u32 opens = 0;
    u32 closes = 0;
    for (const game::Cue& cue : cues)
    {
        opens += cue.kind == game::Cue::Kind::DoorOpen ? 1 : 0;
        closes += cue.kind == game::Cue::Kind::DoorClose ? 1 : 0;
    }
    CHECK(opens == 1);
    CHECK(closes == 1);
}

TEST_CASE("Game: the reactor's door is shut until the access code is taken", "[game][rules]")
{
    Watch game;
    REQUIRE(game.Load());
    Calm(game.world);
    const u32 door = DoorAt(game.world, 0.0f, -14.0f);
    const Vec3 hub(0.0f, 0.0f, -8.0f);
    const Vec3 room(0.0f, 0.0f, -22.0f);
    CHECK(game.world.DoorLocked(door));
    game.world.PlacePlayer(Vec3(0.0f, 0.0f, -12.0f));
    game::PlayerControls north;
    north.move_z = -1.0f;
    game.Run(north, 120);
    CHECK(game.world.DoorOpenness(door) == 0.0f);
    CHECK(game.world.PlayerPosition().z > -14.0f);
    CHECK(Way(game.world.Navigation(), hub, room).Empty());
    const u32 before = game.world.Enemies();
    CHECK(game.world.Phase() == game::LevelPhase::Explore);
    TakeCard(game);
    CHECK(game.world.Phase() == game::LevelPhase::Alarm);
    CHECK(game.Cued(game::Cue::Kind::Alarm));
    CHECK(game.world.Enemies() == before + 2);  // the hub wakes
    CHECK_FALSE(game.world.DoorLocked(door));
    game.world.PlacePlayer(Vec3(0.0f, 0.0f, 24.0f));
    game.Run(game::PlayerControls(), 30);
    CHECK_FALSE(Way(game.world.Navigation(), hub, room).Empty());  // an enemy's route goes through it now
    CHECK(game.NoScriptFailed());
}

TEST_CASE("Game: a shoved crate is walked around where it has come to", "[game][rules]")
{
    Watch game;
    REQUIRE(game.Load());
    Calm(game.world);
    REQUIRE(game.world.Crates() == 10);
    u32 crate = 0;
    for (u32 i = 0; i < game.world.Crates(); ++i)
    {
        if ((game.world.CratePosition(i) - Vec3(6.0f, 0.42f, 5.0f)).Length() < 0.5f)
        {
            crate = i;
        }
    }
    const Vec3 began = game.world.CratePosition(crate);
    REQUIRE((began - Vec3(6.0f, 0.42f, 5.0f)).Length() < 0.5f);
    for (u32 i = 0; i < 90; ++i)
    {
        game.world.PushCrate(crate, Vec3(-4.0f, 0.0f, 0.0f));
        game.Run(game::PlayerControls(), 1);
    }
    game.Run(game::PlayerControls(), 120);
    const Vec3 rests = game.world.CratePosition(crate);
    CHECK(began.x - rests.x > 2.0f);
    CHECK(Abs(rests.y - began.y) < 0.2f);
    // Straight through where it lies would be the short way: the route goes around it, and over where it was.
    const Vec3 west(rests.x - 2.5f, 0.0f, rests.z);
    const Vec3 east(rests.x + 2.5f, 0.0f, rests.z);
    const Vector<Vec3> way = Way(game.world.Navigation(), west, east);
    REQUIRE_FALSE(way.Empty());
    CHECK_FALSE(Passes(way, rests, 0.6f));
    CHECK(Passes(Way(game.world.Navigation(), Vec3(began.x, 0.0f, began.z - 2.5f), Vec3(began.x, 0.0f, began.z + 2.5f)),
                 began, 0.6f));
}

TEST_CASE("Game: walking into a crate shoves it", "[game][rules]")
{
    Watch game;
    REQUIRE(game.Load());
    Calm(game.world);
    u32 crate = 0;
    for (u32 i = 0; i < game.world.Crates(); ++i)
    {
        if ((game.world.CratePosition(i) - Vec3(6.0f, 0.42f, 5.0f)).Length() < 0.5f)
        {
            crate = i;
        }
    }
    const Vec3 began = game.world.CratePosition(crate);
    game.world.PlacePlayer(Vec3(began.x + 2.0f, 0.0f, began.z));
    game::PlayerControls west;
    west.move_x = -1.0f;
    game.Run(west, 120);
    CHECK(began.x - game.world.CratePosition(crate).x > 0.5f);
}

TEST_CASE("Game: the reactor is started, held for half a minute, and the level is won", "[game][rules]")
{
    Watch game;
    REQUIRE(game.Load());
    Calm(game.world);
    TakeCard(game);
    Calm(game.world);
    game::PlayerControls use;
    use.use = true;
    // Not from across the station.
    game.Run(use, 1);
    game.Run(game::PlayerControls(), 3);
    CHECK(game.world.Phase() == game::LevelPhase::Alarm);
    const u32 before = game.world.Enemies();
    game.world.PlacePlayer(kTerminal);
    game.Run(use, 1);
    game.Run(game::PlayerControls(), 3);
    REQUIRE(game.world.Phase() == game::LevelPhase::Holdout);
    CHECK(game.world.SecondsLeft() > 28.0f);
    CHECK(game.Cued(game::Cue::Kind::Reactor));
    u32 most = before;
    for (u32 i = 0; i < 31 * 60 && game.world.Phase() == game::LevelPhase::Holdout; ++i)
    {
        Calm(game.world);
        game.Run(game::PlayerControls(), 1);
        most = game.world.Enemies();
    }
    CHECK(most == before + 7);  // three waves
    CHECK(game.world.Phase() == game::LevelPhase::Won);
    CHECK(game.Cued(game::Cue::Kind::Won));
    const i32 health = game.world.Health();
    game.world.DamagePlayer(5);
    game.Run(game::PlayerControls(), 3);
    CHECK(game.world.Phase() == game::LevelPhase::Won);
    CHECK(game.world.Health() <= health);
    CHECK(game.NoScriptFailed());
}

TEST_CASE("Game: a console stands where the reactor is started", "[game][rules]")
{
    Watch game;
    REQUIRE(game.Load());
    Calm(game.world);
    game.world.PlacePlayer(kTerminal);
    game::PlayerControls north;
    north.move_z = -1.0f;
    game.Run(north, 90);
    CHECK(game.world.PlayerPosition().z > -30.4f);  // it is solid
    bool drawn = false;
    game.world.Entities().Query<ecs::Read<asset::EntityName>>().ForEach(
        [&](ecs::Entity entity, const asset::EntityName& name)
        {
            drawn = drawn || (name.name.View() == StringView("reactor_console") &&
                              game.world.Entities().Has<asset::MeshReference>(entity));
        });
    CHECK(drawn);
}

TEST_CASE("Game: the waves come for the player", "[game][rules]")
{
    Watch game;
    REQUIRE(game.Load());
    Calm(game.world);
    TakeCard(game);
    Calm(game.world);
    game.world.PlacePlayer(kTerminal);
    game::PlayerControls use;
    use.use = true;
    const u32 before = game.world.Enemies();
    game.Run(use, 1);
    game.Run(game::PlayerControls(), 30);
    REQUIRE(game.world.Enemies() > before);
    const f32 far = game.From(before, kTerminal);
    game.Run(game::PlayerControls(), 180);
    CHECK(game.world.EnemyAware(before));
    CHECK(game.From(before, kTerminal) < far - 2.0f);
    CHECK(game.NoScriptFailed());
}

TEST_CASE("Game: a wave follows the player out through the reactor's door", "[game][rules]")
{
    Watch game;
    REQUIRE(game.Load());
    Calm(game.world);
    TakeCard(game);
    Calm(game.world);
    game.world.PlacePlayer(kTerminal);
    game::PlayerControls use;
    use.use = true;
    const u32 wave = game.world.Enemies();
    game.Run(use, 1);
    game.Run(game::PlayerControls(), 30);
    REQUIRE(game.world.Enemies() > wave);
    game.world.PlacePlayer(Vec3(0.0f, 0.0f, -6.0f));
    bool through = false;
    for (u32 i = 0; i < 900 && !through; ++i)
    {
        game.Run(game::PlayerControls(), 1);
        for (u32 e = wave; e < game.world.Enemies(); ++e)
        {
            through = through || game.world.EnemyPosition(e).z > -12.0f;
        }
    }
    CHECK(through);
    CHECK(game.NoScriptFailed());
}

TEST_CASE("Game: the access code is taken from the terminal by using it, and the terminal stays", "[game][rules]")
{
    Watch game;
    REQUIRE(game.Load());
    Calm(game.world);
    game.world.PlacePlayer(kCard);
    game.Run(game::PlayerControls(), 10);
    CHECK(game.world.Phase() == game::LevelPhase::Explore);  // standing there is not enough
    game::PlayerControls use;
    use.use = true;
    game.world.PlacePlayer(kCard + Vec3(6.0f, 0.0f, 0.0f));
    game.Run(use, 1);
    game.Run(game::PlayerControls(), 4);
    CHECK(game.world.Phase() == game::LevelPhase::Explore);  // nor is using nothing
    const u32 shown = game.world.TerminalsShown();
    CHECK(shown == 1);
    TakeCard(game);
    CHECK(game.world.Phase() == game::LevelPhase::Alarm);
    CHECK(game.world.TerminalsShown() == 1);
}

TEST_CASE("Game: a rebuilt tile keeps the floor beside a slanted wall", "[game][rules]")
{
    Watch game;
    REQUIRE(game.Load());
    Calm(game.world);
    // In the airlock's corner, by a wall at 45 degrees.
    const Vec3 corner(-4.2f, 0.0f, 19.8f);
    const Vec3 middle(0.0f, 0.0f, 22.0f);
    game.Run(game::PlayerControls(), 2);
    REQUIRE_FALSE(Way(game.world.Navigation(), middle, corner).Empty());
    nav::NavObstacle obstacle;
    obstacle.radius = 0.3f;
    ecs::LocalTransform at;
    at.position = Vec3d(-2.5, 0.0, 20.5);
    game.world.Entities().Create(at, obstacle);
    game.Run(game::PlayerControls(), 30);  // one tile a tick, behind those the level's own obstacles queued
    const Vector<Vec3> way = Way(game.world.Navigation(), middle, corner);
    REQUIRE_FALSE(way.Empty());
    CHECK((way[way.Size() - 1] - corner).Length() < 0.5f);
    CHECK_FALSE(Passes(way, Vec3(-2.5f, 0.0f, 20.5f), 0.4f));  // the tile was rebuilt
}

TEST_CASE("Game: a wave does not arrive inside the player", "[game][rules]")
{
    Watch game;
    REQUIRE(game.Load());
    Start(game);
    const u32 before = game.world.Enemies() - (game.world.Phase() == game::LevelPhase::Holdout ? 2 : 0);
    const Vec3 place(12.0f, 0.0f, -28.0f);  // where the second of the first wave comes
    game.world.PlacePlayer(place);
    for (u32 i = 0; i < 12 * 60; ++i)
    {
        Calm(game.world);
        game.Run(game::PlayerControls(), 1);
        if (game.world.Enemies() > before + 2)
        {
            break;
        }
    }
    REQUIRE(game.world.Enemies() > before + 2);
    for (u32 i = before + 2; i < game.world.Enemies(); ++i)
    {
        CHECK(game.From(i, game.world.PlayerPosition()) > 0.8f);
    }
}

TEST_CASE("Game: one who falls on the tick the reactor runs has not won", "[game][rules]")
{
    const auto hold = [](Watch& game, u32 strike)
    {
        REQUIRE(game.Load());
        Start(game);
        u32 ticks = 0;
        while (ticks < 40 * 60 && game.world.Phase() != game::LevelPhase::Won &&
               game.world.Phase() != game::LevelPhase::Lost)
        {
            Calm(game.world);
            if (++ticks == strike)
            {
                game.world.DamagePlayer(game::kPlayerHealth);
            }
            game.Run(game::PlayerControls(), 1);
        }
        return ticks;
    };
    Watch first;
    const u32 wins = hold(first, 0);
    REQUIRE(first.world.Phase() == game::LevelPhase::Won);
    Watch second;
    hold(second, wins);  // struck between the tick before and the one that would win
    CHECK(second.world.Phase() == game::LevelPhase::Lost);
}

TEST_CASE("Game: a wave comes for the player however far off they are", "[game][rules]")
{
    Watch game;
    REQUIRE(game.Load());
    Start(game);
    game.world.PlacePlayer(kCard + Vec3(2.0f, 0.0f, 0.0f));
    const u32 wave = game.world.Enemies() - 1;
    game.Run(game::PlayerControls(), 30);
    const f32 far = game.From(wave, game.world.PlayerPosition());
    REQUIRE(far > 45.0f);
    game.Run(game::PlayerControls(), 180);
    CHECK(game.From(wave, game.world.PlayerPosition()) < far - 2.0f);
}

TEST_CASE("Game: without health the level is lost, and a new world starts as the first did", "[game][rules]")
{
    Watch first;
    REQUIRE(first.Load());
    first.Run(game::PlayerControls(), 60);
    const u64 fresh = first.world.StateHash();
    TakeCard(first);
    first.world.DamagePlayer(game::kPlayerHealth);
    first.Run(game::PlayerControls(), 5);
    CHECK(first.world.Phase() == game::LevelPhase::Lost);
    Watch again;
    REQUIRE(again.Load());
    CHECK(again.world.Phase() == game::LevelPhase::Explore);
    again.Run(game::PlayerControls(), 60);
    CHECK(again.world.StateHash() == fresh);
}

TEST_CASE("Game: doors, crates and waves do the same at any thread count", "[game][rules]")
{
    const auto play = [](u32 threads)
    {
        jobs::Scheduler::Config config;
        config.participants = threads;
        config.pin = false;
        jobs::Scheduler scheduler(config);
        Watch game;
        REQUIRE(game.Load());
        TakeCard(game, &scheduler);
        game.Run(game::PlayerControls(), 60, &scheduler);
        game.world.PushCrate(0, Vec3(3.0f, 0.0f, 1.0f));
        game.world.PlacePlayer(kTerminal);
        game::PlayerControls use;
        use.use = true;
        game.Run(use, 1, &scheduler);
        game.Run(game::PlayerControls(), 420, &scheduler);
        CHECK(game.NoScriptFailed());
        CHECK(game.world.Phase() != game::LevelPhase::Explore);
        return game.world.StateHash();
    };
    const u64 one = play(1);
    CHECK(play(4) == one);
    CHECK(play(16) == one);
}

TEST_CASE("Game: a crowd for measuring hunts a player who cannot be hurt", "[game][rules]")
{
    Watch game;
    REQUIRE(game.Load());
    const u32 before = game.world.Enemies();
    const u32 added = game.world.AddCrowd(100);
    CHECK(added > 80);
    CHECK(added <= 100);
    CHECK(game.world.Enemies() == before + added);
    game.Run(game::PlayerControls(), 6 * 60);
    CHECK(game.world.Health() == game::kPlayerHealth);
    CHECK(game.NoScriptFailed());
    // Not a level to be saved.
    bytes::ByteWriter state;
    CHECK_FALSE(game.world.Save(&state));
}
