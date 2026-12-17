// Local avoidance: pairs, crossings, walls, parameter checks and the same result at any thread count.
#include <catch2/catch_test_macros.hpp>

#include "containers/vector.h"
#include "cstr/mem_ops.h"
#include "jobs/scheduler.h"
#include "lang/scalar.h"
#include "navigation/nav_avoid.h"
#include "navigation/nav_math.h"
#include "path_world.h"

using namespace vse;
using namespace vse::nav;

namespace
{

constexpr f32 kAvStep = 1.0f / 30.0f;

struct AvActor
{
    u32 id = 0;
    Vec3 pos;
    Vec3 vel = Vec3(0, 0, 0);
    Vec3 goal;
};

f32 AvDist(const Vec3& a, const Vec3& b)
{
    return Sqrt(DistanceSquaredXZ(a, b));
}

// Walks every actor toward its goal at `speed` with avoidance; returns the deepest overlap seen (positive metres).
struct AvRun
{
    f32 deepest = 0.0f;
    u32 arrived = 0;
};

AvRun AvSimulate(AvoidanceWorld& world, Vector<AvActor>& actors, f32 speed, u32 steps, f32 radius)
{
    AvRun run;
    for (u32 s = 0; s < steps; ++s)
    {
        for (AvActor& a : actors)
        {
            Vec3 to(a.goal.x - a.pos.x, 0.0f, a.goal.z - a.pos.z);
            const f32 d = Sqrt(to.x * to.x + to.z * to.z);
            const Vec3 pref = d > 0.05f ? Vec3(to.x / d * speed, 0, to.z / d * speed) : Vec3(0, 0, 0);
            REQUIRE(world.SetState(a.id, a.pos, a.vel, pref) == Status::Ok);
        }
        REQUIRE(world.Solve(kAvStep) == Status::Ok);
        for (AvActor& a : actors)
        {
            a.vel = world.Velocity(a.id);
            a.pos = Vec3(a.pos.x + a.vel.x * kAvStep, a.pos.y, a.pos.z + a.vel.z * kAvStep);
        }
        for (usize i = 0; i < actors.Size(); ++i)
        {
            for (usize j = i + 1; j < actors.Size(); ++j)
            {
                const f32 overlap = 2.0f * radius - AvDist(actors[i].pos, actors[j].pos);
                run.deepest = overlap > run.deepest ? overlap : run.deepest;
            }
        }
    }
    for (const AvActor& a : actors)
    {
        run.arrived += AvDist(a.pos, a.goal) < 0.3f ? 1u : 0u;
    }
    return run;
}

AvoidanceParams AvParams()
{
    AvoidanceParams p;
    p.radius = 0.3f;
    p.max_speed = 2.0f;
    return p;
}

void AvAdd(AvoidanceWorld& world, Vector<AvActor>& actors, const Vec3& from, const Vec3& goal)
{
    AvActor a;
    a.pos = from;
    a.goal = goal;
    REQUIRE(world.Add(AvParams(), from, &a.id) == Status::Ok);
    actors.Push(a);
}

u64 AvHash(u64 h, f32 v)
{
    u32 bits = 0;
    MemCopy(&bits, &v, 4);
    return (h ^ bits) * 1099511628211ull;
}

}  // namespace

TEST_CASE("NavAvoid: a head-on pair passes without touching", "[nav][avoid]")
{
    AvoidanceWorld world;
    Vector<AvActor> actors;
    AvAdd(world, actors, Vec3(0, 1, 0), Vec3(10, 1, 0.0f));
    AvAdd(world, actors, Vec3(10, 1, 0), Vec3(0, 1, 0.0f));
    const AvRun run = AvSimulate(world, actors, 1.5f, 30 * 14, 0.3f);
    CHECK(run.deepest < 0.05f);
    CHECK(run.arrived == 2);
}

TEST_CASE("NavAvoid: four agents cross in a plus shape", "[nav][avoid]")
{
    AvoidanceWorld world;
    Vector<AvActor> actors;
    AvAdd(world, actors, Vec3(-6, 1, 0), Vec3(6, 1, 0));
    AvAdd(world, actors, Vec3(6, 1, 0), Vec3(-6, 1, 0));
    AvAdd(world, actors, Vec3(0, 1, -6), Vec3(0, 1, 6));
    AvAdd(world, actors, Vec3(0, 1, 6), Vec3(0, 1, -6));
    const AvRun run = AvSimulate(world, actors, 1.5f, 30 * 16, 0.3f);
    CHECK(run.deepest < 0.05f);
    CHECK(run.arrived == 4);
}

