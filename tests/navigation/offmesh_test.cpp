// Off-mesh links: a jump across a gap, a ladder, a door that opens and closes, a drop from a ledge, refused ends and
// links that survive tiles changing.
#include <catch2/catch_test_macros.hpp>

#include "containers/vector.h"
#include "lang/scalar.h"
#include "navigation/nav_math.h"
#include "navigation/nav_mesh.h"
#include "navigation/nav_query.h"
#include "path_world.h"

using namespace vse;
using namespace vse::nav;

namespace
{

PolyRef OmNearest(const PathWorld& w, const Vec3& at)
{
    PolyRef ref;
    Vec3 p;
    Filter filter;
    REQUIRE(w.mesh.FindNearestPoly(at, Vec3(0.4f, 0.4f, 0.4f), filter, &ref, &p) == Status::Ok);
    return ref;
}

OffMeshLink OmLink(const Vec3& a, const Vec3& b, bool two_way, u32 user)
{
    OffMeshLink l;
    l.start = a;
    l.end = b;
    l.radius = 0.6f;
    l.two_way = two_way;
    l.user_id = user;
    return l;
}

Span<const PolyRef> OmSpan(const Vector<PolyRef>& v)
{
    return Span<const PolyRef>(v.Data(), v.Size());
}

}  // namespace

TEST_CASE("NavOffMesh: a jump link crosses a gap and shows up in the straight path", "[nav][offmesh]")
{
    PathWorld w;
    w.Quad(0, 0, 8, 8, 1.0f);
    w.Quad(12, 0, 20, 8, 1.0f);
    w.Bake(20.0f);
    const PolyRef left = OmNearest(w, Vec3(4, 1, 4));
    const PolyRef right = OmNearest(w, Vec3(16, 1, 4));
    NavMeshQuery query(&w.mesh, 4096);
    query.SetBudget(100000);
    Filter filter;
    Vector<PolyRef> path;
    CHECK(!w.mesh.Connected(left, right));
    CHECK(query.FindPath(left, right, Vec3(4, 1, 4), Vec3(16, 1, 4), filter, &path, nullptr) == Status::PartialPath);

    u32 id = 0;
    REQUIRE(w.mesh.AddOffMeshLink(0, OmLink(Vec3(7.5f, 1, 4), Vec3(12.5f, 1, 4), true, 7), &id) == Status::Ok);
    CHECK(id == 1);
    CHECK(w.mesh.OffMeshLinkCount() == 1);
    CHECK(w.mesh.Connected(left, right));
    f32 cost = 0.0f;
    REQUIRE(query.FindPath(left, right, Vec3(4, 1, 4), Vec3(16, 1, 4), filter, &path, &cost) == Status::Ok);
    CHECK(path[0] == left);
    CHECK(path[path.Size() - 1] == right);
    CHECK(cost >= 12.0f);
    CHECK(cost < 14.0f);
    // The link costs by its area.
    Filter dear;
    REQUIRE(dear.SetAreaCost(kAreaJump, 10.0f) == Status::Ok);
    f32 dear_cost = 0.0f;
    REQUIRE(query.FindPath(left, right, Vec3(4, 1, 4), Vec3(16, 1, 4), dear, &path, &dear_cost) == Status::Ok);
    CHECK(dear_cost > cost + 30.0f);

    Vector<StraightPoint> points;
    REQUIRE(query.FindStraightPath(Vec3(4, 1, 4), Vec3(16, 1, 4), OmSpan(path), 0, &points) == Status::Ok);
    REQUIRE(points.Size() == 4);
    CHECK((points[0].flags & kStraightStart) != 0);
    CHECK((points[1].flags & kStraightOffMesh) != 0);
    CHECK(points[1].user_id == 7);
    CHECK(points[1].pos.x > 7.0f);
    CHECK(points[1].pos.x < 8.0f);
    CHECK(points[2].flags == 0);
    CHECK(points[2].pos.x > 12.0f);
    CHECK(points[2].pos.x < 13.0f);
    CHECK((points[3].flags & kStraightEnd) != 0);
    CHECK(points[3].user_id == 0);

    // Two ways: back again.
    REQUIRE(query.FindPath(right, left, Vec3(16, 1, 4), Vec3(4, 1, 4), filter, &path, nullptr) == Status::Ok);
    // A filter that leaves out jumps has no route.
    Filter walkers;
    walkers.exclude_flags = kFlagJump;
    CHECK(query.FindPath(left, right, Vec3(4, 1, 4), Vec3(16, 1, 4), walkers, &path, nullptr) == Status::PartialPath);
    // Looked up by its user id, read back, removed.
    u32 found = 0;
    REQUIRE(w.mesh.FindOffMeshLink(7, &found) == Status::Ok);
    CHECK(found == id);
    CHECK(w.mesh.FindOffMeshLink(8, &found) == Status::NotFound);
    NavMesh::OffMeshInfo info;
    REQUIRE(w.mesh.OffMeshLinkInfo(id, &info) == Status::Ok);
    CHECK(info.resolved);
    CHECK(info.enabled);
    CHECK(w.mesh.Connected(info.start_poly, left));
    CHECK(w.mesh.Connected(info.end_poly, right));
    CHECK(info.start_pos.x > 7.0f);
    CHECK(info.end_pos.x > 12.0f);
    REQUIRE(w.mesh.RemoveOffMeshLink(id) == Status::Ok);
    CHECK(w.mesh.RemoveOffMeshLink(id) == Status::NotFound);
    CHECK(w.mesh.OffMeshLinkCount() == 0);
    CHECK(!w.mesh.Connected(left, right));
}

