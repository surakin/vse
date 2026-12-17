#pragma once

// A flat world of quads and walls baked into a loaded navigation mesh, for the path tests.

#include <catch2/catch_test_macros.hpp>

#include "containers/vector.h"
#include "lang/scalar.h"
#include "navigation/nav_mesh.h"
#include "navigation/nav_query.h"

namespace
{

using namespace vse;
using namespace vse::nav;

struct PathWorld
{
    TileGrid grid;
    TriangleSet set;
    TileBins bins;
    AgentType agent;
    Vector<AreaVolume> volumes;
    NavMesh mesh;

    PathWorld()
    {
        agent.radius = 0.25f;
        agent.height = 1.0f;
        agent.max_climb = 0.4f;
    }

    void Quad(f32 x0, f32 z0, f32 x1, f32 z1, f32 y)
    {
        const u32 i = set.Count();
        REQUIRE(set.Add(Vec3(x0, y, z0), Vec3(x0, y, z1), Vec3(x1, y, z1), kAreaGround, 0, i) == Status::Ok);
        REQUIRE(set.Add(Vec3(x0, y, z0), Vec3(x1, y, z1), Vec3(x1, y, z0), kAreaGround, 0, i + 1) == Status::Ok);
    }

    // A wall: a box from the floor to 3 m (its top is an island nobody reaches).
    void Wall(f32 x0, f32 z0, f32 x1, f32 z1)
    {
        const f32 y0 = 1.0f;
        const f32 y1 = 3.0f;
        const u32 i = set.Count();
        const Vec3 a(x0, y0, z0);
        const Vec3 b(x1, y0, z0);
        const Vec3 c(x1, y0, z1);
        const Vec3 d(x0, y0, z1);
        const Vec3 e(x0, y1, z0);
        const Vec3 f(x1, y1, z0);
        const Vec3 g(x1, y1, z1);
        const Vec3 h(x0, y1, z1);
        const Vec3 q[5][4] = {{e, h, g, f}, {a, d, h, e}, {b, f, g, c}, {a, e, f, b}, {d, c, g, h}};
        u32 k = 0;
        for (const auto& quad : q)
        {
            REQUIRE(set.Add(quad[0], quad[1], quad[2], kAreaGround, 0, i + k++) == Status::Ok);
            REQUIRE(set.Add(quad[0], quad[2], quad[3], kAreaGround, 0, i + k++) == Status::Ok);
        }
    }

    void Bake(f32 size)
    {
        TileGridDesc d;
        d.cell_size = 0.25f;
        d.cell_height = 0.1f;
        d.tile_cells = 32;
        d.border_cells = 4;
        REQUIRE(TileGrid::Create(Aabb::FromMinMax(Vec3(0, 0, 0), Vec3(size, 6, size)), d, &grid) == Status::Ok);
        REQUIRE(BinTriangles(grid, set, nullptr, &bins) == Status::Ok);
        REQUIRE(mesh.Init(grid, Span<const AgentType>(&agent, 1)) == Status::Ok);
        for (u32 i = 0; i < grid.TileCount(); ++i)
        {
            TileMesh m;
            REQUIRE(BakeTileMesh(grid, grid.CoordOf(i), set, bins.Triangles(i), agent,
                                 Span<const AreaVolume>(volumes.Data(), volumes.Size()), BakeOptions(),
                                 &m) == Status::Ok);
            REQUIRE(mesh.AddTile(0, m, nullptr) == Status::Ok);
        }
    }

    // Bakes tile `index` again and puts it in place of the one there: every reference into the old one is stale.
    void ReplaceTile(u32 index)
    {
        TileMesh m;
        REQUIRE(BakeTileMesh(grid, grid.CoordOf(index), set, bins.Triangles(index), agent,
                             Span<const AreaVolume>(volumes.Data(), volumes.Size()), BakeOptions(), &m) == Status::Ok);
        REQUIRE(mesh.AddTile(0, m, nullptr) == Status::Ok);
    }

    PolyRef NearestRef(f32 x, f32 z) const
    {
        PolyRef ref;
        Vec3 p;
        Filter filter;
        REQUIRE(mesh.FindNearestPoly(Vec3(x, 1.0f, z), Vec3(0.3f, 1.0f, 0.3f), filter, &ref, &p) == Status::Ok);
        return ref;
    }

    // Every polygon of the mesh.
    Vector<PolyRef> AllPolys() const
    {
        Vector<PolyRef> all;
        for (u32 i = 0; i < grid.TileCount(); ++i)
        {
            TileRef t;
            if (mesh.TileRefAt(0, grid.CoordOf(i), &t) != Status::Ok)
            {
                continue;
            }
            for (u32 k = 0; k < mesh.Tile(t)->polys.Size(); ++k)
            {
                all.Push(mesh.MakePolyRef(t, k));
            }
        }
        return all;
    }

    Vec3 Centre(PolyRef ref) const
    {
        const NavTile* tile = mesh.TileOf(ref);
        const NavPoly& p = tile->polys[ref.Poly()];
        Vec3 sum(0, 0, 0);
        for (u32 i = 0; i < p.count; ++i)
        {
            const Vec3& v = tile->verts[p.verts[i]];
            sum = Vec3(sum.x + v.x, sum.y + v.y, sum.z + v.z);
        }
        const f32 n = static_cast<f32>(p.count);
        return Vec3(sum.x / n, sum.y / n, sum.z / n);
    }
};

inline void PBuildMaze(PathWorld* w, u32 seed, u32 rooms = 4)
{
    const f32 side = static_cast<f32>(rooms) * 6.0f;
    w->Quad(0, 0, side, side, 1.0f);
    u32 s = seed;
    const auto coin = [&s]()
    {
        s = s * 1664525u + 1013904223u;
        return ((s >> 12) & 1u) != 0;
    };
    for (u32 line = 1; line < rooms; ++line)
    {
        const f32 at = static_cast<f32>(line) * 6.0f;
        for (u32 room = 0; room < rooms; ++room)
        {
            const f32 lo = static_cast<f32>(room) * 6.0f;
            // A vertical wall at x = at, a horizontal one at z = at: a door of 2 m in the middle on a coin toss.
            if (coin())
            {
                w->Wall(at - 0.25f, lo, at + 0.25f, lo + 6.0f);
            }
            else
            {
                w->Wall(at - 0.25f, lo, at + 0.25f, lo + 2.0f);
                w->Wall(at - 0.25f, lo + 4.0f, at + 0.25f, lo + 6.0f);
            }
            if (coin())
            {
                w->Wall(lo, at - 0.25f, lo + 6.0f, at + 0.25f);
            }
            else
            {
                w->Wall(lo, at - 0.25f, lo + 2.0f, at + 0.25f);
                w->Wall(lo + 4.0f, at - 0.25f, lo + 6.0f, at + 0.25f);
            }
        }
    }
}

}  // namespace
