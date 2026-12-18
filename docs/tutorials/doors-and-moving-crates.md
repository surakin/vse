# Tutorial: Doors and Moving Crates

**Goal:** Send an agent across a gap by a jump link, then drop a crate in its way and watch the mesh and the agent's route change.

**You need:** a built tree, [Making a Level Walkable](making-a-level-walkable.md) and [A Crowd That Does Not Collide](a-crowd-that-does-not-collide.md). Background: [Navigation](../guide/navigation.md).

## The idea

Two things make a mesh stop matching the world:

- **A place the surface does not join, or joins only sometimes.** A gap, a ladder, a drop or a door is no plain polygon edge. An **off-mesh link** joins two points by hand: a start, an end, a radius and whether it works both ways. A query finds a route over it like over any polygon edge, and a crowd agent walks to the start and crosses. A link can be switched off, and then no route uses it: that is a locked door.
- **A thing that moves in.** A crate, a car or a shut gate takes ground away. A **tile cache** holds the level's triangles and the obstacles; adding an obstacle marks the tiles it touches, and `Update` rebakes a few of them per frame. The new tile replaces the old, and every `PolyRef` into the old one goes stale.

The level here is two rooms joined by two corridors. The short corridor has a 4 m gap in it that a door link bridges; the long way round has none.

## Steps

1. **Bake the rooms** and the corridors, the short one in two pieces.
2. **Add the door.** `mesh.AddOffMeshLink(agent, link, &id)` with the start at the end of one piece and the end at the start of the other. `SetOffMeshLinkEnabled(id, false)` locks it, `true` opens it again.
3. **Make a tile cache.** `TileCache cache(&mesh, &grid, &level, &bins, agent, volumes, config, &scheduler)`. It keeps the level's triangles to rebake from, so they must outlive it.
4. **Add an obstacle.** `cache.AddBox(box, &id)` returns at once; `cache.Pending()` says how many tiles still wait, and `cache.Update()` rebakes `rebuilds_per_frame` of them. A game calls it once a frame; here the walk waits until nothing is pending.
5. **Remove it.** `cache.RemoveObstacle(id)`, and the ground comes back after the next rebakes.

## Complete code