TEST_CASE("NavAvoid: two agents swap places in a corridor, and the walls hold", "[nav][avoid]")
{
    PathWorld w;
    w.Quad(0, 0, 24, 3, 1.0f);
    w.Bake(24.0f);
    NavMeshQuery query(&w.mesh, 256);
    Filter filter;
    AvoidanceWorld world;
    Vector<AvActor> actors;
    AvAdd(world, actors, Vec3(2, 1, 1.5f), Vec3(22, 1, 1.5f));
    AvAdd(world, actors, Vec3(22, 1, 1.5f), Vec3(2, 1, 1.5f));
    f32 lowest = 100.0f;
    f32 highest = -100.0f;
    f32 deepest = 0.0f;
    u32 refresh = 0;
    for (u32 s = 0; s < 30 * 30; ++s)
    {
        for (AvActor& a : actors)
        {
            if (s % 15 == 0)
            {
                REQUIRE(world.SetState(a.id, a.pos, a.vel, Vec3(0, 0, 0)) == Status::Ok);
                REQUIRE(world.RefreshWalls(a.id, query, filter) == Status::Ok);
                ++refresh;
            }
            const f32 dir = a.goal.x > a.pos.x ? 1.0f : -1.0f;
            const f32 left = Abs(a.goal.x - a.pos.x);
            REQUIRE(world.SetState(a.id, a.pos, a.vel, Vec3(left > 0.1f ? dir * 1.5f : 0.0f, 0, 0)) == Status::Ok);
        }
        REQUIRE(world.Solve(kAvStep) == Status::Ok);
        for (AvActor& a : actors)
        {
            a.vel = world.Velocity(a.id);
            a.pos = Vec3(a.pos.x + a.vel.x * kAvStep, a.pos.y, a.pos.z + a.vel.z * kAvStep);
            lowest = a.pos.z < lowest ? a.pos.z : lowest;
            highest = a.pos.z > highest ? a.pos.z : highest;
        }
        const f32 overlap = 0.6f - AvDist(actors[0].pos, actors[1].pos);
        deepest = overlap > deepest ? overlap : deepest;
    }
    CHECK(refresh > 2);
    CHECK(deepest < 0.05f);
    CHECK(lowest > 0.2f);  // the baked border is a quarter of a metre in from the wall
    CHECK(highest < 2.8f);
    CHECK(AvDist(actors[0].pos, actors[0].goal) < 0.5f);
    CHECK(AvDist(actors[1].pos, actors[1].goal) < 0.5f);
}

TEST_CASE("NavAvoid: an agent pressed into a dead end stays on the mesh", "[nav][avoid]")
{
    PathWorld w;
    w.Quad(0, 0, 10, 10, 1.0f);
    w.Bake(10.0f);
    NavMeshQuery query(&w.mesh, 256);
    Filter filter;
    AvoidanceWorld world;
    u32 id = 0;
    REQUIRE(world.Add(AvParams(), Vec3(1, 1, 5), &id) == Status::Ok);
    Vec3 pos(1, 1, 5);
    Vec3 vel(0, 0, 0);
    f32 least = 100.0f;
    for (u32 s = 0; s < 30 * 10; ++s)
    {
        REQUIRE(world.SetState(id, pos, vel, Vec3(-2.0f, 0, 0)) == Status::Ok);  // always into the wall
        if (s % 5 == 0)
        {
            REQUIRE(world.RefreshWalls(id, query, filter) == Status::Ok);
        }
        REQUIRE(world.Solve(kAvStep) == Status::Ok);
        vel = world.Velocity(id);
        pos = Vec3(pos.x + vel.x * kAvStep, pos.y, pos.z + vel.z * kAvStep);
        least = pos.x < least ? pos.x : least;
    }
    CHECK(least > 0.2f);
    CHECK(Sqrt(vel.x * vel.x + vel.z * vel.z) < 0.3f);  // it stands against the wall
}

TEST_CASE("NavAvoid: the result is the same at 1 and 16 threads and across runs", "[nav][avoid]")
{
    u64 hashes[4] = {};
    const usize threads[4] = {1, 16, 4, 1};
    for (u32 run = 0; run < 4; ++run)
    {
        jobs::Scheduler::Config config;
        config.participants = threads[run];
        config.pin = false;
        jobs::Scheduler scheduler(config);
        AvoidanceWorld world(&scheduler);
        Vector<AvActor> actors;
        u32 seed = 12345;
        const auto next = [&seed]()
        {
            seed = seed * 1664525u + 1013904223u;
            return static_cast<f32>((seed >> 8) & 0xFFFFu) / 65535.0f;
        };
        for (u32 i = 0; i < 80; ++i)
        {
            AvAdd(world, actors, Vec3(next() * 20.0f, 1, next() * 20.0f), Vec3(next() * 20.0f, 1, next() * 20.0f));
        }
        u64 h = 1469598103934665603ull;
        for (u32 s = 0; s < 120; ++s)
        {
            AvSimulate(world, actors, 1.5f, 1, 0.3f);
        }
        for (const AvActor& a : actors)
        {
            h = AvHash(AvHash(h, a.pos.x), a.pos.z);
        }
        hashes[run] = h;
    }
    CHECK(hashes[0] == hashes[1]);
    CHECK(hashes[0] == hashes[2]);
    CHECK(hashes[0] == hashes[3]);
}

