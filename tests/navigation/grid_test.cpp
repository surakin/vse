// Grid navigation: A*, the jump point search, smoothing, generations and flow fields.
#include <catch2/catch_test_macros.hpp>

#include "containers/vector.h"
#include "lang/scalar.h"
#include "navigation/nav_grid.h"
#include "navigation/nav_random.h"

using namespace vse;
using namespace vse::nav;

namespace
{

GridConfig GdConfig(u32 w, u32 h, GridNeighbors n = GridNeighbors::Eight, GridCorners c = GridCorners::Never)
{
    GridConfig config;
    config.width = w;
    config.height = h;
    config.cell_size = 1.0f;
    config.neighbors = n;
    config.corners = c;
    return config;
}

void GdRandomMap(GridMap* map, NavRandom* rng, u32 w, u32 h, u32 percent, bool areas, GridNeighbors n, GridCorners c)
{
    REQUIRE(map->Create(GdConfig(w, h, n, c)) == Status::Ok);
    for (u32 y = 0; y < h; ++y)
    {
        for (u32 x = 0; x < w; ++x)
        {
            const u32 r = static_cast<u32>(rng->Next() % 100);
            if (r < percent)
            {
                map->SetBlocked(static_cast<i32>(x), static_cast<i32>(y), true);
            }
            else if (areas && r < percent + 15)
            {
                map->SetCell(static_cast<i32>(x), static_cast<i32>(y), kAreaWater, kFlagWalk);
            }
        }
    }
}

Filter GdFilter(bool areas)
{
    Filter f;
    if (areas)
    {
        f.SetAreaCost(kAreaWater, 3.0f);
    }
    return f;
}

// An independent reference: Bellman-Ford style relaxation to a fixed point over the same step rule.
f32 GdReference(const GridMap& map, GridCell from, GridCell to, const Filter& filter)
{
    const GridConfig& c = map.Config();
    Vector<f32> d;
    d.Resize(c.width * c.height);
    for (u32 i = 0; i < d.Size(); ++i)
    {
        d[i] = 1.0e30f;
    }
    d[map.Index(from.x, from.y)] = 0.0f;
    const u32 dirs = c.neighbors == GridNeighbors::Eight ? 8 : 4;
    const i32 sx[8] = {0, 1, 0, -1, 1, 1, -1, -1};
    const i32 sy[8] = {-1, 0, 1, 0, -1, 1, 1, -1};
    for (bool changed = true; changed;)
    {
        changed = false;
        for (i32 y = 0; y < static_cast<i32>(c.height); ++y)
        {
            for (i32 x = 0; x < static_cast<i32>(c.width); ++x)
            {
                const f32 here = d[map.Index(x, y)];
                if (here >= 1.0e29f)
                {
                    continue;
                }
                for (u32 k = 0; k < dirs; ++k)
                {
                    const i32 nx = x + sx[k];
                    const i32 ny = y + sy[k];
                    if (!map.Passable(nx, ny, filter))
                    {
                        continue;
                    }
                    const bool diag = sx[k] != 0 && sy[k] != 0;
                    if (diag)
                    {
                        const bool px = map.Passable(x + sx[k], y, filter);
                        const bool py = map.Passable(x, y + sy[k], filter);
                        const bool ok = c.corners == GridCorners::Never
                                            ? (px && py)
                                            : (c.corners == GridCorners::OneSide ? (px || py) : true);
                        if (!ok)
                        {
                            continue;
                        }
                    }
                    const f32 cost = (diag ? 1.41421356f : 1.0f) * filter.AreaCost(map.Area(nx, ny));
                    if (here + cost < d[map.Index(nx, ny)])
                    {
                        d[map.Index(nx, ny)] = here + cost;
                        changed = true;
                    }
                }
            }
        }
    }
    const f32 r = d[map.Index(to.x, to.y)];
    return r >= 1.0e29f ? -1.0f : r;
}

GridCell GdCell(i32 x, i32 y)
{
    GridCell c;
    c.x = x;
    c.y = y;
    return c;
}

bool GdNear(f32 a, f32 b)
{
    return Abs(a - b) <= 1.0e-3f * (1.0f + Abs(a));
}

}  // namespace

