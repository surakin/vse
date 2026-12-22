// navigation_bench: the costs of the navigation module. One line per measurement; the numbers are recorded in the day
// file and in docs/guide/navigation.md ("Cost"). `--scene check` is the regression check (generous bounds against
// numbers of an optimized build: about a 10x slowdown fails it).
//
//   navigation_bench [--scene S]   bake, rebuild, paths, crowd, memory, check or all (default all, without check)
//                    [--threads N] scheduler participants for rebuild and crowd (default 4)
#include "containers/vector.h"
#include "cstr/cstr.h"
#include "cstr/number.h"
#include "debug/program_setup.h"
#include "nav_demo_world.h"
#include "ecs/transform.h"
#include "jobs/scheduler.h"
#include "lang/scalar.h"
#include "navigation/nav_bake.h"
#include "navigation/nav_geometry.h"
#include "log/output.h"
#include "mem/heap_allocator.h"
#include "navigation/nav_query.h"
#include "os/command_line.h"
#include "os/os.h"

using namespace vse;
using namespace vse::nav;

namespace
{

usize g_threads = 4;
int g_failures = 0;

f64 Seconds(u64 from)
{
    return static_cast<f64>(os::MonotonicTimeNanos() - from) * 1e-9;
}

struct Numbers
{
    f64 bake_per_tile_ms = 0;
    f64 paths_short_per_s = 0;
    f64 paths_long_per_s = 0;
    f64 crowd_ms[3] = {0, 0, 0};
    f64 rebuild_ms = 0;
    f64 bytes_per_tile = 0;
};

// A city: 80 m square, blocks of 6 m with streets of 2 m between them, bridges over none (walls from floor to 3 m).
struct City
{
    TileGrid grid;
    TriangleSet set;
    TileBins bins;
    AgentType agent;
    NavMesh mesh;
    f64 bake_seconds = 0;

