# Tutorial: Making a Level Walkable

**Goal:** Turn a level's triangles into a navigation mesh, load it, and find a path from one room to another through a doorway.

**You need:** a built tree. Background: [Navigation](../guide/navigation.md).

## The idea

Agents do not walk on the level's triangles. A level is **baked** once into a *navigation mesh*: a set of convex *polygons* that cover the ground an agent of a given size can stand on, joined edge to edge. A path is then a short chain of polygons, and the *straight path* is the corner points of that chain pulled tight. The bake is offline work (the asset minter does it for a shipped level); this tutorial bakes in memory to show every step.

## Steps

1. **Describe the agent.** `nav::AgentType` has a radius, a height and the tallest step it can climb. Walls and ledges closer than the radius are cut away from the mesh.
2. **Collect the level's triangles.** A `nav::TriangleSet` takes triangles with an *area* (`kAreaGround`, water, road...). Here the floor is one quad, and a wall with a doorway is five boxes' worth of triangles; the sample only adds the floor and two wall blocks.
3. **Make a tile grid.** `nav::TileGrid` cuts the level into square tiles that are baked and loaded separately. `nav::BinTriangles` sorts the triangles into the tiles they touch.
4. **Bake each tile.** `nav::BakeTileMesh` makes a `TileMesh` from one tile's triangles; `NavMesh::AddTile` loads it. The baker uses only `+ - * /` and integers, so the same level gives the same bytes on every machine.
5. **Find the start and the goal.** `NavMesh::FindNearestPoly` snaps a point to a polygon and returns a generational `PolyRef`. A reference goes stale when its tile is replaced; the calls return `Stale` instead of reading freed memory.
6. **Find a path.** `NavMeshQuery::FindPath` fills a list of polygons. `FindStraightPath` pulls the corridor tight into the corner points an agent walks through.

## Complete code

```cpp compile run standalone
#include "containers/vector.h"
#include "log/output.h"
#include "navigation/nav_mesh.h"
#include "navigation/nav_query.h"

using namespace vse;
using namespace vse::nav;

// A box from the floor (y = 1) up to y = 3: a wall, as triangles.
static void AddWall(TriangleSet* set, f32 x0, f32 z0, f32 x1, f32 z1) {
    const Vec3 a(x0, 1, z0), b(x1, 1, z0), c(x1, 1, z1), d(x0, 1, z1);
    const Vec3 e(x0, 3, z0), f(x1, 3, z0), g(x1, 3, z1), h(x0, 3, z1);
    const Vec3 q[5][4] = {{e, h, g, f}, {a, d, h, e}, {b, f, g, c}, {a, e, f, b}, {d, c, g, h}};
    for (const auto& quad : q) {
        const u32 n = set->Count();
        set->Add(quad[0], quad[1], quad[2], kAreaGround, 0, n);
        set->Add(quad[0], quad[2], quad[3], kAreaGround, 0, n + 1);
    }
}

int main() {
    // Step 1: an agent 0.5 m across and 1 m tall that can step up 0.4 m.
    AgentType agent;
    agent.radius = 0.25f;
    agent.height = 1.0f;
    agent.max_climb = 0.4f;

    // Step 2: a 16 m by 8 m floor, with a wall across the middle that has a 2 m doorway at z = 3..5.
    TriangleSet level;
    level.Add(Vec3(0, 1, 0), Vec3(0, 1, 8), Vec3(16, 1, 8), kAreaGround, 0, 0);
    level.Add(Vec3(0, 1, 0), Vec3(16, 1, 8), Vec3(16, 1, 0), kAreaGround, 0, 1);
    AddWall(&level, 7.75f, 0, 8.25f, 3);
    AddWall(&level, 7.75f, 5, 8.25f, 8);

    // Step 3: 8 cm cells, 32 cells to a tile.
    TileGridDesc desc;
    desc.cell_size = 0.25f;
    desc.cell_height = 0.1f;
    desc.tile_cells = 32;
    desc.border_cells = 4;
    TileGrid grid;
    if (TileGrid::Create(Aabb::FromMinMax(Vec3(0, 0, 0), Vec3(16, 6, 16)), desc, &grid) != Status::Ok) {
        return 1;
    }
    TileBins bins;
    if (BinTriangles(grid, level, nullptr, &bins) != Status::Ok) {
        return 1;
    }

    // Step 4: bake every tile and load it.
    NavMesh mesh;
    if (mesh.Init(grid, Span<const AgentType>(&agent, 1)) != Status::Ok) {
        return 1;
    }
    for (u32 i = 0; i < grid.TileCount(); ++i) {
        TileMesh tile;
        if (BakeTileMesh(grid, grid.CoordOf(i), level, bins.Triangles(i), agent, Span<const AreaVolume>(), BakeOptions(), &tile) != Status::Ok ||
            mesh.AddTile(0, tile, nullptr) != Status::Ok) {
            return 1;
        }
    }

    // Step 5: snap the start and the goal onto the mesh.
    Filter filter;
    PolyRef start, goal;
    Vec3 snapped;
    const Vec3 from(2, 1, 4), to(14, 1, 4);
    mesh.FindNearestPoly(from, Vec3(0.5f, 1, 0.5f), filter, &start, &snapped);
    mesh.FindNearestPoly(to, Vec3(0.5f, 1, 0.5f), filter, &goal, &snapped);

    // Step 6: the polygons to cross, then the corners to walk through.
    NavMeshQuery query(&mesh, 2048);
    Vector<PolyRef> corridor;
    f32 cost = 0;
    if (query.FindPath(start, goal, from, to, filter, &corridor, &cost) != Status::Ok) {
        return 1;
    }
    Vector<StraightPoint> corners;
    query.FindStraightPath(from, to, Span<const PolyRef>(corridor.Data(), corridor.Size()), 0, &corners);
    out::Print("%u polygons, %u corners, cost %.1f\n", static_cast<u32>(corridor.Size()), static_cast<u32>(corners.Size()), static_cast<double>(cost));
    for (u32 i = 0; i < corners.Size(); ++i) {
        out::Print("  (%.1f, %.1f)\n", static_cast<double>(corners[i].pos.x), static_cast<double>(corners[i].pos.z));
    }
    return corners.Size() >= 2 ? 0 : 1;
}
```

The corners start at `(2, 4)` and end at `(14, 4)`; the doorway is wide enough that the straight line through it needs no bend, so the path is two points. Move the doorway off the line (change the walls' `z` ranges) and a corner appears at the doorway's edge.

## Where next

- [A Crowd That Does Not Collide](a-crowd-that-does-not-collide.md): many agents walking these paths.
- [Doors and Moving Crates](doors-and-moving-crates.md): a level that changes while agents walk it.
- [Navigation](../guide/navigation.md) is the reference.
