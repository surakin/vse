// The navigation drawing: each layer flag selects exactly its primitives, the polygon outline is the mesh's edges, and
// the same mesh gives the same lines.
#include <catch2/catch_test_macros.hpp>

#include "asset/resource_type.h"
#include "containers/shared_bytes.h"
#include "containers/vector.h"
#include "cstr/cstr.h"
#include "nav_source.h"
#include "navigation/nav_blob.h"
#include "navigation/nav_mesh.h"
#include "navigation/nav_debug.h"
#include "navigation/nav_polymesh.h"
#include "path_world.h"

using namespace vse;
using namespace vse::nav;

namespace
{

NavDebugOptions DgNone()
{
    NavDebugOptions o;
    o.polygons = o.portals = o.detail = o.tiles = o.links = o.agents = o.velocities = o.goals = false;
    return o;
}

u32 DgCount(const Vector<spatial::DebugLine>& lines, u32 color)
{
    u32 n = 0;
    for (u32 i = 0; i < lines.Size(); ++i)
    {
        n += lines[i].color == color ? 1 : 0;
    }
    return n;
}

// The edges of every polygon, counted from the mesh: those with a portal flag and the others.
void DgEdges(const NavMesh& mesh, u32* portals, u32* plain)
{
    *portals = 0;
    *plain = 0;
    for (u32 a = 0; a < mesh.AgentCount(); ++a)
    {
        for (u32 t = 0; t < mesh.Grid().TileCount(); ++t)
        {
            TileRef ref;
            if (mesh.TileRefAt(a, mesh.Grid().CoordOf(t), &ref) != Status::Ok)
            {
                continue;
            }
            const NavTile* tile = mesh.Tile(ref);
            for (u32 p = 0; p < tile->polys.Size(); ++p)
            {
                for (u32 e = 0; e < tile->polys[p].count; ++e)
                {
                    const u16 n = tile->polys[p].neighbors[e];
                    const bool portal = (n & kPortalFlag) != 0 && n != kNoNeighbor;
                    if (n != kNoNeighbor && !portal && n < p)
                    {
                        continue;  // drawn once, by the lower polygon
                    }
                    (portal ? *portals : *plain) += 1;
                }
            }
        }
    }
}

}  // namespace

TEST_CASE("NavDebug: layer flags select exactly their primitives", "[nav][debug]")
{
    PathWorld w;
    w.Quad(0, 0, 16, 16, 1.0f);
    w.Bake(16.0f);
    u32 portals = 0;
    u32 plain = 0;
    DgEdges(w.mesh, &portals, &plain);
    REQUIRE(portals > 0);
    REQUIRE(plain > 0);

    Vector<spatial::DebugLine> lines;
    NavDebugOptions o = DgNone();
    CHECK(DebugDraw(w.mesh, o, Span<const CrowdAgentView>(), &lines) == 0);

    o.polygons = true;
    // Polygons alone outline every edge, the portal ones included.
    CHECK(DebugDraw(w.mesh, o, Span<const CrowdAgentView>(), &lines) == plain + portals);
    CHECK(lines.Size() == plain + portals);
    CHECK(DgCount(lines, kDebugPortalColor) == 0);

    lines.Clear();
    o = DgNone();
    o.portals = true;
    CHECK(DebugDraw(w.mesh, o, Span<const CrowdAgentView>(), &lines) == portals);
    CHECK(DgCount(lines, kDebugPortalColor) == portals);

    lines.Clear();
    o = DgNone();
    o.polygons = o.portals = true;
    CHECK(DebugDraw(w.mesh, o, Span<const CrowdAgentView>(), &lines) == plain + portals);
    CHECK(DgCount(lines, kDebugPortalColor) == portals);

    lines.Clear();
    o = DgNone();
    o.tiles = true;
    CHECK(DebugDraw(w.mesh, o, Span<const CrowdAgentView>(), &lines) == 4 * w.grid.TileCount());

    lines.Clear();
    o = DgNone();
    o.detail = true;
    const u32 detail = DebugDraw(w.mesh, o, Span<const CrowdAgentView>(), &lines);
    CHECK(DgCount(lines, kDebugDetailColor) == detail);
}

