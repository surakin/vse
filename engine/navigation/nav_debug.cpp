#include "navigation/nav_debug.h"

#include "lang/scalar.h"
#include "navigation/nav_polymesh.h"

namespace vse::nav
{

namespace
{

constexpr u32 kPalette[] = {0xFFC09060u, 0xFF60C060u, 0xFF6060C0u, 0xFFC0C060u,
                            0xFFC060C0u, 0xFF60C0C0u, 0xFF80A0E0u, 0xFFA0E080u};

struct Sink
{
    Vector<spatial::DebugLine>* lines;
    u32 limit;
    u32 added = 0;

    bool Add(const Vec3d& a, const Vec3d& b, u32 color)
    {
        if (added >= limit)
        {
            return false;
        }
        spatial::DebugLine line;
        line.a = a;
        line.b = b;
        line.color = color;
        lines->Push(line);
        ++added;
        return true;
    }
};

Vec3d Up(const Vec3& v, f32 lift)
{
    return Vec3d(static_cast<f64>(v.x), static_cast<f64>(v.y + lift), static_cast<f64>(v.z));
}

void AddCircle(Sink* sink, const Vec3& centre, f32 radius, f32 lift, u32 color)
{
    // Sixteen segments from a fixed table of unit vectors: no trigonometry, the same lines on every machine.
    static const f32 kCos[16] = {1.0f,        0.9238795f,  0.7071068f, 0.3826834f,  0.0f,        -0.3826834f,
                                 -0.7071068f, -0.9238795f, -1.0f,      -0.9238795f, -0.7071068f, -0.3826834f,
                                 0.0f,        0.3826834f,  0.7071068f, 0.9238795f};
    static const f32 kSin[16] = {0.0f,       0.3826834f,  0.7071068f,  0.9238795f,  1.0f,        0.9238795f,
                                 0.7071068f, 0.3826834f,  0.0f,        -0.3826834f, -0.7071068f, -0.9238795f,
                                 -1.0f,      -0.9238795f, -0.7071068f, -0.3826834f};
    for (u32 i = 0; i < 16; ++i)
    {
        const u32 j = (i + 1) % 16;
        const Vec3 a(centre.x + kCos[i] * radius, centre.y, centre.z + kSin[i] * radius);
        const Vec3 b(centre.x + kCos[j] * radius, centre.y, centre.z + kSin[j] * radius);
        if (!sink->Add(Up(a, lift), Up(b, lift), color))
        {
            return;
        }
    }
}

}  // namespace

u32 DebugAreaColor(AreaId area)
{
    switch (area)
    {
    case kAreaGround: return 0xFFB09070u;
    case kAreaWater: return 0xFFE08040u;
    case kAreaRoad: return 0xFF70B0D0u;
    default: return kPalette[area % 8];
    }
}

u32 DebugDraw(const NavMesh& mesh, const NavDebugOptions& options, Span<const CrowdAgentView> agents,
              Vector<spatial::DebugLine>* lines)
{
    Sink sink;
    sink.lines = lines;
    sink.limit = options.max_lines;
    const TileGrid& grid = mesh.Grid();
    const bool all_types = options.agent_type >= mesh.AgentCount();
    // The few lines (links, agents) come first, so a large mesh cannot use the budget up before them.
    if (options.links)
    {
        Vector<u32> ids;
        mesh.OffMeshLinkIds(&ids);
        for (u32 i = 0; i < ids.Size(); ++i)
        {
            NavMesh::OffMeshInfo info;
            if (mesh.OffMeshLinkInfo(ids[i], &info) != Status::Ok || (!all_types && info.agent != options.agent_type))
            {
                continue;
            }
            sink.Add(Up(info.link.start, options.lift), Up(info.link.end, options.lift),
                     info.enabled && info.resolved ? kDebugLinkColor : kDebugLinkOffColor);
        }
    }
    for (usize i = 0; i < agents.Size(); ++i)
    {
        const CrowdAgentView& view = agents[i];
        if (options.agents)
        {
            AddCircle(&sink, view.position, options.agent_radius, options.lift, kDebugAgentColor);
        }
        if (options.velocities)
        {
            sink.Add(Up(view.position, options.lift),
                     Up(Vec3(view.position.x + view.velocity.x, view.position.y + view.velocity.y,
                             view.position.z + view.velocity.z),
                        options.lift),
                     kDebugVelocityColor);
            sink.Add(Up(view.position, options.lift),
                     Up(Vec3(view.position.x + view.desired_velocity.x, view.position.y + view.desired_velocity.y,
                             view.position.z + view.desired_velocity.z),
                        options.lift),
                     kDebugWantedColor);
        }
        if (options.goals && (view.state == CrowdState::Moving || view.state == CrowdState::Waiting))
        {
            sink.Add(Up(view.position, options.lift), Up(view.goal, options.lift), kDebugGoalColor);
        }
    }
    const bool edges = options.polygons || options.portals;
    const bool surface = edges || options.detail || options.tiles;
    for (u32 t = 0; surface && t < grid.TileCount(); ++t)
    {
        const TileCoord coord = grid.CoordOf(t);
        bool box_drawn = !options.tiles;
        for (u32 agent = 0; agent < mesh.AgentCount(); ++agent)
        {
            if (!all_types && options.agent_type != agent)
            {
                continue;
            }
            TileRef ref;
            if (mesh.TileRefAt(agent, coord, &ref) != Status::Ok)
            {
                continue;
            }
            const NavTile* tile = mesh.Tile(ref);
            if (tile == nullptr)
            {
                continue;
            }
            if (!box_drawn)
            {
                // The tile's bounds are the grid's: one box however many agent types have the tile.
                box_drawn = true;
                const Aabb box = grid.TileBounds(coord);
                const Vec3 lo = box.min;
                const Vec3 hi = box.max;
                const Vec3 c[4] = {Vec3(lo.x, lo.y, lo.z), Vec3(hi.x, lo.y, lo.z), Vec3(hi.x, lo.y, hi.z),
                                   Vec3(lo.x, lo.y, hi.z)};
                for (u32 i = 0; i < 4; ++i)
                {
                    sink.Add(Up(c[i], 0.0f), Up(c[(i + 1) % 4], 0.0f), kDebugTileColor);
                }
            }
            for (u32 p = 0; p < tile->polys.Size(); ++p)
            {
                const NavPoly& poly = tile->polys[p];
                for (u32 e = 0; edges && e < poly.count; ++e)
                {
                    const u16 n = poly.neighbors[e];
                    const bool portal = (n & kPortalFlag) != 0 && n != kNoNeighbor;
                    if (n != kNoNeighbor && !portal && n < p)
                    {
                        continue;  // an edge two polygons of the tile share is drawn once, by the lower one
                    }
                    const Vec3& a = tile->verts[poly.verts[e]];
                    const Vec3& b = tile->verts[poly.verts[(e + 1) % poly.count]];
                    if (portal && options.portals)
                    {
                        sink.Add(Up(a, options.lift), Up(b, options.lift), kDebugPortalColor);
                    }
                    else if (options.polygons)
                    {
                        sink.Add(Up(a, options.lift), Up(b, options.lift), DebugAreaColor(poly.area));
                    }
                }
                if (options.detail && p < tile->detail.Size())
                {
                    const DetailPoly& d = tile->detail[p];
                    for (u32 k = 0; k < d.tri_count; ++k)
                    {
                        const DetailTri& tri = tile->detail_tris[d.tri_first + k];
                        const u32 idx[3] = {tri.a, tri.b, tri.c};
                        for (u32 i = 0; i < 3; ++i)
                        {
                            sink.Add(Up(tile->detail_verts[d.vertex_first + idx[i]], options.lift),
                                     Up(tile->detail_verts[d.vertex_first + idx[(i + 1) % 3]], options.lift),
                                     kDebugDetailColor);
                        }
                    }
                }
            }
        }
    }
    return sink.added;
}

}  // namespace vse::nav