TEST_CASE("NavAvoid: parameters, neighbours and refusals", "[nav][avoid]")
{
    AvoidanceParams p;
    CHECK(Validate(p) == Status::Ok);
    p.radius = 0.0f;
    CHECK(Validate(p) == Status::InvalidParam);
    p = AvoidanceParams();
    p.max_neighbors = 0;
    CHECK(Validate(p) == Status::InvalidParam);
    p = AvoidanceParams();
    p.separation_weight = 2.0f;
    CHECK(Validate(p) == Status::InvalidParam);
    p = AvoidanceParams();
    p.time_horizon = NAN;
    CHECK(Validate(p) == Status::InvalidParam);

    Vec3 out;
    const AvoidanceParams ok;
    CHECK(ComputeAvoidance(Vec3(0, 0, 0), Vec3(0, 0, 0), Vec3(1, 0, 0), ok, Span<const AvoidNeighbor>(),
                           Span<const WallSegment>(), 0.0f, &out) == Status::InvalidParam);
    CHECK(ComputeAvoidance(Vec3(NAN, 0, 0), Vec3(0, 0, 0), Vec3(1, 0, 0), ok, Span<const AvoidNeighbor>(),
                           Span<const WallSegment>(), kAvStep, &out) == Status::InvalidParam);
    // Alone: the preferred velocity, capped at the maximum speed.
    REQUIRE(ComputeAvoidance(Vec3(0, 0, 0), Vec3(0, 0, 0), Vec3(1, 0, 0), ok, Span<const AvoidNeighbor>(),
                             Span<const WallSegment>(), kAvStep, &out) == Status::Ok);
    CHECK(out.x == 1.0f);
    REQUIRE(ComputeAvoidance(Vec3(0, 0, 0), Vec3(0, 0, 0), Vec3(50, 0, 0), ok, Span<const AvoidNeighbor>(),
                             Span<const WallSegment>(), kAvStep, &out) == Status::Ok);
    CHECK(Abs(out.x - ok.max_speed) < 1.0e-4f);
    // The order the neighbours are given in does not matter.
    AvoidNeighbor a;
    a.id = 1;
    a.pos = Vec3(1.2f, 0, 0.1f);
    a.vel = Vec3(-1, 0, 0);
    AvoidNeighbor b;
    b.id = 2;
    b.pos = Vec3(1.2f, 0, -0.1f);
    b.vel = Vec3(-1, 0, 0);
    const AvoidNeighbor ab[2] = {a, b};
    const AvoidNeighbor ba[2] = {b, a};
    Vec3 o1;
    Vec3 o2;
    REQUIRE(ComputeAvoidance(Vec3(0, 0, 0), Vec3(1, 0, 0), Vec3(1, 0, 0), ok, Span<const AvoidNeighbor>(ab, 2),
                             Span<const WallSegment>(), kAvStep, &o1) == Status::Ok);
    REQUIRE(ComputeAvoidance(Vec3(0, 0, 0), Vec3(1, 0, 0), Vec3(1, 0, 0), ok, Span<const AvoidNeighbor>(ba, 2),
                             Span<const WallSegment>(), kAvStep, &o2) == Status::Ok);
    CHECK(o1.x == o2.x);
    CHECK(o1.z == o2.z);
    CHECK(o1.x < 1.0f);  // it gives way
    // The world refuses what it cannot hold.
    AvoidanceWorld world;
    u32 id = 0;
    CHECK(world.Add(p, Vec3(0, 0, 0), &id) == Status::InvalidParam);
    REQUIRE(world.Add(ok, Vec3(0, 0, 0), &id) == Status::Ok);
    CHECK(id == 1);
    CHECK(world.SetState(9, Vec3(0, 0, 0), Vec3(0, 0, 0), Vec3(0, 0, 0)) == Status::NotFound);
    CHECK(world.SetState(id, Vec3(NAN, 0, 0), Vec3(0, 0, 0), Vec3(0, 0, 0)) == Status::InvalidParam);
    CHECK(world.Solve(0.0f) == Status::InvalidParam);
    REQUIRE(world.Remove(id) == Status::Ok);
    CHECK(world.Remove(id) == Status::NotFound);
    CHECK(world.Count() == 0);
}

