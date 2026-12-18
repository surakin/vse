#include "navigation/nav_blob.h"

#include "algorithm.h"
#include "cstr/mem_ops.h"
#include "lang/scalar.h"
#include "lang/utility.h"
#include "log/assert.h"
#include "navigation/nav_grid2d.h"

namespace vse::nav
{

namespace
{

using namespace grid2d;

constexpr u32 kSectionHeader = 16;
constexpr u32 kSectionAgents = 17;
constexpr u32 kSectionTiles = 18;
constexpr u32 kSectionPayloads = 19;
constexpr u32 kSectionLinks = 20;
constexpr usize kLinkBytes = 48;
constexpr usize kHeaderBytes = 64;
constexpr usize kAgentBytes = 40;
constexpr usize kDirBytes = 24;
constexpr usize kTileHeaderBytes = 32;
constexpr usize kVertBytes = 8;
constexpr usize kPolyBytes = 32;
constexpr usize kDetailPolyBytes = 16;
constexpr usize kDetailVertBytes = 12;
constexpr usize kDetailTriBytes = 4;

void Put32(Vector<byte>* v, u32 x)
{
    v->Push(static_cast<byte>(x & 0xFF));
    v->Push(static_cast<byte>((x >> 8) & 0xFF));
    v->Push(static_cast<byte>((x >> 16) & 0xFF));
    v->Push(static_cast<byte>((x >> 24) & 0xFF));
}

void Put16(Vector<byte>* v, u32 x)
{
    v->Push(static_cast<byte>(x & 0xFF));
    v->Push(static_cast<byte>((x >> 8) & 0xFF));
}

void PutF(Vector<byte>* v, f32 f)
{
    u32 bits = 0;
    MemCopy(&bits, &f, sizeof(bits));
    Put32(v, bits);
}

u32 Get32(const byte* p)
{
    return static_cast<u32>(p[0]) | (static_cast<u32>(p[1]) << 8) | (static_cast<u32>(p[2]) << 16) |
           (static_cast<u32>(p[3]) << 24);
}

u16 Get16(const byte* p)
{
    return static_cast<u16>(static_cast<u32>(p[0]) | (static_cast<u32>(p[1]) << 8));
}

f32 GetF(const byte* p)
{
    const u32 bits = Get32(p);
    f32 f = 0.0f;
    MemCopy(&f, &bits, sizeof(f));
    return f;
}

u32 Checksum(const byte* p, usize n)
{
    u32 h = 2166136261u;
    for (usize i = 0; i < n; ++i)
    {
        h = (h ^ p[i]) * 16777619u;
    }
    return h;
}

usize Align8(usize n)
{
    return (n + 7) & ~static_cast<usize>(7);
}

// The size a payload of these counts must have.
u64 PayloadSize(u32 polys, u32 verts, u32 dpolys, u32 dverts, u32 dtris)
{
    return kTileHeaderBytes + static_cast<u64>(verts) * kVertBytes + static_cast<u64>(polys) * kPolyBytes +
           static_cast<u64>(dpolys) * kDetailPolyBytes + static_cast<u64>(dverts) * kDetailVertBytes +
           static_cast<u64>(dtris) * kDetailTriBytes;
}

void EncodeTile(const TileMesh& m, Vector<byte>* out)
{
    const PolyMesh& pm = m.polys;
    u32 dverts = 0;
    u32 dtris = 0;
    const u32 dpolys = m.detail.PolyCount();
    for (u32 i = 0; i < dpolys; ++i)
    {
        dverts += m.detail.At(i).vertex_count;
        dtris += m.detail.At(i).tri_count;
    }
    Put32(out, pm.PolyCount());
    Put32(out, pm.VertexCount());
    Put32(out, dpolys);
    Put32(out, dverts);
    Put32(out, dtris);
    Put32(out, 0);
    Put32(out, 0);
    Put32(out, 0);
    for (u32 i = 0; i < pm.VertexCount(); ++i)
    {
        const PolyVertex& v = pm.Vertex(i);
        Put16(out, v.x);
        Put16(out, v.y);
        Put16(out, v.z);
        Put16(out, 0);
    }
    for (u32 i = 0; i < pm.PolyCount(); ++i)
    {
        const MeshPoly& p = pm.At(i);
        for (u32 k = 0; k < kMaxPolyVerts; ++k)
        {
            Put16(out, p.verts[k]);
        }
        for (u32 k = 0; k < kMaxPolyVerts; ++k)
        {
            Put16(out, p.neighbors[k]);
        }
        out->Push(p.count);
        out->Push(p.area);
        Put16(out, p.flags);
        Put16(out, p.region);
        Put16(out, 0);
    }
    u32 vfirst = 0;
    u32 tfirst = 0;
    for (u32 i = 0; i < dpolys; ++i)
    {
        const DetailPoly& d = m.detail.At(i);
        Put32(out, vfirst);
        Put32(out, d.vertex_count);
        Put32(out, tfirst);
        Put32(out, d.tri_count);
        vfirst += d.vertex_count;
        tfirst += d.tri_count;
    }
    for (u32 i = 0; i < dpolys; ++i)
    {
        for (const Vec3& v : m.detail.Vertices(i))
        {
            PutF(out, v.x);
            PutF(out, v.y);
            PutF(out, v.z);
        }
    }
    for (u32 i = 0; i < dpolys; ++i)
    {
        for (const DetailTri& t : m.detail.Triangles(i))
        {
            out->Push(t.a);
            out->Push(t.b);
            out->Push(t.c);
            out->Push(0);
        }
    }
}

// Every rule a payload of a tile of `cells` by `cells` must keep; null when it keeps them.
const char* CheckTile(const byte* p, usize size, u32 cells)
{
    if (size < kTileHeaderBytes)
    {
        return "a tile payload is shorter than its header";
    }
    const u32 polys = Get32(p);
    const u32 verts = Get32(p + 4);
    const u32 dpolys = Get32(p + 8);
    const u32 dverts = Get32(p + 12);
    const u32 dtris = Get32(p + 16);
    if (Get32(p + 20) != 0 || Get32(p + 24) != 0 || Get32(p + 28) != 0)
    {
        return "a tile header holds a value this version does not define";
    }
    if (polys > kMaxTilePolys || verts > kMaxTileVerts || (dpolys != 0 && dpolys != polys) ||
        static_cast<u64>(dverts) > static_cast<u64>(polys) * kMaxDetailVerts ||
        static_cast<u64>(dtris) > static_cast<u64>(dverts) * 4)
    {
        return "a tile count is outside its limit";
    }
    if (PayloadSize(polys, verts, dpolys, dverts, dtris) != size)
    {
        return "a tile payload does not have the size its counts give";
    }
    const byte* pv = p + kTileHeaderBytes;
    const byte* pp = pv + static_cast<usize>(verts) * kVertBytes;
    const byte* pd = pp + static_cast<usize>(polys) * kPolyBytes;
    const byte* pdv = pd + static_cast<usize>(dpolys) * kDetailPolyBytes;
    const byte* pdt = pdv + static_cast<usize>(dverts) * kDetailVertBytes;
    for (u32 i = 0; i < verts; ++i)
    {
        const byte* v = pv + static_cast<usize>(i) * kVertBytes;
        if (Get16(v) > cells || Get16(v + 4) > cells || Get16(v + 6) != 0)
        {
            return "a vertex is outside its tile";
        }
    }
    struct V2
    {
        i32 x;
        i32 z;
    };
    for (u32 i = 0; i < polys; ++i)
    {
        const byte* q = pp + static_cast<usize>(i) * kPolyBytes;
        const u32 n = q[24];
        const u32 area = q[25];
        if (n < 3 || n > kMaxPolyVerts || area == kAreaNotWalkable || area >= kMaxAreas || Get16(q + 30) != 0)
        {
            return "a polygon has a corner count or an area outside its limits";
        }
        V2 c[kMaxPolyVerts];
        for (u32 k = 0; k < kMaxPolyVerts; ++k)
        {
            const u32 vi = Get16(q + 2 * k);
            const u32 nb = Get16(q + 12 + 2 * k);
            if (k >= n)
            {
                if (vi != 0 || nb != kNoNeighbor)
                {
                    return "an unused corner slot of a polygon is not empty";
                }
                continue;
            }
            if (vi >= verts)
            {
                return "a polygon names a vertex that does not exist";
            }
            for (u32 j = 0; j < k; ++j)
            {
                if (Get16(q + 2 * j) == vi)
                {
                    return "a polygon uses a vertex twice";
                }
            }
            const byte* v = pv + static_cast<usize>(vi) * kVertBytes;
            c[k] = V2{Get16(v), Get16(v + 4)};
            if (nb == kNoNeighbor)
            {
                continue;
            }
            if ((nb & kPortalFlag) != 0)
            {
                if ((nb & ~(kPortalFlag | 3u)) != 0)
                {
                    return "a portal names a side that does not exist";
                }
                continue;
            }
            if (nb >= polys || nb == i)
            {
                return "a polygon's neighbour is outside the tile or the polygon itself";
            }
        }
        // A portal is an edge on the border of the tile it names: side 0 is x = 0, 1 is z = cells, 2 is x = cells,
        // 3 is z = 0 (what the baker writes).
        for (u32 k = 0; k < n; ++k)
        {
            const u32 nb = Get16(q + 12 + 2 * k);
            if (nb == kNoNeighbor || (nb & kPortalFlag) == 0)
            {
                continue;
            }
            const V2& a = c[k];
            const V2& b = c[(k + 1) % n];
            const u32 side = nb & 3u;
            const bool on_border = side == 0   ? a.x == 0 && b.x == 0
                                   : side == 1 ? a.z == static_cast<i32>(cells) && b.z == static_cast<i32>(cells)
                                   : side == 2 ? a.x == static_cast<i32>(cells) && b.x == static_cast<i32>(cells)
                                               : a.z == 0 && b.z == 0;
            if (!on_border)
            {
                return "a portal is not on the border of the tile it names";
            }
        }
        i64 area2 = 0;
        for (u32 k = 0, j = n - 1; k < n; j = k++)
        {
            area2 += static_cast<i64>(c[k].x) * c[j].z - static_cast<i64>(c[j].x) * c[k].z;
            if (!LeftOn(c[k], c[(k + 1) % n], c[(k + 2) % n]))
            {
                return "a polygon is not convex";
            }
        }
        if (area2 <= 0)
        {
            return "a polygon winds the wrong way";
        }
    }
    // Neighbours are mutual across the same two corners.
    for (u32 i = 0; i < polys; ++i)
    {
        const byte* q = pp + static_cast<usize>(i) * kPolyBytes;
        const u32 n = q[24];
        for (u32 k = 0; k < n; ++k)
        {
            const u32 nb = Get16(q + 12 + 2 * k);
            if (nb == kNoNeighbor || (nb & kPortalFlag) != 0)
            {
                continue;
            }
            const byte* o = pp + static_cast<usize>(nb) * kPolyBytes;
            const u32 on = o[24];
            bool back = false;
            for (u32 f = 0; f < on; ++f)
            {
                back = back || (Get16(o + 12 + 2 * f) == i && Get16(o + 2 * f) == Get16(q + 2 * ((k + 1) % n)) &&
                                Get16(o + 2 * ((f + 1) % on)) == Get16(q + 2 * k));
            }
            if (!back)
            {
                return "a polygon's neighbour does not list it back across the same edge";
            }
        }
    }
    u32 vsum = 0;
    u32 tsum = 0;
    for (u32 i = 0; i < dpolys; ++i)
    {
        const byte* d = pd + static_cast<usize>(i) * kDetailPolyBytes;
        const u32 vf = Get32(d);
        const u32 vc = Get32(d + 4);
        const u32 tf = Get32(d + 8);
        const u32 tc = Get32(d + 12);
        const u32 corners = pp[static_cast<usize>(i) * kPolyBytes + 24];
        if (vf != vsum || tf != tsum || vc < corners || vc > kMaxDetailVerts || static_cast<u64>(vf) + vc > dverts ||
            static_cast<u64>(tf) + tc > dtris)
        {
            return "a polygon's detail ranges are not in order or outside the tile";
        }
        for (u32 t = 0; t < tc; ++t)
        {
            const byte* tri = pdt + static_cast<usize>(tf + t) * kDetailTriBytes;
            if (tri[0] >= vc || tri[1] >= vc || tri[2] >= vc || tri[3] != 0)
            {
                return "a detail triangle names a vertex outside its polygon";
            }
        }
        vsum += vc;
        tsum += tc;
    }
    if (vsum != dverts || tsum != dtris)
    {
        return "the detail ranges do not add up to the tile's totals";
    }
    for (u32 i = 0; i < dverts; ++i)
    {
        const byte* v = pdv + static_cast<usize>(i) * kDetailVertBytes;
        if (!IsFinite(GetF(v)) || !IsFinite(GetF(v + 4)) || !IsFinite(GetF(v + 8)))
        {
            return "a detail vertex is not finite";
        }
    }
    return nullptr;
}

// The grid again from its origin and the tile counts: the far corner is half a tile short of the last tile's end, so
// the rounding up gives the same counts. False when the grid does not come out as described.
bool RebuildGrid(const TileGridDesc& desc, f32 min_x, f32 min_y, f32 min_z, f32 max_y, u32 tiles_x, u32 tiles_z,
                 TileGrid* out)
{
    const f32 width = static_cast<f32>(desc.tile_cells) * desc.cell_size;
    return desc.tile_cells >= 8 && desc.tile_cells <= 512 && IsFinite(width) &&
           TileGrid::Create(Aabb::FromMinMax(Vec3(min_x, min_y, min_z),
                                             Vec3(min_x + (static_cast<f32>(tiles_x) - 0.5f) * width, max_y,
                                                  min_z + (static_cast<f32>(tiles_z) - 0.5f) * width)),
                            desc, out) == Status::Ok &&
           out->TilesX() == tiles_x && out->TilesZ() == tiles_z;
}

struct BlobOrder
{
    u32 agent;
    u32 x;
    u32 z;
    u32 source;
};

Status FromAsset(const asset::Status& s)
{
    if (s.Ok())
    {
        return Status::Ok;
    }
    return (s.Code() == asset::ErrorCode::UnsupportedVersion || s.Code() == asset::ErrorCode::TypeMismatch)
               ? Status::Unsupported
               : Status::Corrupt;
}

}  // namespace

Status WriteBlob(const asset::TypeRegistry& types, asset::ResourceId id, const TileGrid& grid,
                 Span<const NavAgentEntry> agents, Span<const BakedTile> tiles, Vector<byte>* out, u32 target)
{
    return WriteBlob(types, id, grid, agents, tiles, Span<const BlobLink>(), out, target);
}

Status WriteBlob(const asset::TypeRegistry& types, asset::ResourceId id, const TileGrid& grid,
                 Span<const NavAgentEntry> agents, Span<const BakedTile> tiles, Span<const BlobLink> links,
                 Vector<byte>* out, u32 target)
{
    out->Clear();
    if (grid.TileCount() == 0 || agents.Size() == 0 || agents.Size() > kMaxAgentTypes)
    {
        return Status::InvalidParam;
    }
    for (usize i = 0; i < agents.Size(); ++i)
    {
        usize len = 0;
        while (len <= kMaxAgentNameLength && agents[i].name[len] != '\0')
        {
            ++len;
        }
        if (len == 0 || len > kMaxAgentNameLength || Validate(agents[i].agent) != Status::Ok)
        {
            return Status::InvalidParam;
        }
        for (usize k = len; k <= kMaxAgentNameLength; ++k)
        {
            if (agents[i].name[k] != '\0')
            {
                return Status::InvalidParam;
            }
        }
        for (usize j = 0; j < i; ++j)
        {
            usize k = 0;
            while (k <= kMaxAgentNameLength && agents[i].name[k] == agents[j].name[k] && agents[i].name[k] != '\0')
            {
                ++k;
            }
            if (agents[i].name[k] == agents[j].name[k])
            {
                return Status::InvalidParam;
            }
        }
    }
    {
        TileGrid again;
        if (!RebuildGrid(grid.Desc(), grid.Origin().x, grid.Origin().y, grid.Origin().z, grid.MaxY(), grid.TilesX(),
                         grid.TilesZ(), &again))
        {
            return Status::InvalidParam;  // the reader could not rebuild this grid from the header
        }
    }
    if (links.Size() > kMaxOffMeshLinks)
    {
        return Status::InvalidParam;
    }
    Vector<byte> link_bytes;
    for (const BlobLink& l : links)
    {
        if (l.agent >= agents.Size() || Validate(l.link) != Status::Ok)
        {
            return Status::InvalidParam;
        }
        PutF(&link_bytes, l.link.start.x);
        PutF(&link_bytes, l.link.start.y);
        PutF(&link_bytes, l.link.start.z);
        PutF(&link_bytes, l.link.end.x);
        PutF(&link_bytes, l.link.end.y);
        PutF(&link_bytes, l.link.end.z);
        PutF(&link_bytes, l.link.radius);
        Put32(&link_bytes, l.agent);
        link_bytes.Push(static_cast<byte>(l.link.area));
        link_bytes.Push(l.link.two_way ? 1 : 0);
        Put16(&link_bytes, l.link.flags);
        Put32(&link_bytes, l.link.user_id);
        Put32(&link_bytes, 0);
        Put32(&link_bytes, 0);
    }
    Vector<BlobOrder> order;
    for (usize i = 0; i < tiles.Size(); ++i)
    {
        const BakedTile& t = tiles[i];
        if (t.agent >= agents.Size() || !grid.Contains(t.mesh.tile) ||
            (t.mesh.polys.PolyCount() != 0 && (t.mesh.polys.TileCellsX() != grid.Desc().tile_cells ||
                                               t.mesh.polys.TileCellsZ() != grid.Desc().tile_cells)))
        {
            return Status::InvalidParam;
        }
        order.Push(
            BlobOrder{t.agent, static_cast<u32>(t.mesh.tile.x), static_cast<u32>(t.mesh.tile.z), static_cast<u32>(i)});
    }
    if (order.Size() > 1)
    {
        Sort(Span<BlobOrder>(order.Data(), order.Size()),
             [](const BlobOrder& a, const BlobOrder& b)
             {
                 if (a.agent != b.agent)
                 {
                     return a.agent < b.agent;
                 }
                 if (a.z != b.z)
                 {
                     return a.z < b.z;
                 }
                 if (a.x != b.x)
                 {
                     return a.x < b.x;
                 }
                 return a.source < b.source;
             });
    }
    for (usize i = 1; i < order.Size(); ++i)
    {
        if (order[i].agent == order[i - 1].agent && order[i].x == order[i - 1].x && order[i].z == order[i - 1].z)
        {
            return Status::InvalidParam;
        }
    }
    Vector<byte> payloads;
    Vector<byte> dir;
    for (const BlobOrder& e : order)
    {
        Vector<byte> one;
        EncodeTile(tiles[e.source].mesh, &one);
        if (CheckTile(one.Data(), one.Size(), grid.Desc().tile_cells) != nullptr)
        {
            return Status::InvalidParam;
        }
        while (payloads.Size() % 8 != 0)
        {
            payloads.Push(0);
        }
        const usize at = payloads.Size();
        if (at + one.Size() > 0x7FFFFFFFu)
        {
            return Status::Budget;
        }
        Put32(&dir, e.agent);
        Put32(&dir, e.x);
        Put32(&dir, e.z);
        Put32(&dir, static_cast<u32>(at));
        Put32(&dir, static_cast<u32>(one.Size()));
        Put32(&dir, Checksum(one.Data(), one.Size()));
        for (usize k = 0; k < one.Size(); ++k)
        {
            payloads.Push(one[k]);
        }
    }
    Vector<byte> header;
    Put32(&header, grid.Desc().tile_cells);
    Put32(&header, grid.Desc().border_cells);
    PutF(&header, grid.Desc().cell_size);
    PutF(&header, grid.Desc().cell_height);
    PutF(&header, grid.Origin().x);
    PutF(&header, grid.Origin().y);
    PutF(&header, grid.Origin().z);
    PutF(&header, grid.MaxY());
    Put32(&header, grid.TilesX());
    Put32(&header, grid.TilesZ());
    Put32(&header, static_cast<u32>(agents.Size()));
    Put32(&header, static_cast<u32>(order.Size()));
    Put32(&header, static_cast<u32>(links.Size()));
    for (u32 k = 0; k < 3; ++k)
    {
        Put32(&header, 0);
    }
    Vector<byte> agent_bytes;
    for (const NavAgentEntry& a : agents)
    {
        for (usize k = 0; k <= kMaxAgentNameLength; ++k)
        {
            agent_bytes.Push(static_cast<byte>(a.name[k]));
        }
        PutF(&agent_bytes, a.agent.radius);
        PutF(&agent_bytes, a.agent.height);
        PutF(&agent_bytes, a.agent.max_climb);
        PutF(&agent_bytes, a.agent.max_slope_degrees);
        PutF(&agent_bytes, a.agent.max_drop);
        Put32(&agent_bytes, 0);
    }
    asset::BlobWriter writer(types, asset::types::kNavMesh, id, target);
    asset::Status s = writer.AddSection(kSectionHeader, ByteSpan(header.Data(), header.Size()));
    if (s.Ok())
    {
        s = writer.AddSection(kSectionAgents, ByteSpan(agent_bytes.Data(), agent_bytes.Size()));
    }
    if (s.Ok())
    {
        s = writer.AddSection(kSectionTiles, ByteSpan(dir.Data(), dir.Size()));
    }
    if (s.Ok())
    {
        s = writer.AddSection(kSectionPayloads, ByteSpan(payloads.Data(), payloads.Size()));
    }
    if (s.Ok() && links.Size() > 0)
    {
        s = writer.AddSection(kSectionLinks, ByteSpan(link_bytes.Data(), link_bytes.Size()));
    }
    if (s.Ok())
    {
        s = writer.Finish(out);
    }
    if (!s.Ok())
    {
        out->Clear();
        return (s.Code() == asset::ErrorCode::TooLarge || s.Code() == asset::ErrorCode::LimitExceeded)
                   ? Status::Budget
                   : Status::InvalidParam;
    }
    return Status::Ok;
}

const BlobLink& NavBlobView::Link(u32 index) const
{
    ENGINE_ASSERT(index < links_.Size(), "a link index is below LinkCount");
    return links_[index];
}

PolyVertex NavTileView::Vertex(u32 index) const
{
    ENGINE_ASSERT(index < verts_, "a vertex index is below VertexCount");
    const byte* v = base_ + verts_at_ + static_cast<usize>(index) * kVertBytes;
    PolyVertex out;
    out.x = Get16(v);
    out.y = Get16(v + 2);
    out.z = Get16(v + 4);
    return out;
}

MeshPoly NavTileView::Poly(u32 index) const
{
    ENGINE_ASSERT(index < polys_, "a polygon index is below PolyCount");
    const byte* q = base_ + polys_at_ + static_cast<usize>(index) * kPolyBytes;
    MeshPoly p;
    for (u32 k = 0; k < kMaxPolyVerts; ++k)
    {
        p.verts[k] = Get16(q + 2 * k);
        p.neighbors[k] = Get16(q + 12 + 2 * k);
    }
    p.count = q[24];
    p.area = q[25];
    p.flags = Get16(q + 26);
    p.region = Get16(q + 28);
    return p;
}

DetailPoly NavTileView::DetailPolyAt(u32 index) const
{
    ENGINE_ASSERT(index < dpolys_, "a detail polygon index is below DetailPolyCount");
    const byte* d = base_ + dpolys_at_ + static_cast<usize>(index) * kDetailPolyBytes;
    DetailPoly out;
    out.vertex_first = Get32(d);
    out.vertex_count = Get32(d + 4);
    out.tri_first = Get32(d + 8);
    out.tri_count = Get32(d + 12);
    return out;
}

Vec3 NavTileView::DetailVertex(u32 index) const
{
    ENGINE_ASSERT(index < dverts_, "a detail vertex index is below the tile's count");
    const byte* v = base_ + dverts_at_ + static_cast<usize>(index) * kDetailVertBytes;
    return Vec3(GetF(v), GetF(v + 4), GetF(v + 8));
}

DetailTri NavTileView::DetailTriangle(u32 index) const
{
    ENGINE_ASSERT(index < dtris_, "a detail triangle index is below the tile's count");
    const byte* t = base_ + dtris_at_ + static_cast<usize>(index) * kDetailTriBytes;
    DetailTri out;
    out.a = t[0];
    out.b = t[1];
    out.c = t[2];
    return out;
}

const NavAgentEntry& NavBlobView::Agent(u32 index) const
{
    ENGINE_ASSERT(index < agents_.Size(), "an agent index is below AgentCount");
    return agents_[index];
}

u32 NavBlobView::TileAgent(u32 index) const
{
    ENGINE_ASSERT(index < tile_count_, "a tile index is below TileCount");
    return Get32(DirectoryBase() + static_cast<usize>(index) * kDirBytes);
}

const byte* NavBlobView::DirectoryBase() const
{
    if (ranged_)
    {
        return meta_dir_.Data();
    }
    return bytes_ ? bytes_->Bytes().Data() + directory_ : nullptr;
}

u64 NavBlobView::TileByteOffset(u32 index) const
{
    ENGINE_ASSERT(index < tile_count_, "a tile index is below TileCount");
    const u64 base = ranged_ ? payload_base_ : static_cast<u64>(payloads_);
    return base + Get32(DirectoryBase() + static_cast<usize>(index) * kDirBytes + 12);
}

u32 NavBlobView::TilePayloadBytes(u32 index) const
{
    ENGINE_ASSERT(index < tile_count_, "a tile index is below TileCount");
    return Get32(DirectoryBase() + static_cast<usize>(index) * kDirBytes + 16);
}

TileCoord NavBlobView::TileAt(u32 index) const
{
    ENGINE_ASSERT(index < tile_count_, "a tile index is below TileCount");
    const byte* d = DirectoryBase() + static_cast<usize>(index) * kDirBytes;
    return TileCoord{static_cast<i32>(Get32(d + 4)), static_cast<i32>(Get32(d + 8))};
}

u32 NavBlobView::FindTile(u32 agent, TileCoord tile) const
{
    u32 lo = 0;
    u32 hi = tile_count_;
    const byte* base = DirectoryBase();
    while (lo < hi)
    {
        const u32 mid = lo + (hi - lo) / 2;
        const byte* d = base + static_cast<usize>(mid) * kDirBytes;
        const u32 a = Get32(d);
        const u32 x = Get32(d + 4);
        const u32 z = Get32(d + 8);
        const u32 tx = static_cast<u32>(tile.x);
        const u32 tz = static_cast<u32>(tile.z);
        if (tile.x < 0 || tile.z < 0)
        {
            return kNoTile;
        }
        if (a == agent && x == tx && z == tz)
        {
            return mid;
        }
        const bool less = a != agent ? a < agent : (z != tz ? z < tz : x < tx);
        if (less)
        {
            lo = mid + 1;
        }
        else
        {
            hi = mid;
        }
    }
    return kNoTile;
}

NavTileView NavBlobView::Tile(u32 index) const
{
    ENGINE_ASSERT(index < tile_count_, "a tile index is below TileCount");
    ENGINE_ASSERT(!ranged_, "a ranged view has no tiles in memory: use ReadTile");
    const byte* all = bytes_->Bytes().Data();
    const byte* d = all + directory_ + static_cast<usize>(index) * kDirBytes;
    return TileViewAt(all + payloads_ + Get32(d + 12));
}

NavTileView NavBlobView::TileViewAt(const byte* p)
{
    NavTileView v;
    v.base_ = p;
    v.polys_ = Get32(p);
    v.verts_ = Get32(p + 4);
    v.dpolys_ = Get32(p + 8);
    v.dverts_ = Get32(p + 12);
    v.dtris_ = Get32(p + 16);
    v.verts_at_ = kTileHeaderBytes;
    v.polys_at_ = v.verts_at_ + v.verts_ * static_cast<u32>(kVertBytes);
    v.dpolys_at_ = v.polys_at_ + v.polys_ * static_cast<u32>(kPolyBytes);
    v.dverts_at_ = v.dpolys_at_ + v.dpolys_ * static_cast<u32>(kDetailPolyBytes);
    v.dtris_at_ = v.dverts_at_ + v.dverts_ * static_cast<u32>(kDetailVertBytes);
    return v;
}

Status NavBlobView::ReadTile(asset::ResourceReader* reader, u32 index, Vector<byte>* storage, NavTileView* out) const
{
    storage->Clear();
    *out = NavTileView();
    if ((ranged_ && reader == nullptr) || index >= tile_count_)
    {
        return Status::InvalidParam;
    }
    const byte* d = DirectoryBase() + static_cast<usize>(index) * kDirBytes;
    const u32 offset = Get32(d + 12);
    const u32 size = Get32(d + 16);
    if (ranged_)
    {
        storage->Resize(size);
        if (!reader->ReadAt(payload_base_ + offset, storage->Data(), size).Ok())
        {
            storage->Clear();
            return Status::Corrupt;
        }
    }
    else
    {
        const byte* all = bytes_->Bytes().Data();
        storage->Resize(size);
        MemCopy(storage->Data(), all + payloads_ + offset, size);
    }
    if (Checksum(storage->Data(), size) != Get32(d + 20) ||
        CheckTile(storage->Data(), size, grid_.Desc().tile_cells) != nullptr)
    {
        storage->Clear();
        return Status::Corrupt;
    }
    *out = TileViewAt(storage->Data());
    return Status::Ok;
}

Status NavBlobView::Open(const SharedBytesPtr& bytes, const asset::TypeRegistry& types)
{
    *this = NavBlobView();
    if (!bytes)
    {
        return Status::InvalidParam;
    }
    const ByteSpan data = bytes->Bytes();
    asset::BlobReader blob;
    Status st = FromAsset(blob.Open(data, types));
    if (st != Status::Ok)
    {
        return st;
    }
    if (blob.Type() != asset::types::kNavMesh)
    {
        return Status::Unsupported;
    }
    ByteSpan head;
    ByteSpan agent_bytes;
    ByteSpan dir;
    ByteSpan payloads;
    if (!blob.FindSection(kSectionHeader, &head) || head.Size() != kHeaderBytes ||
        !blob.FindSection(kSectionAgents, &agent_bytes) || !blob.FindSection(kSectionTiles, &dir) ||
        !blob.FindSection(kSectionPayloads, &payloads))
    {
        return Status::Corrupt;
    }
    st = Build(head, agent_bytes, dir, payloads.Data(), payloads.Size(), blob.Id(), &blob);
    if (st != Status::Ok)
    {
        return st;
    }
    bytes_ = bytes;
    directory_ = static_cast<usize>(dir.Data() - data.Data());
    payloads_ = static_cast<usize>(payloads.Data() - data.Data());
    return Status::Ok;
}

Status NavBlobView::Build(ByteSpan head, ByteSpan agent_bytes, ByteSpan dir, const byte* payloads, u64 payload_size,
                          asset::ResourceId id, const asset::BlobReader* blob, ByteSpan link_section_in)
{
    const byte* h = head.Data();
    TileGridDesc desc;
    desc.tile_cells = Get32(h);
    desc.border_cells = Get32(h + 4);
    desc.cell_size = GetF(h + 8);
    desc.cell_height = GetF(h + 12);
    const f32 min_x = GetF(h + 16);
    const f32 min_y = GetF(h + 20);
    const f32 min_z = GetF(h + 24);
    const f32 max_y = GetF(h + 28);
    const u32 tiles_x = Get32(h + 32);
    const u32 tiles_z = Get32(h + 36);
    const u32 agent_count = Get32(h + 40);
    const u32 tile_count = Get32(h + 44);
    const u32 link_count = Get32(h + 48);
    for (u32 k = 52; k < 64; k += 4)
    {
        if (Get32(h + k) != 0)
        {
            return Status::Corrupt;
        }
    }
    if (link_count > kMaxOffMeshLinks)
    {
        return Status::Corrupt;
    }
    if (agent_count == 0 || agent_count > kMaxAgentTypes || tiles_x == 0 || tiles_z == 0 || tiles_x > 65535 ||
        tiles_z > 65535 || !IsFinite(min_x) || !IsFinite(min_y) || !IsFinite(min_z) || !IsFinite(max_y) ||
        max_y < min_y)
    {
        return Status::Corrupt;
    }
    TileGrid grid;
    if (!RebuildGrid(desc, min_x, min_y, min_z, max_y, tiles_x, tiles_z, &grid))
    {
        return Status::Corrupt;
    }
    if (agent_bytes.Size() != static_cast<usize>(agent_count) * kAgentBytes ||
        dir.Size() != static_cast<usize>(tile_count) * kDirBytes ||
        static_cast<u64>(tile_count) > static_cast<u64>(agent_count) * tiles_x * tiles_z)
    {
        return Status::Corrupt;
    }
    Vector<NavAgentEntry> agents;
    for (u32 i = 0; i < agent_count; ++i)
    {
        const byte* a = agent_bytes.Data() + static_cast<usize>(i) * kAgentBytes;
        NavAgentEntry e;
        usize len = 0;
        while (len <= kMaxAgentNameLength && a[len] != 0)
        {
            e.name[len] = static_cast<char>(a[len]);
            ++len;
        }
        if (len == 0 || len > kMaxAgentNameLength)
        {
            return Status::Corrupt;
        }
        for (usize k = len; k <= kMaxAgentNameLength; ++k)
        {
            if (a[k] != 0)
            {
                return Status::Corrupt;
            }
        }
        e.agent.radius = GetF(a + 16);
        e.agent.height = GetF(a + 20);
        e.agent.max_climb = GetF(a + 24);
        e.agent.max_slope_degrees = GetF(a + 28);
        e.agent.max_drop = GetF(a + 32);
        if (Get32(a + 36) != 0 || Validate(e.agent) != Status::Ok)
        {
            return Status::Corrupt;
        }
        for (u32 j = 0; j < i; ++j)
        {
            usize k = 0;
            while (k <= kMaxAgentNameLength && e.name[k] == agents[j].name[k] && e.name[k] != '\0')
            {
                ++k;
            }
            if (e.name[k] == agents[j].name[k])
            {
                return Status::Corrupt;
            }
        }
        agents.Push(e);
    }
    usize next = 0;
    u32 pa = 0;
    u32 pz = 0;
    u32 px = 0;
    for (u32 i = 0; i < tile_count; ++i)
    {
        const byte* d = dir.Data() + static_cast<usize>(i) * kDirBytes;
        const u32 a = Get32(d);
        const u32 x = Get32(d + 4);
        const u32 z = Get32(d + 8);
        const u32 offset = Get32(d + 12);
        const u32 size = Get32(d + 16);
        if (a >= agent_count || x >= tiles_x || z >= tiles_z)
        {
            return Status::Corrupt;
        }
        if (i > 0 && !(a != pa ? a > pa : (z != pz ? z > pz : x > px)))
        {
            return Status::Corrupt;  // not strictly sorted: a repeat or a bad order
        }
        pa = a;
        pz = z;
        px = x;
        if (offset != Align8(next) || static_cast<u64>(offset) + size > payload_size)
        {
            return Status::Corrupt;
        }
        if (payloads != nullptr)
        {
            for (usize k = next; k < offset; ++k)
            {
                if (payloads[k] != 0)
                {
                    return Status::Corrupt;
                }
            }
            const byte* body = payloads + offset;
            if (Checksum(body, size) != Get32(d + 20) || CheckTile(body, size, desc.tile_cells) != nullptr)
            {
                return Status::Corrupt;
            }
        }
        next = static_cast<usize>(offset) + size;
    }
    if (next != payload_size)
    {
        return Status::Corrupt;
    }
    Vector<BlobLink> links;
    ByteSpan link_section = link_section_in;
    bool has_links = link_section_in.Size() != 0;
    if (blob != nullptr)
    {
        has_links = blob->FindSection(kSectionLinks, &link_section);
    }
    if (has_links != (link_count > 0) ||
        (has_links && link_section.Size() != static_cast<usize>(link_count) * kLinkBytes))
    {
        return Status::Corrupt;
    }
    for (u32 i = 0; i < link_count; ++i)
    {
        const byte* d = link_section.Data() + static_cast<usize>(i) * kLinkBytes;
        BlobLink l;
        l.link.start = Vec3(GetF(d), GetF(d + 4), GetF(d + 8));
        l.link.end = Vec3(GetF(d + 12), GetF(d + 16), GetF(d + 20));
        l.link.radius = GetF(d + 24);
        l.agent = Get32(d + 28);
        l.link.area = d[32];
        l.link.two_way = d[33] == 1;
        l.link.flags = static_cast<u16>(d[34] | (d[35] << 8));
        l.link.user_id = Get32(d + 36);
        if (d[33] > 1 || Get32(d + 40) != 0 || Get32(d + 44) != 0 || l.agent >= agent_count ||
            Validate(l.link) != Status::Ok)
        {
            return Status::Corrupt;
        }
        links.Push(l);
    }
    links_ = Move(links);
    id_ = id;
    grid_ = grid;
    agents_ = Move(agents);
    tile_count_ = tile_count;
    return Status::Ok;
}

Status NavBlobView::OpenRanged(asset::ResourceReader* reader, const asset::TypeRegistry& types)
{
    *this = NavBlobView();
    if (reader == nullptr)
    {
        return Status::InvalidParam;
    }
    const u64 total = reader->Size();
    if (total < asset::kBlobHeaderBytes)
    {
        return Status::Corrupt;
    }
    byte first[asset::kBlobHeaderBytes];
    if (!reader->ReadAt(0, first, asset::kBlobHeaderBytes).Ok())
    {
        return Status::Corrupt;
    }
    asset::BlobHeaderInfo info;
    Status st = FromAsset(asset::PeekBlobHeader(ByteSpan(first, asset::kBlobHeaderBytes), &info));
    if (st != Status::Ok)
    {
        return st;
    }
    asset::TypeInfo type_info;
    if (info.type != asset::types::kNavMesh)
    {
        return Status::Unsupported;
    }
    if (!types.Find(info.type, &type_info) || type_info.current_version != info.type_version)
    {
        return Status::Unsupported;
    }
    const u32 section_count = Get32(first + 32);
    if (info.total_size != total || Get32(first + 36) != 0 || Get32(first + 28) != 0 || section_count < 1 ||
        section_count > asset::kMaxUserSections + 1)
    {
        return Status::Corrupt;
    }
    Vector<byte> table;
    table.Resize(static_cast<usize>(section_count) * asset::kSectionEntryBytes);
    if (asset::kBlobHeaderBytes + table.Size() > total ||
        !reader->ReadAt(asset::kBlobHeaderBytes, table.Data(), table.Size()).Ok())
    {
        return Status::Corrupt;
    }
    struct Part
    {
        u32 id;
        u64 offset = 0;
        u64 size = 0;
        bool found = false;
    };
    Part parts[5] = {{kSectionHeader}, {kSectionAgents}, {kSectionTiles}, {kSectionPayloads}, {kSectionLinks}};
    u32 previous = 0;
    for (u32 i = 0; i < section_count; ++i)
    {
        const byte* e = table.Data() + static_cast<usize>(i) * asset::kSectionEntryBytes;
        const u32 id = Get32(e);
        const u64 offset = static_cast<u64>(Get32(e + 8)) | (static_cast<u64>(Get32(e + 12)) << 32);
        const u64 size = static_cast<u64>(Get32(e + 16)) | (static_cast<u64>(Get32(e + 20)) << 32);
        if (Get32(e + 4) != 0 || (i != 0 && id <= previous) || offset > total || size > total - offset ||
            offset % asset::kSectionAlignment != 0)
        {
            return Status::Corrupt;
        }
        previous = id;
        for (Part& part : parts)
        {
            if (part.id == id)
            {
                part.offset = offset;
                part.size = size;
                part.found = true;
            }
        }
    }
    if (!parts[0].found || !parts[1].found || !parts[2].found || !parts[3].found || parts[0].size != kHeaderBytes ||
        parts[1].size > total || parts[2].size > total || parts[4].size > total)
    {
        return Status::Corrupt;
    }
    Vector<byte> head;
    Vector<byte> agents;
    Vector<byte> dir;
    Vector<byte> links;
    head.Resize(static_cast<usize>(parts[0].size));
    agents.Resize(static_cast<usize>(parts[1].size));
    dir.Resize(static_cast<usize>(parts[2].size));
    links.Resize(parts[4].found ? static_cast<usize>(parts[4].size) : 0);
    if (!reader->ReadAt(parts[0].offset, head.Data(), head.Size()).Ok() ||
        (agents.Size() != 0 && !reader->ReadAt(parts[1].offset, agents.Data(), agents.Size()).Ok()) ||
        (dir.Size() != 0 && !reader->ReadAt(parts[2].offset, dir.Data(), dir.Size()).Ok()) ||
        (links.Size() != 0 && !reader->ReadAt(parts[4].offset, links.Data(), links.Size()).Ok()))
    {
        return Status::Corrupt;
    }
    st = Build(ByteSpan(head.Data(), head.Size()), ByteSpan(agents.Data(), agents.Size()),
               ByteSpan(dir.Data(), dir.Size()), nullptr, parts[3].size, info.id, nullptr,
               ByteSpan(links.Data(), links.Size()));
    if (st != Status::Ok)
    {
        *this = NavBlobView();
        return st;
    }
    meta_dir_ = Move(dir);
    ranged_ = true;
    payload_base_ = parts[3].offset;
    return Status::Ok;
}

}  // namespace vse::nav