TEST_CASE("Grid: costs on an open map are octile or Manhattan", "[nav][grid]")
{
    GridMap eight;
    REQUIRE(eight.Create(GdConfig(20, 20)) == Status::Ok);
    GridMap four;
    REQUIRE(four.Create(GdConfig(20, 20, GridNeighbors::Four)) == Status::Ok);
    GridQuery q;
    GridPath path;
    f32 cost = 0.0f;
    Filter f;
    REQUIRE(q.FindPath(eight, GdCell(1, 1), GdCell(11, 6), f, &path, &cost) == Status::Ok);
    CHECK(GdNear(cost, 5.0f + 5.0f * 1.41421356f));
    CHECK(path.cells.Size() == 11);
    REQUIRE(q.FindPath(four, GdCell(1, 1), GdCell(11, 6), f, &path, &cost) == Status::Ok);
    CHECK(GdNear(cost, 15.0f));
    CHECK(path.cells.Size() == 16);
    // Bad input.
    CHECK(q.FindPath(eight, GdCell(-1, 0), GdCell(2, 2), f, &path, &cost) == Status::InvalidParam);
    eight.SetBlocked(5, 5, true);
    CHECK(q.FindPath(eight, GdCell(1, 1), GdCell(5, 5), f, &path, &cost) == Status::NotFound);
    CHECK(path.cells.Size() == 0);
}

TEST_CASE("Grid: the corner rule decides whether a diagonal may pass a blocked cell", "[nav][grid]")
{
    // A wall of two blocked cells meeting at a corner: (2,1) and (1,2) are blocked, and the step (1,1)->(2,2) passes
    // them.
    const GridCorners rules[3] = {GridCorners::Never, GridCorners::OneSide, GridCorners::Always};
    for (u32 r = 0; r < 3; ++r)
    {
        for (u32 pattern = 0; pattern < 2; ++pattern)
        {
            GridMap map;
            REQUIRE(map.Create(GdConfig(4, 4, GridNeighbors::Eight, rules[r])) == Status::Ok);
            map.SetBlocked(2, 1, true);
            if (pattern == 1)
            {
                map.SetBlocked(1, 2, true);
            }
            GridQuery q;
            GridPath path;
            f32 cost = 0.0f;
            Filter f;
            map.SetBlocked(0, 1, true);
            map.SetBlocked(0, 2, true);
            map.SetBlocked(1, 0, true);
            map.SetBlocked(2, 0, true);
            map.SetBlocked(0, 0, true);
            // From (1,1) to (2,2): the diagonal is the only short way.
            const Status st = q.FindPath(map, GdCell(1, 1), GdCell(2, 2), f, &path, &cost);
            if (pattern == 0)
            {
                // One side blocked: Never refuses the diagonal and goes round by (1,2).
                REQUIRE(st == Status::Ok);
                CHECK(GdNear(cost, r == 0 ? 2.0f : 1.41421356f));
            }
            else
            {
                // Both blocked: only Always may pass.
                if (r == 2)
                {
                    REQUIRE(st == Status::Ok);
                    CHECK(GdNear(cost, 1.41421356f));
                }
                else
                {
                    CHECK(st == Status::NotFound);
                }
            }
            CHECK(GdNear(GdReference(map, GdCell(1, 1), GdCell(2, 2), f), st == Status::Ok ? cost : -1.0f));
        }
    }
}