TEST_CASE("NavOffMesh: a ladder is a vertical link", "[nav][offmesh]")
{
    PathWorld w;
    w.Quad(0, 0, 8, 8, 1.0f);
    w.Quad(0, 0, 8, 8, 5.0f);
    w.Bake(8.0f);
    const PolyRef low = OmNearest(w, Vec3(2, 1, 2));
    const PolyRef high = OmNearest(w, Vec3(2, 5, 6));
    REQUIRE(low != high);
    NavMeshQuery query(&w.mesh, 4096);
    query.SetBudget(100000);
    Filter filter;
    Vector<PolyRef> path;
    CHECK(query.FindPath(low, high, Vec3(2, 1, 2), Vec3(2, 5, 6), filter, &path, nullptr) == Status::PartialPath);
    OffMeshLink ladder = OmLink(Vec3(4, 1, 4), Vec3(4, 5, 4), true, 21);
    ladder.area = kAreaJump;
    REQUIRE(w.mesh.AddOffMeshLink(0, ladder, nullptr) == Status::Ok);
    REQUIRE(query.FindPath(low, high, Vec3(2, 1, 2), Vec3(2, 5, 6), filter, &path, nullptr) == Status::Ok);
    Vector<StraightPoint> points;
    REQUIRE(query.FindStraightPath(Vec3(2, 1, 2), Vec3(2, 5, 6), OmSpan(path), 0, &points) == Status::Ok);
    REQUIRE(points.Size() == 4);
    CHECK(points[1].pos.y < 2.0f);
    CHECK(points[2].pos.y > 4.0f);
    CHECK(Abs(points[1].pos.x - points[2].pos.x) < 0.2f);  // straight up
    CHECK(points[1].user_id == 21);
}