    City()
    {
        agent.radius = 0.25f;
        agent.height = 1.0f;
        agent.max_climb = 0.4f;
        u32 n = 0;
        const auto tri = [&](const Vec3& a, const Vec3& b, const Vec3& c)
        { ENGINE_VERIFY(set.Add(a, b, c, kAreaGround, 0, n++) == Status::Ok, "a triangle was refused"); };
        tri(Vec3(0, 1, 0), Vec3(0, 1, 80), Vec3(80, 1, 80));
        tri(Vec3(0, 1, 0), Vec3(80, 1, 80), Vec3(80, 1, 0));
        for (u32 bx = 0; bx < 10; ++bx)
        {
            for (u32 bz = 0; bz < 10; ++bz)
            {
                if (((bx * 7 + bz * 13) % 5) == 0)
                {
                    continue;  // a plaza in some blocks
                }
                const f32 x0 = static_cast<f32>(bx) * 8.0f + 1.0f;
                const f32 z0 = static_cast<f32>(bz) * 8.0f + 1.0f;
                const f32 x1 = x0 + 6.0f;
                const f32 z1 = z0 + 6.0f;
                const Vec3 a(x0, 1, z0), b(x1, 1, z0), c(x1, 1, z1), d(x0, 1, z1);
                const Vec3 e(x0, 3, z0), f(x1, 3, z0), g(x1, 3, z1), h(x0, 3, z1);
                const Vec3 q[5][4] = {{e, h, g, f}, {a, d, h, e}, {b, f, g, c}, {a, e, f, b}, {d, c, g, h}};
                for (const auto& quad : q)
                {
                    tri(quad[0], quad[1], quad[2]);
                    tri(quad[0], quad[2], quad[3]);
                }
            }
        }
        TileGridDesc d;
        d.cell_size = 0.25f;
        d.cell_height = 0.1f;
        d.tile_cells = 32;
        d.border_cells = 4;
        ENGINE_VERIFY(TileGrid::Create(Aabb::FromMinMax(Vec3(0, 0, 0), Vec3(80, 6, 80)), d, &grid) == Status::Ok,
                      "the grid was refused");
        ENGINE_VERIFY(BinTriangles(grid, set, nullptr, &bins) == Status::Ok, "the binning failed");
        ENGINE_VERIFY(mesh.Init(grid, Span<const AgentType>(&agent, 1)) == Status::Ok, "the mesh did not start");
        const u64 start = os::MonotonicTimeNanos();
        mesh.BeginBatch();
        for (u32 i = 0; i < grid.TileCount(); ++i)
        {
            TileMesh m;
            ENGINE_VERIFY(BakeTileMesh(grid, grid.CoordOf(i), set, bins.Triangles(i), agent, Span<const AreaVolume>(),
                                       BakeOptions(), &m) == Status::Ok,
                          "a tile did not bake");
            ENGINE_VERIFY(mesh.AddTile(0, m, nullptr) == Status::Ok, "a tile was refused");
        }
        mesh.EndBatch();
        bake_seconds = Seconds(start);
    }
};

PolyRef Near(const NavMesh& mesh, f32 x, f32 z, Vec3* at)
{
    PolyRef ref;
    Filter filter;
    ENGINE_VERIFY(mesh.FindNearestPoly(Vec3(x, 1.0f, z), Vec3(0.5f, 2.0f, 0.5f), filter, &ref, at) == Status::Ok,
                  "no polygon near a bench point");
    return ref;
}

f64 PathsPerSecond(const NavMesh& mesh, f32 length, u32 count)  // along a street, then across
{
    NavMeshQuery query(&mesh, 8192);
    Filter filter;
    Vector<PolyRef> path;
    u32 done = 0;
    u64 spent = 0;  // nanoseconds in `FindPath` alone, not in the lookups of the end points
    for (u32 i = 0; i < count; ++i)
    {
        // Street crossings are at multiples of 8 m (the streets are 2 m wide, from 7 to 9 m): points on them.
        const f32 row = 8.0f * static_cast<f32>(1 + (i % 8));
        const f32 col = 8.0f * static_cast<f32>(1 + ((i / 8) % 8));
        const f32 half = Floor(length / 16.0f) * 8.0f;
        Vec3 a, b;
        const PolyRef from = Near(mesh, col - half < 0 ? 0.5f : col - half, row, &a);
        const PolyRef to = Near(mesh, col + half > 79 ? 79.5f : col + half, row + 8.0f > 79 ? 79.0f : row + 8.0f, &b);
        f32 cost = 0;
        const u64 start = os::MonotonicTimeNanos();
        const Status s = query.FindPath(from, to, a, b, filter, &path, &cost);
        spent += os::MonotonicTimeNanos() - start;
        if (s != Status::Ok && s != Status::PartialPath)
        {
            out::PrintError("navigation_bench: a path query failed\n");
            ++g_failures;
        }
        ++done;
    }
    const f64 t = static_cast<f64>(spent) * 1e-9;
    return t > 0 ? static_cast<f64>(done) / t : 0;
}

f64 CrowdStepMs(u32 agents, u32 frames)
{
    nav_demo::DemoWorld world(g_threads, agents);
    const u64 start = os::MonotonicTimeNanos();
    for (u32 f = 0; f < frames; ++f)
    {
        world.Step();
    }
    return Seconds(start) * 1000.0 / static_cast<f64>(frames);
}

f64 RebuildMs()
{
    nav_demo::DemoWorld world(g_threads, 0);
    // The door shuts at frame 300 and opens at 700: the steps in which tiles rebuild.
    f64 worst = 0;
    for (u32 f = 0; f < 720; ++f)
    {
        const u64 start = os::MonotonicTimeNanos();
        world.Step();
        const f64 ms = Seconds(start) * 1000.0;
        if ((f >= 299 && f <= 302) || (f >= 699 && f <= 702))
        {
            worst = ms > worst ? ms : worst;
        }
    }
    return worst;
}

void Measure(Numbers* n, bool print)
{
    City city;
    const NavMesh& mesh = city.mesh;
    n->bake_per_tile_ms = city.bake_seconds * 1000.0 / static_cast<f64>(mesh.TileCount());
    const f64 tile_area = 8.0 * 8.0;
    if (print)
    {
        out::Print("bake: the city, %u tiles of 8 m in %.3f s, %.2f ms per tile, %.0f s per square kilometre (one "
                   "thread)\n",
                   static_cast<unsigned>(mesh.TileCount()), city.bake_seconds, n->bake_per_tile_ms,
                   n->bake_per_tile_ms * 1e-3 * (1e6 / tile_area));
    }
    usize bytes = 0;
    for (u32 t = 0; t < mesh.Grid().TileCount(); ++t)
    {
        bytes += mesh.TileBytes(0, mesh.Grid().CoordOf(t));
    }
    n->bytes_per_tile = static_cast<f64>(bytes) / static_cast<f64>(mesh.TileCount());
    n->paths_short_per_s = PathsPerSecond(mesh, 16.0f, 2000);
    n->paths_long_per_s = PathsPerSecond(mesh, 64.0f, 400);
    if (print)
    {
        out::Print("memory: %.0f bytes per loaded tile, %u polygons (%u tiles)\n", n->bytes_per_tile,
                   static_cast<unsigned>(mesh.PolyCount()), static_cast<unsigned>(mesh.TileCount()));
        out::Print("paths: %.0f per second over about 16 m, %.0f per second over about 64 m (city streets)\n",
                   n->paths_short_per_s, n->paths_long_per_s);
    }
    n->rebuild_ms = RebuildMs();
    if (print)
    {
        out::Print("rebuild: worst frame %.2f ms around the door's shutting and opening (%zu threads)\n", n->rebuild_ms,
                   static_cast<size_t>(g_threads));
    }
    const u32 sizes[3] = {100, 500, 1000};
    for (u32 i = 0; i < 3; ++i)
    {
        n->crowd_ms[i] = CrowdStepMs(sizes[i], 60);
        if (print)
        {
            out::Print(
                "crowd: %u agents, %.2f ms per 30 Hz step over the first 60 steps (routes planned, then walking) (%zu threads)\n",
                static_cast<unsigned>(sizes[i]), n->crowd_ms[i], static_cast<size_t>(g_threads));
        }
    }
}

// Bounds of an optimized build with a wide margin; a debug build runs only `all`.
void Check()
{
    Numbers n;
    Measure(&n, true);
    const auto bound = [](bool ok, const char* what)
    {
        if (!ok)
        {
            out::PrintError("navigation_bench: %s is outside its bound\n", what);
            ++g_failures;
        }
    };
    bound(n.bake_per_tile_ms < 4.0, "bake time per tile");
    bound(n.paths_short_per_s > 17000.0, "short paths per second");
    bound(n.paths_long_per_s > 1400.0, "long paths per second");
    bound(n.crowd_ms[0] < 2.0, "a crowd step of 100 agents");
    bound(n.crowd_ms[2] < 27.0, "a crowd step of 1000 agents");
    bound(n.rebuild_ms < 5.0, "the worst frame of a tile rebuild");
    bound(n.bytes_per_tile < 32000.0, "memory per tile");
}

}  // namespace

