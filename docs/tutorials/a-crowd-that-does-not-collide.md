# Tutorial: A Crowd That Does Not Collide

**Goal:** Put forty agents on a plaza, give each a goal on the far side, and run the crowd until they arrive without walking through one another.

**You need:** a built tree, and [Making a Level Walkable](making-a-level-walkable.md) for the mesh. Background: [Navigation](../guide/navigation.md).

## The idea

A **crowd** owns the agents of one mesh. Each agent has a goal; the crowd asks the path service for a route, hands it to the agent when it is ready, steers the agent along the route, and then solves *avoidance*: every agent picks a velocity that reaches its goal without a collision with the others' velocities. All agents are solved from the state at the start of the update, in the order of their ids, so the result is the same at any thread count.

An agent is always in one **state**: `Idle` (no goal), `Waiting` (the route is not ready), `Moving`, `Arrived`, `Blocked` (it could not get on) or `Failed` (no route).

## Steps

1. **Make a mesh.** The sample bakes a 40 m square plaza, as in the first tutorial.
2. **Make a crowd.** `nav::Crowd crowd(&mesh, &scheduler, nav::CrowdConfig())` takes the mesh and the job scheduler it runs its stages on. Both must outlive the crowd.
3. **Add agents.** `crowd.AddAgent(params, position, &id)` stands an agent on the mesh near `position`. `CrowdAgentParams` holds the avoidance radius and speed and the follower's arrival radius.
4. **Give goals.** `crowd.SetGoal(id, point)`. A new goal replaces the old one; the route is found over the next updates, within a budget shared by all agents.
5. **Step the crowd.** `crowd.Update(dt)` once per frame, from the thread that owns the scheduler. The mesh must not change during the call.
6. **Read the agents.** `crowd.Get(id, &view)` gives the state, the position, the velocity and the goal; draw or count from that.

## Complete code

```cpp compile run standalone
#include "containers/vector.h"
#include "jobs/scheduler.h"
#include "lang/scalar.h"
#include "log/output.h"
#include "navigation/nav_crowd.h"
#include "navigation/nav_mesh.h"

using namespace vse;
using namespace vse::nav;

int main() {
    // Step 1: a 40 m square plaza, baked.
    AgentType agent;
    agent.radius = 0.25f;
    agent.height = 1.0f;
    agent.max_climb = 0.4f;
    TriangleSet level;
    level.Add(Vec3(0, 1, 0), Vec3(0, 1, 40), Vec3(40, 1, 40), kAreaGround, 0, 0);
    level.Add(Vec3(0, 1, 0), Vec3(40, 1, 40), Vec3(40, 1, 0), kAreaGround, 0, 1);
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

    // Step 2: a crowd on two threads.
    jobs::Scheduler::Config threads;
    threads.participants = 2;
    threads.pin = false;
    jobs::Scheduler scheduler(threads);
    Crowd crowd(&mesh, &scheduler, CrowdConfig());

    // Steps 3 and 4: twenty agents on the left and twenty on the right, each sent to the mirrored place.
    CrowdAgentParams params;
    params.avoid.radius = 0.3f;
    params.avoid.max_speed = 3.0f;
    params.follower.max_speed = 3.0f;
    params.follower.arrive_radius = 0.3f;
    Vector<u32> ids;
    for (u32 i = 0; i < 40; ++i) {
        const bool left = i % 2 == 0;
        const f32 row = 10.0f + static_cast<f32>(i / 2) * 1.0f;
        u32 id = 0;
        if (crowd.AddAgent(params, Vec3(left ? 4.0f : 36.0f, 1, row), &id) != Status::Ok ||
            crowd.SetGoal(id, Vec3(left ? 36.0f : 4.0f, 1, 50.0f - row)) != Status::Ok) {
            return 1;
        }
        ids.Push(id);
    }

    // Step 5: thirty frames a second for up to a minute, until nobody is still moving.
    f32 closest = 100.0f;
    for (u32 step = 0; step < 30 * 60; ++step) {
        if (crowd.Update(1.0f / 30.0f) != Status::Ok) {
            return 1;
        }
        u32 moving = 0;
        for (u32 a = 0; a < ids.Size(); ++a) {
            CrowdAgentView view;
            crowd.Get(ids[a], &view);  // Step 6
            moving += view.state == CrowdState::Moving || view.state == CrowdState::Waiting ? 1u : 0u;
            for (u32 b = a + 1; b < ids.Size(); ++b) {
                CrowdAgentView other;
                crowd.Get(ids[b], &other);
                const f32 dx = view.position.x - other.position.x;
                const f32 dz = view.position.z - other.position.z;
                const f32 d = Sqrt(dx * dx + dz * dz);
                closest = d < closest ? d : closest;
            }
        }
        if (moving == 0) {
            break;
        }
    }
    u32 arrived = 0;
    for (u32 a = 0; a < ids.Size(); ++a) {
        CrowdAgentView view;
        crowd.Get(ids[a], &view);
        arrived += view.state == CrowdState::Arrived ? 1u : 0u;
    }
    out::Print("%u of 40 arrived; the closest two came within %.2f m\n", arrived, static_cast<double>(closest));
    return arrived >= 36 && closest > 0.4f ? 0 : 1;
}
```

Two agents of radius 0.3 m touch at a distance of 0.6 m; the avoidance keeps the closest pair near that, never through it. A few agents may end `Blocked` in the crush at the middle: they stood still too long, and the crowd reports it instead of pushing them through a neighbour.

## Where next

- Change `CrowdAgentParams` to make the agents bigger or slower, or give them different goals mid-walk with another `SetGoal`.
- [Doors and Moving Crates](doors-and-moving-crates.md): a mesh that changes under the crowd.
- [Navigation](../guide/navigation.md) is the reference, with the determinism rules.