TEST_CASE("NavAvoid: a crowd of thousands in range of each other is solved from the nearest few", "[nav][avoid]")
{
    AvoidanceWorld world;
    AvoidanceParams p = AvParams();
    p.neighbor_dist = 100.0f;
    p.max_neighbors = 4;
    u32 first = 0;
    for (u32 i = 0; i < 4200; ++i)
    {
        u32 id = 0;
        REQUIRE(world.Add(p, Vec3(static_cast<f32>(i % 70), 1, static_cast<f32>(i / 70)), &id) == Status::Ok);
        first = first == 0 ? id : first;
        REQUIRE(world.SetState(id, Vec3(static_cast<f32>(i % 70), 1, static_cast<f32>(i / 70)), Vec3(0, 0, 0),
                               Vec3(0, 0, 0.1f)) == Status::Ok);
    }
    REQUIRE(world.Solve(kAvStep) == Status::Ok);
    // A metre apart and slow they do not need to give way: each keeps its wish (a refusal would have frozen them).
    CHECK(world.Velocity(first + 35).z > 0.08f);
    CHECK(world.Velocity(first + 4199).z > 0.08f);
}

TEST_CASE("NavAvoid: walls of a mesh keep the old ones when a refresh fails, and border stretches are all found",
          "[nav][avoid]")
{
    PathWorld w;
    w.Quad(0, 0, 10, 10, 1.0f);
    w.Bake(10.0f);
    NavMeshQuery query(&w.mesh, 256);
    Filter filter;
    AvoidanceWorld world;
    u32 id = 0;
    REQUIRE(world.Add(AvParams(), Vec3(1, 1, 5), &id) == Status::Ok);
    REQUIRE(world.SetState(id, Vec3(1, 1, 5), Vec3(0, 0, 0), Vec3(-2.0f, 0, 0)) == Status::Ok);
    REQUIRE(world.RefreshWalls(id, query, filter) == Status::Ok);
    REQUIRE(world.Solve(kAvStep) == Status::Ok);
    const f32 held = world.Velocity(id).x;
    // The agent is moved off the mesh: the refresh fails and the walls from before stay in force.
    REQUIRE(world.SetState(id, Vec3(1, 1, 5), Vec3(0, 0, 0), Vec3(-2.0f, 0, 0)) == Status::Ok);
    Filter other;
    other.agent_type = 3;
    CHECK(world.RefreshWalls(id, query, other) != Status::Ok);
    REQUIRE(world.Solve(kAvStep) == Status::Ok);
    CHECK(world.Velocity(id).x == held);
    // The border near a corner of the quad comes in segments of both walls.
    Vector<WallSegment> walls;
    REQUIRE(query.FindWallSegments(w.NearestRef(1, 1), Vec3(1, 1, 1), 2.0f, filter, &walls) == Status::Ok);
    bool along_x = false;
    bool along_z = false;
    for (const WallSegment& s : walls)
    {
        along_x = along_x || Abs(s.a.z - s.b.z) < 1.0e-3f;
        along_z = along_z || Abs(s.a.x - s.b.x) < 1.0e-3f;
    }
    CHECK(along_x);
    CHECK(along_z);
}

TEST_CASE("NavAvoid: an agent beyond a border is let back at its full speed", "[nav][avoid]")
{
    // The walkable side is the right of a to b: for a to b running toward -z that is -x.
    WallSegment w;
    w.a = Vec3(0, 1, 0);
    w.b = Vec3(0, 1, -4);
    const AvoidanceParams ok;
    Vec3 out;
    REQUIRE(ComputeAvoidance(Vec3(0.3f, 1, -2), Vec3(0, 0, 0), Vec3(-2.0f, 0, 0), ok, Span<const AvoidNeighbor>(),
                             Span<const WallSegment>(&w, 1), kAvStep, &out) == Status::Ok);
    CHECK(out.x < -1.9f);  // onto the walkable side: not held by the wall it has crossed
    // On the walkable side the border still holds it back.
    REQUIRE(ComputeAvoidance(Vec3(-0.3f, 1, -2), Vec3(0, 0, 0), Vec3(2.0f, 0, 0), ok, Span<const AvoidNeighbor>(),
                             Span<const WallSegment>(&w, 1), kAvStep, &out) == Status::Ok);
    CHECK(out.x < 1.3f);
}
