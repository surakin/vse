// The navigation demonstration level: the same state at any thread count, the level's features at work (a jump link
// in the mesh, the door and the crate rebuilding tiles, a crowd that arrives), and water that costs more than ground.
#include <catch2/catch_test_macros.hpp>

#include "nav_demo_world.h"
#include "navigation/nav_query.h"

using namespace vse;
using namespace vse::nav;

namespace
{

u64 DemoHash(usize threads, u32 frames)
{
    nav_demo::DemoWorld world(threads, 200);
    for (u32 f = 0; f < frames; ++f)
    {
        world.Step();
    }
    return world.Hash();
}

}  // namespace

TEST_CASE("NavDemo: the same hash at 1, 2, 4 and 16 threads", "[nav][demo]")
{
    const u64 one = DemoHash(1, 400);
    CHECK(one == 0x8bf2429c967770e7ull);  // the same in the debug and the release builds
    CHECK(DemoHash(2, 400) == one);
    CHECK(DemoHash(4, 400) == one);
    CHECK(DemoHash(16, 400) == one);
}

TEST_CASE("NavDemo: the crowd crosses the plaza and the level's features work", "[nav][demo]")
{
    nav_demo::DemoWorld world(2, 200);
    CHECK(world.TileCount() > 50);
    const u32 start_revision = world.Mesh().Revision();
    for (u32 f = 0; f < 320; ++f)
    {
        world.Step();
    }
    // The door shut at frame 300: its tiles were rebuilt.
    CHECK(world.Mesh().Revision() != start_revision);
    CHECK(world.AgentCount() == 208);
    CHECK(world.CountState(CrowdState::Arrived) >= 190);
    CHECK(world.CountState(CrowdState::Failed) == 0);
    Vector<u32> links;
    world.Mesh().OffMeshLinkIds(&links);
    CHECK(links.Size() == 1);
}

TEST_CASE("NavDemo: water costs more than ground in a path", "[nav][demo]")
{
    nav_demo::DemoWorld world(1, 0);
    NavMeshQuery query(&world.Mesh(), 8192);
    Filter ground;
    Filter wet;
    REQUIRE(wet.SetAreaCost(kAreaWater, 10.0f) == Status::Ok);
    PolyRef a, b;
    Vec3 pa, pb;
    REQUIRE(world.Mesh().FindNearestPoly(Vec3(8, 1, 22), Vec3(0.5f, 2, 0.5f), ground, &a, &pa) == Status::Ok);
    REQUIRE(world.Mesh().FindNearestPoly(Vec3(8, 1, 38), Vec3(0.5f, 2, 0.5f), ground, &b, &pb) == Status::Ok);
    Vector<PolyRef> path;
    f32 cost_ground = 0;
    f32 cost_wet = 0;
    REQUIRE(query.FindPath(a, b, pa, pb, ground, &path, &cost_ground) == Status::Ok);
    REQUIRE(query.FindPath(a, b, pa, pb, wet, &path, &cost_wet) == Status::Ok);
    CHECK(cost_wet > cost_ground);
}