TEST_CASE("Grid: A* costs equal the reference on random maps, with areas and every rule", "[nav][grid]")
{
    NavRandom rng(12345);
    const GridNeighbors ns[2] = {GridNeighbors::Four, GridNeighbors::Eight};
    const GridCorners cs[3] = {GridCorners::Never, GridCorners::OneSide, GridCorners::Always};
    u32 checked = 0;
    for (u32 round = 0; round < 240; ++round)
    {
        GridMap map;
        const bool areas = (round & 1) != 0;
        GdRandomMap(&map, &rng, 14, 11, 25, areas, ns[(round / 2) % 2], cs[(round / 4) % 3]);
        const Filter f = GdFilter(areas);
        GridQuery q;
        for (u32 pair = 0; pair < 4; ++pair)
        {
            const GridCell a = GdCell(static_cast<i32>(rng.Next() % 14), static_cast<i32>(rng.Next() % 11));
            const GridCell b = GdCell(static_cast<i32>(rng.Next() % 14), static_cast<i32>(rng.Next() % 11));
            if (!map.Passable(a.x, a.y, f) || !map.Passable(b.x, b.y, f))
            {
                continue;
            }
            GridPath path;
            f32 cost = 0.0f;
            const Status st = q.FindPath(map, a, b, f, &path, &cost);
            const f32 ref = GdReference(map, a, b, f);
            if (ref < 0.0f)
            {
                CHECK(st == Status::NotFound);
            }
            else
            {
                REQUIRE(st == Status::Ok);
                CHECK(GdNear(cost, ref));
                CHECK(path.cells[0] == a);
                CHECK(path.cells[path.cells.Size() - 1] == b);
                ++checked;
            }
        }
    }
    CHECK(checked > 400);
}

TEST_CASE("Grid: the jump point search finds the same cost as A* on 1000 random maps and looks at fewer cells",
          "[nav][grid]")
{
    NavRandom rng(777);
    u64 jump_expansions = 0;
    u64 plain_expansions = 0;
    u32 compared = 0;
    for (u32 round = 0; round < 1000; ++round)
    {
        GridMap map;
        GdRandomMap(&map, &rng, 24, 24, 10 + (round % 6) * 7, false, GridNeighbors::Eight, GridCorners::Never);
        const Filter f;
        GridQueryConfig jc;
        jc.jump_points = true;
        GridQuery jump(jc);
        GridQuery plain;
        const GridCell a = GdCell(static_cast<i32>(rng.Next() % 24), static_cast<i32>(rng.Next() % 24));
        const GridCell b = GdCell(static_cast<i32>(rng.Next() % 24), static_cast<i32>(rng.Next() % 24));
        GridPath pj;
        GridPath pp;
        f32 cj = 0.0f;
        f32 cp = 0.0f;
        const Status sj = jump.FindPath(map, a, b, f, &pj, &cj);
        const Status sp = plain.FindPath(map, a, b, f, &pp, &cp);
        REQUIRE(sj == sp);
        if (sj != Status::Ok)
        {
            continue;
        }
        CHECK(jump.UsedJumpPoints());
        CHECK(GdNear(cj, cp));
        // The laid-out path is a chain of neighbouring passable cells with the same cost.
        REQUIRE(pj.cells.Size() >= 1);
        f32 walked = 0.0f;
        for (u32 i = 1; i < pj.cells.Size(); ++i)
        {
            const i32 dx = pj.cells[i].x - pj.cells[i - 1].x;
            const i32 dy = pj.cells[i].y - pj.cells[i - 1].y;
            REQUIRE((Abs(dx) <= 1 && Abs(dy) <= 1 && (dx != 0 || dy != 0)));
            REQUIRE(map.Passable(pj.cells[i].x, pj.cells[i].y, f));
            if (dx != 0 && dy != 0)
            {
                REQUIRE(map.Passable(pj.cells[i - 1].x + dx, pj.cells[i - 1].y, f));
                REQUIRE(map.Passable(pj.cells[i - 1].x, pj.cells[i - 1].y + dy, f));
            }
            walked += (dx != 0 && dy != 0) ? 1.41421356f : 1.0f;
        }
        CHECK(GdNear(walked, cj));
        jump_expansions += jump.Expansions();
        plain_expansions += plain.Expansions();
        ++compared;
    }
    CHECK(compared > 400);
    CHECK(jump_expansions < plain_expansions);
}