TEST_CASE("NavDebug: the outline is drawn lifted above the polygons' own edges", "[nav][debug]")
{
    PathWorld w;
    w.Quad(0, 0, 8, 8, 1.0f);
    w.Bake(8.0f);
    NavDebugOptions o = DgNone();
    o.polygons = true;
    o.lift = 0.5f;
    Vector<spatial::DebugLine> lines;
    DebugDraw(w.mesh, o, Span<const CrowdAgentView>(), &lines);
    REQUIRE(lines.Size() >= 4);
    TileRef ref;
    REQUIRE(w.mesh.TileRefAt(0, w.grid.CoordOf(0), &ref) == Status::Ok);
    const NavTile* tile = w.mesh.Tile(ref);
    const NavPoly& poly = tile->polys[0];
    const Vec3& a = tile->verts[poly.verts[0]];
    const Vec3& b = tile->verts[poly.verts[1 % poly.count]];
    CHECK(lines[0].a.x == static_cast<f64>(a.x));
    CHECK(lines[0].a.y == static_cast<f64>(a.y + 0.5f));
    CHECK(lines[0].a.z == static_cast<f64>(a.z));
    CHECK(lines[0].b.x == static_cast<f64>(b.x));
    CHECK(lines[0].b.z == static_cast<f64>(b.z));
    CHECK(lines[0].color == DebugAreaColor(poly.area));

    Vector<spatial::DebugLine> again;
    DebugDraw(w.mesh, o, Span<const CrowdAgentView>(), &again);
    REQUIRE(again.Size() == lines.Size());
    for (u32 i = 0; i < lines.Size(); ++i)
    {
        CHECK(again[i].a.x == lines[i].a.x);
        CHECK(again[i].b.z == lines[i].b.z);
        CHECK(again[i].color == lines[i].color);
    }
}

TEST_CASE("NavDebug: agents, velocities and goals, and the line limit", "[nav][debug]")
{
    PathWorld w;
    w.Quad(0, 0, 8, 8, 1.0f);
    w.Bake(8.0f);
    CrowdAgentView moving;
    moving.state = CrowdState::Moving;
    moving.position = Vec3(2, 1, 2);
    moving.velocity = Vec3(1, 0, 0);
    moving.desired_velocity = Vec3(0, 0, 1);
    moving.goal = Vec3(6, 1, 6);
    CrowdAgentView idle;
    idle.state = CrowdState::Idle;
    idle.position = Vec3(4, 1, 4);
    const CrowdAgentView views[2] = {moving, idle};

    NavDebugOptions o = DgNone();
    o.agents = true;
    Vector<spatial::DebugLine> lines;
    CHECK(DebugDraw(w.mesh, o, Span<const CrowdAgentView>(views, 2), &lines) == 32);  // two circles of 16 segments

    lines.Clear();
    o = DgNone();
    o.velocities = true;
    CHECK(DebugDraw(w.mesh, o, Span<const CrowdAgentView>(views, 2), &lines) == 4);
    CHECK(DgCount(lines, kDebugVelocityColor) == 2);
    CHECK(DgCount(lines, kDebugWantedColor) == 2);

    lines.Clear();
    o = DgNone();
    o.goals = true;
    CHECK(DebugDraw(w.mesh, o, Span<const CrowdAgentView>(views, 2), &lines) ==
          1);  // only the moving one has a goal line
    CHECK(lines[0].b.x == 6.0);

    lines.Clear();
    o = DgNone();
    o.agents = true;
    o.max_lines = 10;
    CHECK(DebugDraw(w.mesh, o, Span<const CrowdAgentView>(views, 2), &lines) == 10);
    CHECK(lines.Size() == 10);
}

TEST_CASE("NavDebug: a mesh of two agent types draws each tile box once and filters by type", "[nav][debug]")
{
    const char text[] = "id 00000000000000bb\ncell_size 0.25\ncell_height 0.25\ntile_cells 32\n"
                        "agent big 0.5 1.8 0.4 45 0.4\nagent small 0.25 1 0.4 45 0.4\nbox 0 0 0 16 1 16\n";
    asset::TypeRegistry types;
    Vector<byte> blob;
    asset::NavSourceError error;
    asset::NavFileReader no_files = [](void*, StringView, Vector<byte>*) { return false; };
    REQUIRE(asset::MintNavMesh(StringView(text, CStrLength(text)), no_files, nullptr, types, &blob, &error).Ok());
    NavBlobView view;
    REQUIRE(view.Open(CopyShared(blob), types) == Status::Ok);
    NavMesh mesh;
    REQUIRE(mesh.LoadBlob(view) == Status::Ok);
    REQUIRE(mesh.AgentCount() == 2);

    Vector<spatial::DebugLine> lines;
    NavDebugOptions o = DgNone();
    o.tiles = true;
    CHECK(DebugDraw(mesh, o, Span<const CrowdAgentView>(), &lines) == 4 * mesh.Grid().TileCount());

    lines.Clear();
    o = DgNone();
    o.polygons = true;
    const u32 both = DebugDraw(mesh, o, Span<const CrowdAgentView>(), &lines);
    lines.Clear();
    o.agent_type = 0;
    const u32 first = DebugDraw(mesh, o, Span<const CrowdAgentView>(), &lines);
    lines.Clear();
    o.agent_type = 1;
    const u32 second = DebugDraw(mesh, o, Span<const CrowdAgentView>(), &lines);
    CHECK(first > 0);
    CHECK(second > 0);
    CHECK(first + second == both);
}