TEST_CASE("NavOffMesh: a door opens and closes and the route changes both ways", "[nav][offmesh]")
{
    PathWorld w;
    w.Quad(0, 0, 16, 16, 1.0f);
    w.Wall(7.75f, 0, 8.25f, 12);  // a wall with a way round its end, and a door through it at z = 8
    w.Bake(16.0f);
    const PolyRef a = OmNearest(w, Vec3(3, 1, 8));
    const PolyRef b = OmNearest(w, Vec3(13, 1, 8));
    NavMeshQuery query(&w.mesh, 4096);
    query.SetBudget(100000);
    Filter filter;
    Vector<PolyRef> around;
    f32 around_cost = 0.0f;
    REQUIRE(query.FindPath(a, b, Vec3(3, 1, 8), Vec3(13, 1, 8), filter, &around, &around_cost) == Status::Ok);
    OffMeshLink door = OmLink(Vec3(7, 1, 8), Vec3(9, 1, 8), true, 3);
    door.area = kAreaDoor;
    door.flags = kFlagDoor;
    u32 id = 0;
    REQUIRE(w.mesh.AddOffMeshLink(0, door, &id) == Status::Ok);
    Vector<PolyRef> through;
    f32 through_cost = 0.0f;
    REQUIRE(query.FindPath(a, b, Vec3(3, 1, 8), Vec3(13, 1, 8), filter, &through, &through_cost) == Status::Ok);
    CHECK(through_cost < around_cost - 4.0f);  // the door is the short way
    CHECK(query.IsPathValid(OmSpan(through), filter) == Status::Ok);
    // Close it: the route goes round, and the old one is no longer valid.
    REQUIRE(w.mesh.SetOffMeshLinkEnabled(id, false) == Status::Ok);
    Vector<PolyRef> closed;
    f32 closed_cost = 0.0f;
    REQUIRE(query.FindPath(a, b, Vec3(3, 1, 8), Vec3(13, 1, 8), filter, &closed, &closed_cost) == Status::Ok);
    CHECK(Abs(closed_cost - around_cost) < 1.0e-3f);
    CHECK(query.IsPathValid(OmSpan(through), filter) == Status::NotFound);
    CHECK(query.IsPathValid(OmSpan(closed), filter) == Status::Ok);
    // Open again.
    REQUIRE(w.mesh.SetOffMeshLinkEnabled(id, true) == Status::Ok);
    Vector<PolyRef> reopened;
    f32 reopened_cost = 0.0f;
    REQUIRE(query.FindPath(a, b, Vec3(3, 1, 8), Vec3(13, 1, 8), filter, &reopened, &reopened_cost) == Status::Ok);
    CHECK(reopened_cost == through_cost);
    CHECK(query.IsPathValid(OmSpan(through), filter) == Status::Ok);
    // A filter that leaves doors out closes it for that query alone.
    Filter no_doors;
    no_doors.exclude_flags = kFlagDoor;
    REQUIRE(query.FindPath(a, b, Vec3(3, 1, 8), Vec3(13, 1, 8), no_doors, &closed, &closed_cost) == Status::Ok);
    CHECK(Abs(closed_cost - around_cost) < 1.0e-3f);
    CHECK(query.IsPathValid(OmSpan(through), no_doors) == Status::NotFound);
    // Refusals of IsPathValid.
    Vector<PolyRef> none;
    CHECK(query.IsPathValid(OmSpan(none), filter) == Status::InvalidParam);
    Vector<PolyRef> stale;
    stale.Push(PolyRef());
    CHECK(query.IsPathValid(OmSpan(stale), filter) == Status::Stale);
    CHECK(w.mesh.SetOffMeshLinkEnabled(99, true) == Status::NotFound);
}

TEST_CASE("NavOffMesh: a drop from a ledge is a one-way link", "[nav][offmesh]")
{
    PathWorld w;
    w.Quad(0, 0, 18, 8, 1.0f);  // the ground
    w.Quad(0, 0, 8, 8, 3.0f);   // a platform above it, nothing leads up to it
    w.Bake(18.0f);
    const PolyRef top = OmNearest(w, Vec3(4, 3, 4));
    const PolyRef ground = OmNearest(w, Vec3(14, 1, 4));
    REQUIRE(top != ground);
    CHECK(!w.mesh.Connected(top, ground));
    u32 added = 0;
    REQUIRE(w.mesh.GenerateDropLinks(0, &added) == Status::Ok);
    CHECK(added >= 1);
    CHECK(w.mesh.OffMeshLinkCount() == added);
    CHECK(!w.mesh.Connected(top, ground));  // a one-way link joins no component: no route back
    bool reach = true;
    NavMeshQuery reach_query(&w.mesh, 64);
    REQUIRE(reach_query.IsReachable(top, ground, &reach) == Status::Ok);
    CHECK(!reach);
    NavMeshQuery query(&w.mesh, 4096);
    query.SetBudget(100000);
    Filter filter;
    Vector<PolyRef> path;
    REQUIRE(query.FindPath(top, ground, Vec3(4, 3, 4), Vec3(14, 1, 4), filter, &path, nullptr) == Status::Ok);
    Vector<StraightPoint> points;
    REQUIRE(query.FindStraightPath(Vec3(4, 3, 4), Vec3(14, 1, 4), OmSpan(path), 0, &points) == Status::Ok);
    bool jumps = false;
    for (const StraightPoint& p : points)
    {
        jumps = jumps || (p.flags & kStraightOffMesh) != 0;
    }
    CHECK(jumps);
    // Not back up.
    CHECK(query.FindPath(ground, top, Vec3(14, 1, 4), Vec3(4, 3, 4), filter, &path, nullptr) == Status::PartialPath);
    // The same call again adds nothing, and an agent that cannot drop gets none.
    u32 again = 0;
    REQUIRE(w.mesh.GenerateDropLinks(0, &again) == Status::Ok);
    CHECK(again == 0);
    CHECK(w.mesh.GenerateDropLinks(3, &again) == Status::InvalidParam);
}