TEST_CASE("Grid: the jump point search is not used where it would be wrong", "[nav][grid]")
{
    GridQueryConfig jc;
    jc.jump_points = true;
    GridQuery q(jc);
    GridPath path;
    f32 cost = 0.0f;
    GridMap map;
    REQUIRE(map.Create(GdConfig(12, 12)) == Status::Ok);
    map.SetCell(5, 5, kAreaWater, kFlagWalk);
    Filter costly;
    costly.SetAreaCost(kAreaWater, 4.0f);
    REQUIRE(q.FindPath(map, GdCell(0, 0), GdCell(11, 11), costly, &path, &cost) == Status::Ok);
    CHECK_FALSE(q.UsedJumpPoints());
    // With the water at the same cost as ground it is.
    REQUIRE(q.FindPath(map, GdCell(0, 0), GdCell(11, 11), Filter(), &path, &cost) == Status::Ok);
    CHECK(q.UsedJumpPoints());
    GridMap one;
    REQUIRE(one.Create(GdConfig(12, 12, GridNeighbors::Eight, GridCorners::OneSide)) == Status::Ok);
    REQUIRE(q.FindPath(one, GdCell(0, 0), GdCell(11, 11), Filter(), &path, &cost) == Status::Ok);
    CHECK_FALSE(q.UsedJumpPoints());
}

TEST_CASE("Grid: a changed cell makes only the paths through its block out of date", "[nav][grid]")
{
    GridMap map;
    REQUIRE(map.Create(GdConfig(64, 64)) == Status::Ok);
    GridQuery q;
    GridPath near_path;
    GridPath far_path;
    f32 cost = 0.0f;
    Filter f;
    REQUIRE(q.FindPath(map, GdCell(1, 1), GdCell(10, 1), f, &near_path, &cost) == Status::Ok);
    REQUIRE(q.FindPath(map, GdCell(40, 40), GdCell(60, 40), f, &far_path, &cost) == Status::Ok);
    CHECK(near_path.IsCurrent(map));
    CHECK(far_path.IsCurrent(map));
    const u32 before = map.Generation(5, 1);
    REQUIRE(map.SetBlocked(5, 1, true) == Status::Ok);
    CHECK(map.Generation(5, 1) == before + 1);
    CHECK_FALSE(near_path.IsCurrent(map));
    CHECK(far_path.IsCurrent(map));
    // Setting what is already there changes nothing.
    const u32 g = map.Generation(5, 1);
    REQUIRE(map.SetBlocked(5, 1, true) == Status::Ok);
    CHECK(map.Generation(5, 1) == g);
    CHECK(map.SetCell(99, 0, kAreaGround) == Status::InvalidParam);
    CHECK(map.SetCell(0, 0, 64) == Status::InvalidParam);
}

TEST_CASE("Grid: smoothing pulls the path tight and every segment sees along", "[nav][grid]")
{
    GridMap map;
    REQUIRE(map.Create(GdConfig(30, 30)) == Status::Ok);
    for (i32 y = 0; y < 20; ++y)
    {
        map.SetBlocked(15, y, true);
    }
    GridQuery q;
    GridPath path;
    f32 cost = 0.0f;
    Filter f;
    REQUIRE(q.FindPath(map, GdCell(2, 2), GdCell(27, 2), f, &path, &cost) == Status::Ok);
    Vector<Vec3> points;
    GridQuery::Smooth(map, path, f, Vec3(2.2f, 0, 2.2f), Vec3(27.7f, 0, 2.4f), &points);
    REQUIRE(points.Size() >= 2);
    CHECK(points.Size() < 6);
    CHECK(points[0].x == 2.2f);
    CHECK(points[points.Size() - 1].x == 27.7f);
    f32 length = 0.0f;
    for (u32 i = 1; i < points.Size(); ++i)
    {
        const f32 dx = points[i].x - points[i - 1].x;
        const f32 dz = points[i].z - points[i - 1].z;
        length += Sqrt(dx * dx + dz * dz);
        GridCell a;
        GridCell b;
        REQUIRE(map.CellAt(points[i - 1], &a));
        REQUIRE(map.CellAt(points[i], &b));
        CHECK(GridQuery::LineOfSight(map, a, b, f));
    }
    CHECK(length <= cost + 0.1f);
    // An empty path gives no points, a one-cell path gives one.
    GridPath none;
    GridQuery::Smooth(map, none, f, Vec3(0, 0, 0), Vec3(0, 0, 0), &points);
    CHECK(points.Size() == 0);
    // Cells of another area are not skipped over.
    map.SetCell(8, 2, kAreaWater, kFlagWalk);
    CHECK_FALSE(GridQuery::LineOfSight(map, GdCell(2, 2), GdCell(12, 2), f));
}