```cpp compile run standalone
#include "containers/vector.h"
#include "jobs/scheduler.h"
#include "lang/scalar.h"
#include "log/output.h"
#include "navigation/nav_cache.h"
#include "navigation/nav_crowd.h"
#include "navigation/nav_mesh.h"

using namespace vse;
using namespace vse::nav;

static void AddFloor(TriangleSet* set, f32 x0, f32 z0, f32 x1, f32 z1) {
    const u32 n = set->Count();
    set->Add(Vec3(x0, 1, z0), Vec3(x0, 1, z1), Vec3(x1, 1, z1), kAreaGround, 0, n);
    set->Add(Vec3(x0, 1, z0), Vec3(x1, 1, z1), Vec3(x1, 1, z0), kAreaGround, 0, n + 1);
}

// Walks one agent from the west room to the east room and returns the greatest z it reached on the way:
// under 6 for the short corridor (z 2..5), over 12 for the long one (z 15..18).
static f32 Walk(NavMesh* mesh, jobs::Scheduler* scheduler, bool* arrived) {
    CrowdConfig config;
    config.path.max_nodes = 8192;
    config.path.search_budget = 20000;
    Crowd crowd(mesh, scheduler, config);
    CrowdAgentParams params;
    params.follower.arrive_radius = 0.3f;
    u32 id = 0;
    *arrived = false;
    if (crowd.AddAgent(params, Vec3(5, 1, 3.5f), &id) != Status::Ok || crowd.SetGoal(id, Vec3(35, 1, 3.5f)) != Status::Ok) {
        return -1;
    }
    f32 highest = 0.0f;
    for (u32 step = 0; step < 30 * 40; ++step) {
        crowd.Update(1.0f / 30.0f);
        CrowdAgentView view;
        crowd.Get(id, &view);
        highest = view.position.z > highest ? view.position.z : highest;
        if (view.state == CrowdState::Arrived || view.state == CrowdState::Blocked) {
            *arrived = view.state == CrowdState::Arrived;
            break;
        }
    }
    return highest;
}

int main() {
    AgentType agent;
    agent.radius = 0.25f;
    agent.height = 1.0f;
    agent.max_climb = 0.4f;

    // Step 1: two rooms, the short corridor in two pieces with a gap at x 18..22, the long corridor whole.
    TriangleSet level;
    AddFloor(&level, 0, 0, 10, 20);
    AddFloor(&level, 30, 0, 40, 20);
    AddFloor(&level, 10, 2, 18, 5);
    AddFloor(&level, 22, 2, 30, 5);
    AddFloor(&level, 10, 15, 30, 18);
    TileGridDesc desc;
    desc.cell_size = 0.25f;
    desc.cell_height = 0.1f;
    desc.tile_cells = 32;
    desc.border_cells = 4;
    TileGrid grid;
    TileBins bins;
    NavMesh mesh;
    if (TileGrid::Create(Aabb::FromMinMax(Vec3(0, 0, 0), Vec3(40, 6, 40)), desc, &grid) != Status::Ok ||
        BinTriangles(grid, level, nullptr, &bins) != Status::Ok ||
        mesh.Init(grid, Span<const AgentType>(&agent, 1)) != Status::Ok) {
        return 1;
    }
    for (u32 i = 0; i < grid.TileCount(); ++i) {
        TileMesh tile;
        if (BakeTileMesh(grid, grid.CoordOf(i), level, bins.Triangles(i), agent, Span<const AreaVolume>(), BakeOptions(), &tile) != Status::Ok ||
            mesh.AddTile(0, tile, nullptr) != Status::Ok) {
            return 1;
        }
    }

    // Step 2: the door across the gap.
    OffMeshLink door;
    door.start = Vec3(17.5f, 1, 3.5f);
    door.end = Vec3(22.5f, 1, 3.5f);
    door.radius = 0.6f;
    door.two_way = true;
    door.user_id = 1;
    u32 door_id = 0;
    if (mesh.AddOffMeshLink(0, door, &door_id) != Status::Ok) {
        return 1;
    }

    jobs::Scheduler::Config threads;
    threads.participants = 2;
    threads.pin = false;
    jobs::Scheduler scheduler(threads);
    TileCacheConfig cache_config;
    cache_config.rebuilds_per_frame = 2;
    TileCache cache(&mesh, &grid, &level, &bins, agent, Span<const AreaVolume>(), cache_config, &scheduler);  // step 3

    bool arrived = false;
    const f32 open = Walk(&mesh, &scheduler, &arrived);
    out::Print("door open: arrived %d, highest z %.1f\n", arrived ? 1 : 0, static_cast<double>(open));
    if (!arrived || open > 6.0f) {
        return 1;
    }

    // The door is locked: the agent takes the long way.
    mesh.SetOffMeshLinkEnabled(door_id, false);
    const f32 locked = Walk(&mesh, &scheduler, &arrived);
    out::Print("door locked: arrived %d, highest z %.1f\n", arrived ? 1 : 0, static_cast<double>(locked));
    if (!arrived || locked < 12.0f) {
        return 1;
    }
    mesh.SetOffMeshLinkEnabled(door_id, true);

    // Step 4: a crate in the short corridor's west piece, with the door open. The agent goes round by the long corridor.
    u32 crate = 0;
    if (cache.AddBox(Aabb::FromMinMax(Vec3(12, 0, 0), Vec3(16, 3, 8)), &crate) != Status::Ok) {
        return 1;
    }
    out::Print("%u tiles wait for a rebake\n", static_cast<u32>(cache.Pending()));
    while (cache.Pending() > 0) {
        cache.Update();
    }
    const f32 blocked = Walk(&mesh, &scheduler, &arrived);
    out::Print("crate: arrived %d, highest z %.1f\n", arrived ? 1 : 0, static_cast<double>(blocked));
    if (!arrived || blocked < 12.0f) {
        return 1;
    }

    // Step 5: take the crate away and the short way is back.
    cache.RemoveObstacle(crate);
    while (cache.Pending() > 0) {
        cache.Update();
    }
    const f32 clear = Walk(&mesh, &scheduler, &arrived);
    out::Print("crate gone: arrived %d, highest z %.1f\n", arrived ? 1 : 0, static_cast<double>(clear));
    return arrived && clear < 6.0f ? 0 : 1;
}
```

Each `Walk` makes a new crowd, so it starts from the mesh as it is. A crowd that is already walking when a tile changes keeps going: an agent whose route went stale asks the path service for a new one.

## Where next

- A door a script locks is `SetOffMeshLinkEnabled`; a door that is a solid thing in the world (it shuts the gap, and everything else walks round it) is an obstacle.
- A level bigger than memory loads and drops tiles through the streaming interface; see the guide's section on it.
- [Navigation](../guide/navigation.md) is the reference.