TEST_CASE("NavOffMesh: ends far from any surface are refused, and bad links", "[nav][offmesh]")
{
    PathWorld w;
    w.Quad(0, 0, 8, 8, 1.0f);
    w.Quad(12, 0, 20, 8, 1.0f);
    w.Bake(20.0f);
    u32 id = 77;
    CHECK(w.mesh.AddOffMeshLink(0, OmLink(Vec3(7.5f, 1, 4), Vec3(10.0f, 1, 4), false, 0), &id) == Status::NotFound);
    CHECK(w.mesh.AddOffMeshLink(0, OmLink(Vec3(7.5f, 4, 4), Vec3(12.5f, 1, 4), false, 0), &id) == Status::NotFound);
    CHECK(w.mesh.OffMeshLinkCount() == 0);
    OffMeshLink bad = OmLink(Vec3(7.5f, 1, 4), Vec3(12.5f, 1, 4), false, 0);
    bad.radius = 0.0f;
    CHECK(w.mesh.AddOffMeshLink(0, bad, &id) == Status::InvalidParam);
    bad = OmLink(Vec3(NAN, 1, 4), Vec3(12.5f, 1, 4), false, 0);
    CHECK(w.mesh.AddOffMeshLink(0, bad, &id) == Status::InvalidParam);
    bad = OmLink(Vec3(7.5f, 1, 4), Vec3(12.5f, 1, 4), false, 0);
    bad.flags = kFlagJump | kFlagDisabled;
    CHECK(w.mesh.AddOffMeshLink(0, bad, &id) == Status::InvalidParam);
    bad = OmLink(Vec3(7.5f, 1, 4), Vec3(12.5f, 1, 4), false, 0);
    bad.area = kAreaNotWalkable;
    CHECK(w.mesh.AddOffMeshLink(0, bad, &id) == Status::InvalidParam);
    CHECK(w.mesh.AddOffMeshLink(5, OmLink(Vec3(7.5f, 1, 4), Vec3(12.5f, 1, 4), false, 0), &id) == Status::InvalidParam);
    CHECK(w.mesh.OffMeshLinkCount() == 0);
}

TEST_CASE("NavOffMesh: a link follows its tiles when they are replaced or removed", "[nav][offmesh]")
{
    PathWorld w;
    w.Quad(0, 0, 8, 8, 1.0f);
    w.Quad(12, 0, 20, 8, 1.0f);
    w.Bake(24.0f);
    u32 id = 0;
    REQUIRE(w.mesh.AddOffMeshLink(0, OmLink(Vec3(7.5f, 1, 4), Vec3(12.5f, 1, 4), true, 0), &id) == Status::Ok);
    NavMeshQuery query(&w.mesh, 4096);
    query.SetBudget(100000);
    Filter filter;
    Vector<PolyRef> path;
    // Replace the tile of the landing: the link lands in the new polygons.
    w.ReplaceTile(w.grid.IndexOf(TileCoord{1, 0}));
    const PolyRef left = OmNearest(w, Vec3(4, 1, 4));
    const PolyRef right = OmNearest(w, Vec3(16, 1, 4));
    NavMesh::OffMeshInfo info;
    REQUIRE(w.mesh.OffMeshLinkInfo(id, &info) == Status::Ok);
    CHECK(info.resolved);
    CHECK(w.mesh.IsValidPolyRef(info.end_poly));
    CHECK(w.mesh.Connected(left, right));
    CHECK(query.FindPath(left, right, Vec3(4, 1, 4), Vec3(16, 1, 4), filter, &path, nullptr) == Status::Ok);
    // Remove it: the link stays, unresolved, and has no effect; put back, it works again.
    TileMesh saved;
    REQUIRE(BakeTileMesh(w.grid, TileCoord{1, 0}, w.set, w.bins.Triangles(w.grid.IndexOf(TileCoord{1, 0})), w.agent,
                         Span<const AreaVolume>(w.volumes.Data(), w.volumes.Size()), BakeOptions(),
                         &saved) == Status::Ok);
    REQUIRE(w.mesh.RemoveTile(0, TileCoord{1, 0}) == Status::Ok);
    REQUIRE(w.mesh.OffMeshLinkInfo(id, &info) == Status::Ok);
    CHECK(!info.resolved);
    REQUIRE(w.mesh.AddTile(0, saved, nullptr) == Status::Ok);
    REQUIRE(w.mesh.OffMeshLinkInfo(id, &info) == Status::Ok);
    CHECK(info.resolved);
    CHECK(w.mesh.Connected(OmNearest(w, Vec3(4, 1, 4)), OmNearest(w, Vec3(16, 1, 4))));
}