TEST_CASE("Grid: a flow field leads every reachable cell to the goal at the cost A* finds", "[nav][grid]")
{
    NavRandom rng(4242);
    for (u32 round = 0; round < 30; ++round)
    {
        GridMap map;
        const bool areas = (round & 1) != 0;
        GdRandomMap(&map, &rng, 18, 14, 22, areas, GridNeighbors::Eight, GridCorners::Never);
        const Filter f = GdFilter(areas);
        GridCell goal = GdCell(static_cast<i32>(rng.Next() % 18), static_cast<i32>(rng.Next() % 14));
        if (!map.Passable(goal.x, goal.y, f))
        {
            map.SetBlocked(goal.x, goal.y, false);
        }
        FlowField field;
        REQUIRE(field.Build(map, goal, f) == Status::Ok);
        CHECK(field.IsCurrent(map));
        CHECK(field.Distance(goal) == 0.0f);
        GridQuery q;
        for (i32 y = 0; y < 14; ++y)
        {
            for (i32 x = 0; x < 18; ++x)
            {
                const GridCell c = GdCell(x, y);
                GridPath path;
                f32 cost = 0.0f;
                const Status st = map.Passable(x, y, f) ? q.FindPath(map, c, goal, f, &path, &cost) : Status::NotFound;
                if (st != Status::Ok)
                {
                    CHECK(field.Distance(c) < 0.0f);
                    continue;
                }
                CHECK(GdNear(field.Distance(c), cost));
                // Following the field strictly lowers the distance and ends at the goal.
                GridCell at = c;
                u32 steps = 0;
                while (!(at == goal) && steps < 1000)
                {
                    GridCell n;
                    REQUIRE(field.Next(at, &n));
                    CHECK(field.Distance(n) < field.Distance(at));
                    const Vec3 dir = field.SampleFlow(at);
                    CHECK(GdNear(dir.x * dir.x + dir.z * dir.z, 1.0f));
                    at = n;
                    ++steps;
                }
                CHECK(at == goal);
            }
        }
        // The goal and a cell the field cannot reach have no direction.
        CHECK(field.SampleFlow(goal).x == 0.0f);
        // A change to the map makes the field out of date.
        map.SetBlocked((goal.x + 1) % 18, goal.y, map.Area((goal.x + 1) % 18, goal.y) != kAreaNotWalkable);
        CHECK_FALSE(field.IsCurrent(map));
    }
    GridMap tiny;
    REQUIRE(tiny.Create(GdConfig(4, 4)) == Status::Ok);
    FlowField bad;
    CHECK(bad.Build(tiny, GdCell(9, 9), Filter()) == Status::InvalidParam);
    tiny.SetBlocked(1, 1, true);
    CHECK(bad.Build(tiny, GdCell(1, 1), Filter()) == Status::NotFound);
    CHECK(bad.Distance(GdCell(0, 0)) < 0.0f);
}