int main(int argc, char** argv)
{
    static const os::CommandLineOption kOptions[] = {
        {"scene", true}, {"threads", true}, debug::kCrashHandlerOption, debug::kCrashTestOption};
    const os::CommandLine<HeapAllocator> line(
        HeapAllocator::Default(), argc, argv,
        Span<const os::CommandLineOption>(kOptions, sizeof(kOptions) / sizeof(kOptions[0])));
    if (!line.Ok() || line.ArgCount() != 0)
    {
        out::PrintError("usage: %s [--scene all|check] [--threads N]\n", line.ProgramName().Data());
        return 2;
    }
    const char* threads_text = line.OptionOr("threads", "4");
    const long threads = CStrToLong(threads_text);
    if (threads < 1 || threads > 16 || threads_text[0] < '0' || threads_text[0] > '9' ||
        (threads_text[1] != '\0' && (threads_text[1] < '0' || threads_text[1] > '9')))
    {
        out::PrintError("navigation_bench: --threads is 1 to 16\n");
        return 2;
    }
    g_threads = static_cast<usize>(threads);
    const char* scene = line.OptionOr("scene", "all");
    if (CStrCompare(scene, "check") == 0)
    {
        Check();
    }
    else
    {
        Numbers n;
        Measure(&n, true);
    }
    return g_failures == 0 ? 0 : 1;
}