TEST_CASE("NavOffMesh: a refused link uses no id, and the straight path follows the filter's choice of link",
          "[nav][offmesh]")
{
    PathWorld w;
    w.Quad(0, 0, 8, 8, 1.0f);
    w.Quad(12, 0, 20, 8, 1.0f);
    w.Bake(20.0f);
    u32 id = 0;
    CHECK(w.mesh.AddOffMeshLink(0, OmLink(Vec3(7.5f, 1, 4), Vec3(10.0f, 1, 4), false, 0), &id) == Status::NotFound);
    // A door link and a jump link over the same two places, the door added first.
    OffMeshLink door = OmLink(Vec3(7.5f, 1, 2.2f), Vec3(12.5f, 1, 2.2f), false, 100);
    door.area = kAreaDoor;
    door.flags = kFlagDoor;
    REQUIRE(w.mesh.AddOffMeshLink(0, door, &id) == Status::Ok);
    CHECK(id == 1);  // the refused attempt used none
    REQUIRE(w.mesh.AddOffMeshLink(0, OmLink(Vec3(7.5f, 1, 2.2f), Vec3(12.5f, 1, 2.2f), false, 200), &id) == Status::Ok);
    const PolyRef left = OmNearest(w, Vec3(4, 1, 2.0f));
    const PolyRef right = OmNearest(w, Vec3(16, 1, 2.0f));
    NavMeshQuery query(&w.mesh, 4096);
    query.SetBudget(100000);
    Filter no_doors;
    no_doors.exclude_flags = kFlagDoor;
    Vector<PolyRef> path;
    REQUIRE(query.FindPath(left, right, Vec3(4, 1, 2.0f), Vec3(16, 1, 2.0f), no_doors, &path, nullptr) == Status::Ok);
    Vector<StraightPoint> points;
    REQUIRE(query.FindStraightPath(Vec3(4, 1, 2.0f), Vec3(16, 1, 2.0f), OmSpan(path), 0, &points, &no_doors) ==
            Status::Ok);
    bool found = false;
    for (const StraightPoint& p : points)
    {
        if ((p.flags & kStraightOffMesh) != 0)
        {
            CHECK(p.user_id == 200);  // the jump, never the door the filter excludes
            found = true;
        }
    }
    CHECK(found);
}

TEST_CASE("NavOffMesh: a link switched off inside a batch that removed its end tile does not read the missing tile",
          "[nav][offmesh]")
{
    PathWorld w;
    w.Quad(0, 0, 8, 8, 1.0f);
    w.Quad(12, 0, 20, 8, 1.0f);
    w.Bake(20.0f);
    u32 id = 0;
    REQUIRE(w.mesh.AddOffMeshLink(0, OmLink(Vec3(7.5f, 1, 4), Vec3(12.5f, 1, 4), true, 7), &id) == Status::Ok);
    const PolyRef right = OmNearest(w, Vec3(16, 1, 4));
    const TileCoord gone = w.mesh.TileOf(right)->coord;
    w.mesh.BeginBatch();
    REQUIRE(w.mesh.RemoveTile(0, gone) == Status::Ok);
    CHECK(w.mesh.SetOffMeshLinkEnabled(id, false) == Status::Ok);
    CHECK(w.mesh.SetOffMeshLinkEnabled(id, true) == Status::Ok);
    w.mesh.EndBatch();
    // The tile is gone: the link has no end and no effect, and the left room is whole.
    CHECK(w.mesh.OffMeshLinkCount() == 1);
    const PolyRef left = OmNearest(w, Vec3(4, 1, 4));
    CHECK(w.mesh.IsValidPolyRef(left));
}