TEST_CASE("Grid: a map made from bytes, and bad shapes refused", "[nav][grid]")
{
    const u8 bytes[6] = {1, 0, 1, 1, 3, 1};
    GridMap map;
    REQUIRE(map.CreateFromBytes(GdConfig(3, 2), Span<const u8>(bytes, 6)) == Status::Ok);
    CHECK(map.Area(1, 0) == kAreaNotWalkable);
    CHECK(map.Area(1, 1) == kAreaRoad);
    CHECK(map.AreaCount(kAreaGround) == 4);
    CHECK(map.CreateFromBytes(GdConfig(3, 2), Span<const u8>(bytes, 5)) == Status::InvalidParam);
    CHECK(map.Config().width == 0);
    const u8 big[1] = {200};
    CHECK(map.CreateFromBytes(GdConfig(1, 1), Span<const u8>(big, 1)) == Status::InvalidParam);
    GridConfig c = GdConfig(0, 4);
    CHECK(map.Create(c) == Status::InvalidParam);
    c = GdConfig(4, 4);
    c.cell_size = NAN;
    CHECK(map.Create(c) == Status::InvalidParam);
    c.cell_size = 0.0f;
    CHECK(map.Create(c) == Status::InvalidParam);
    // Cells and places: cells are squares of the cell size from the origin.
    c = GdConfig(4, 4);
    c.cell_size = 2.0f;
    c.origin = Vec3(10.0f, 5.0f, -4.0f);
    REQUIRE(map.Create(c) == Status::Ok);
    GridCell at;
    REQUIRE(map.CellAt(Vec3(13.9f, 0.0f, -1.5f), &at));
    CHECK(at == GdCell(1, 1));
    CHECK_FALSE(map.CellAt(Vec3(9.9f, 0.0f, -1.0f), &at));
    const Vec3 mid = map.CenterOf(1, 1);
    CHECK(mid.x == 13.0f);
    CHECK(mid.z == -1.0f);
    CHECK(mid.y == 5.0f);
}

TEST_CASE("Grid: a line that ends on a diagonal at the map edge is clear", "[nav][grid]")
{
    GridMap map;
    REQUIRE(map.Create(GdConfig(4, 4)) == Status::Ok);
    Filter f;
    CHECK(GridQuery::LineOfSight(map, GdCell(0, 0), GdCell(3, 3), f));
    CHECK(GridQuery::LineOfSight(map, GdCell(3, 3), GdCell(0, 0), f));
    CHECK(GridQuery::LineOfSight(map, GdCell(2, 2), GdCell(2, 2), f));
    map.SetBlocked(1, 0, true);
    map.SetBlocked(0, 1, true);
    CHECK_FALSE(GridQuery::LineOfSight(map, GdCell(0, 0), GdCell(3, 3), f));
}

TEST_CASE("Grid: a path depends on the cells beside its diagonal steps, and on the map it was made from", "[nav][grid]")
{
    GridMap map;
    REQUIRE(map.Create(GdConfig(40, 40)) == Status::Ok);
    GridQuery q;
    GridPath path;
    f32 cost = 0.0f;
    Filter f;
    // A diagonal that crosses the block corner at (15,15) to (16,16).
    REQUIRE(q.FindPath(map, GdCell(14, 14), GdCell(17, 17), f, &path, &cost) == Status::Ok);
    REQUIRE(path.cells.Size() == 4);
    CHECK(path.IsCurrent(map));
    // (31,0) lies in a block the path never enters, but it is beside no step: unrelated blocks stay current.
    map.SetBlocked(39, 0, true);
    CHECK(path.IsCurrent(map));
    map.SetBlocked(16, 15, true);
    CHECK_FALSE(path.IsCurrent(map));
    // Making the map again makes old paths and fields out of date, even with the same shape.
    GridMap again;
    REQUIRE(again.Create(GdConfig(40, 40)) == Status::Ok);
    REQUIRE(q.FindPath(again, GdCell(1, 1), GdCell(5, 5), f, &path, &cost) == Status::Ok);
    FlowField field;
    REQUIRE(field.Build(again, GdCell(5, 5), f) == Status::Ok);
    CHECK(path.IsCurrent(again));
    CHECK(field.IsCurrent(again));
    REQUIRE(again.Create(GdConfig(40, 40)) == Status::Ok);
    CHECK_FALSE(path.IsCurrent(again));
    CHECK_FALSE(field.IsCurrent(again));
}
