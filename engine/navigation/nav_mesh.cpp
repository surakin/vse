#include "navigation/nav_mesh.h"

#include "algorithm.h"
#include "containers/hash.h"
#include "cstr/mem_ops.h"
#include "lang/scalar.h"
#include "lang/utility.h"
#include "log/assert.h"
#include "navigation/nav_math.h"

namespace vse::nav
{

namespace
{

// The tile a baked mesh is, read like a blob's tile view: the detail tables are flattened in polygon order.
class MeshReader
{
public:
    explicit MeshReader(const TileMesh& mesh) : mesh_(mesh)
    {
        u32 vfirst = 0;
        u32 tfirst = 0;
        for (u32 i = 0; i < mesh.detail.PolyCount(); ++i)
        {
            DetailPoly d = mesh.detail.At(i);
            d.vertex_first = vfirst;
            d.tri_first = tfirst;
            vfirst += d.vertex_count;
            tfirst += d.tri_count;
            polys_.Push(d);
            for (const Vec3& v : mesh.detail.Vertices(i))
            {
                verts_.Push(v);
            }
            for (const DetailTri& t : mesh.detail.Triangles(i))
            {
                tris_.Push(t);
            }
        }
    }
    u32 PolyCount() const { return mesh_.polys.PolyCount(); }
    u32 VertexCount() const { return mesh_.polys.VertexCount(); }
    u32 DetailPolyCount() const { return static_cast<u32>(polys_.Size()); }
    PolyVertex Vertex(u32 i) const { return mesh_.polys.Vertex(i); }
    MeshPoly Poly(u32 i) const { return mesh_.polys.At(i); }
    DetailPoly DetailPolyAt(u32 i) const { return polys_[i]; }
    Vec3 DetailVertex(u32 i) const { return verts_[i]; }
    DetailTri DetailTriangle(u32 i) const { return tris_[i]; }

private:
    const TileMesh& mesh_;
    Vector<DetailPoly> polys_;
    Vector<Vec3> verts_;
    Vector<DetailTri> tris_;
};

constexpr f32 kInsideSlack = 1.0e-4f;

u32 NextSalt(u32 salt)
{
    return salt >= kMaxSalt ? 1u : salt + 1u;
}

// The height of the detail surface of a polygon at a place; false when no detail triangle holds it.
bool DetailHeightAt(const NavTile& tile, u32 poly, f32 x, f32 z, f32* y)
{
    if (poly >= tile.detail.Size())
    {
        return false;
    }
    const DetailPoly& d = tile.detail[poly];
    for (u32 k = 0; k < d.tri_count; ++k)
    {
        const DetailTri& t = tile.detail_tris[d.tri_first + k];
        const Vec3& a = tile.detail_verts[d.vertex_first + t.a];
        const Vec3& b = tile.detail_verts[d.vertex_first + t.b];
        const Vec3& c = tile.detail_verts[d.vertex_first + t.c];
        const f32 area = (b.x - a.x) * (c.z - a.z) - (c.x - a.x) * (b.z - a.z);
        if (area == 0.0f)
        {
            continue;
        }
        const f32 wa = ((b.x - x) * (c.z - z) - (c.x - x) * (b.z - z)) / area;
        const f32 wb = ((x - a.x) * (c.z - a.z) - (c.x - a.x) * (z - a.z)) / area;
        const f32 wc = 1.0f - wa - wb;
        if (wa < -kInsideSlack || wb < -kInsideSlack || wc < -kInsideSlack)
        {
            continue;
        }
        *y = wa * a.y + wb * b.y + wc * c.y;
        return true;
    }
    return false;
}

// The height of a polygon without detail: the fan of its corners.
bool FanHeightAt(const NavTile& tile, const NavPoly& p, f32 x, f32 z, f32* y)
{
    const Vec3& a = tile.verts[p.verts[0]];
    for (u32 i = 1; i + 1 < p.count; ++i)
    {
        const Vec3& b = tile.verts[p.verts[i]];
        const Vec3& c = tile.verts[p.verts[i + 1]];
        const f32 area = (b.x - a.x) * (c.z - a.z) - (c.x - a.x) * (b.z - a.z);
        if (area == 0.0f)
        {
            continue;
        }
        const f32 wa = ((b.x - x) * (c.z - z) - (c.x - x) * (b.z - z)) / area;
        const f32 wb = ((x - a.x) * (c.z - a.z) - (c.x - a.x) * (z - a.z)) / area;
        const f32 wc = 1.0f - wa - wb;
        if (wa < -kInsideSlack || wb < -kInsideSlack || wc < -kInsideSlack)
        {
            continue;
        }
        *y = wa * a.y + wb * b.y + wc * c.y;
        return true;
    }
    return false;
}

void Corners(const NavTile& tile, const NavPoly& p, Vec3* out)
{
    for (u32 i = 0; i < p.count; ++i)
    {
        out[i] = tile.verts[p.verts[i]];
    }
}

// The surface height over a point known to be over the polygon; never fails (the nearest corner's height is the last
// resort).
f32 SurfaceHeight(const NavTile& tile, u32 poly_index, const Vec3& pos)
{
    const NavPoly& p = tile.polys[poly_index];
    f32 y = 0.0f;
    if (DetailHeightAt(tile, poly_index, pos.x, pos.z, &y) || FanHeightAt(tile, p, pos.x, pos.z, &y))
    {
        return y;
    }
    f32 best = 0.0f;
    f32 best_d = 0.0f;
    for (u32 i = 0; i < p.count; ++i)
    {
        const Vec3& v = tile.verts[p.verts[i]];
        const f32 d = DistanceSquaredXZ(v, pos);
        if (i == 0 || d < best_d)
        {
            best_d = d;
            best = v.y;
        }
    }
    return best;
}

}  // namespace

Status NavMesh::Init(const TileGrid& grid, Span<const AgentType> agents)
{
    // `grid` and `agents` may belong to this mesh: copy before the reset.
    const TileGrid grid_copy = grid;
    Vector<AgentType> agent_copy;
    for (const AgentType& a : agents)
    {
        agent_copy.Push(a);
    }
    *this = NavMesh();
    return InitFrom(grid_copy, Span<const AgentType>(agent_copy.Data(), agent_copy.Size()));
}

Status NavMesh::InitFrom(const TileGrid& grid, Span<const AgentType> agents)
{
    if (grid.TileCount() == 0 || agents.Size() == 0 || agents.Size() > kMaxAgentTypes)
    {
        return Status::InvalidParam;
    }
    for (const AgentType& a : agents)
    {
        if (Validate(a) != Status::Ok)
        {
            return Status::InvalidParam;
        }
    }
    if (static_cast<u64>(grid.TileCount()) * agents.Size() > kMaxTiles)
    {
        return Status::Budget;
    }
    grid_ = grid;
    for (const AgentType& a : agents)
    {
        agents_.Push(a);
    }
    slots_.Resize(static_cast<usize>(grid.TileCount()) * agents.Size());
    return Status::Ok;
}

Status NavMesh::LoadBlob(const NavBlobView& view)
{
    if (view.IsRanged())
    {
        return Status::InvalidParam;  // its tiles are not in memory: `TileStreamer` loads them
    }
    Vector<AgentType> agents;
    for (u32 i = 0; i < view.AgentCount(); ++i)
    {
        agents.Push(view.Agent(i).agent);
    }
    Status s = Init(view.Grid(), Span<const AgentType>(agents.Data(), agents.Size()));
    if (s != Status::Ok)
    {
        return s;
    }
    for (u32 i = 0; i < view.TileCount() && s == Status::Ok; ++i)
    {
        s = AddFrom(view.TileAgent(i), view.Tile(i), view.TileAt(i), nullptr, false);
    }
    if (s != Status::Ok)
    {
        *this = NavMesh();
        return s;
    }
    for (u32 i = 0; i < slots_.Size(); ++i)
    {
        Relink(i);
    }
    for (u32 i = 0; i < view.LinkCount(); ++i)
    {
        const BlobLink& l = view.Link(i);
        if (l.agent >= agents_.Size() || AddLinkEntry(l.agent, l.link, nullptr) != Status::Ok)
        {
            *this = NavMesh();
            return Status::Corrupt;
        }
    }
    Refresh();
    for (const LinkEntry& e : links_)
    {
        if (!e.resolved)
        {
            *this = NavMesh();
            return Status::Corrupt;  // a link of the blob that lands on nothing
        }
    }
    return Status::Ok;
}

Status NavMesh::AddTile(u32 agent, const TileMesh& mesh, TileRef* out)
{
    if (mesh.polys.PolyCount() != 0 &&
        (mesh.polys.TileCellsX() != grid_.Desc().tile_cells || mesh.polys.TileCellsZ() != grid_.Desc().tile_cells))
    {
        return Status::InvalidParam;  // baked on a grid of another tile size
    }
    return AddFrom(agent, MeshReader(mesh), mesh.tile, out, true);
}

Status NavMesh::AddTileView(u32 agent, const NavTileView& view, TileCoord coord, TileRef* out)
{
    return AddFrom(agent, view, coord, out, true);
}

u32 NavMesh::SlotIndex(u32 agent, TileCoord coord) const
{
    const u32 index = grid_.IndexOf(coord);
    if (agent >= agents_.Size() || index == 0xFFFFFFFFu)
    {
        return 0xFFFFFFFFu;
    }
    return agent * grid_.TileCount() + index;
}

template <class Reader>
Status NavMesh::AddFrom(u32 agent, const Reader& reader, TileCoord coord, TileRef* out, bool update)
{
    const u32 slot_index = SlotIndex(agent, coord);
    if (slot_index == 0xFFFFFFFFu)
    {
        return Status::InvalidParam;
    }
    const u32 polys = reader.PolyCount();
    const u32 verts = reader.VertexCount();
    if (polys > kMaxTilePolys || verts > kMaxTileVerts)
    {
        return Status::InvalidParam;
    }
    NavTile tile;
    tile.coord = coord;
    tile.agent = agent;
    const Vec3 low = grid_.TileBounds(coord).min;
    const f32 base_y = grid_.Origin().y;
    const f32 cell = grid_.Desc().cell_size;
    const f32 vox = grid_.Desc().cell_height;
    for (u32 i = 0; i < verts; ++i)
    {
        const PolyVertex v = reader.Vertex(i);
        if (v.x > grid_.Desc().tile_cells || v.z > grid_.Desc().tile_cells)
        {
            return Status::InvalidParam;  // a tile of another size
        }
        tile.cells.Push(v);
        tile.verts.Push(Vec3(low.x + static_cast<f32>(v.x) * cell, base_y + static_cast<f32>(v.y) * vox,
                             low.z + static_cast<f32>(v.z) * cell));
    }
    const u32 dpolys = reader.DetailPolyCount();
    if (dpolys != 0 && dpolys != polys)
    {
        return Status::InvalidParam;
    }
    u32 dverts = 0;
    u32 dtris = 0;
    for (u32 i = 0; i < dpolys; ++i)
    {
        const DetailPoly d = reader.DetailPolyAt(i);
        tile.detail.Push(d);
        dverts += d.vertex_count;
        dtris += d.tri_count;
    }
    for (u32 i = 0; i < dverts; ++i)
    {
        tile.detail_verts.Push(reader.DetailVertex(i));
    }
    for (u32 i = 0; i < dtris; ++i)
    {
        tile.detail_tris.Push(reader.DetailTriangle(i));
    }
    for (u32 i = 0; i < polys; ++i)
    {
        const MeshPoly m = reader.Poly(i);
        NavPoly p;
        if (m.count < 3 || m.count > kMaxPolyVerts)
        {
            return Status::InvalidParam;
        }
        for (u32 k = 0; k < kMaxPolyVerts; ++k)
        {
            p.verts[k] = m.verts[k];
            p.neighbors[k] = m.neighbors[k];
            if (k < m.count &&
                (m.verts[k] >= verts ||
                 (m.neighbors[k] != kNoNeighbor && (m.neighbors[k] & kPortalFlag) == 0 && m.neighbors[k] >= polys)))
            {
                return Status::InvalidParam;
            }
        }
        p.count = m.count;
        p.area = m.area;
        p.flags = m.flags;
        p.region = m.region;
        p.low = tile.verts[m.verts[0]];
        p.high = p.low;
        for (u32 k = 1; k < m.count; ++k)
        {
            const Vec3& v = tile.verts[m.verts[k]];
            p.low = Vec3(Min(p.low.x, v.x), Min(p.low.y, v.y), Min(p.low.z, v.z));
            p.high = Vec3(Max(p.high.x, v.x), Max(p.high.y, v.y), Max(p.high.z, v.z));
        }
        if (dpolys != 0)
        {
            const DetailPoly& d = tile.detail[i];
            if (static_cast<u64>(d.vertex_first) + d.vertex_count > dverts ||
                static_cast<u64>(d.tri_first) + d.tri_count > dtris)
            {
                return Status::InvalidParam;
            }
            for (u32 k = 0; k < d.vertex_count; ++k)
            {
                const Vec3& v = tile.detail_verts[d.vertex_first + k];
                p.low = Vec3(Min(p.low.x, v.x), Min(p.low.y, v.y), Min(p.low.z, v.z));
                p.high = Vec3(Max(p.high.x, v.x), Max(p.high.y, v.y), Max(p.high.z, v.z));
            }
            for (u32 k = 0; k < d.tri_count; ++k)
            {
                const DetailTri& t = tile.detail_tris[d.tri_first + k];
                if (t.a >= d.vertex_count || t.b >= d.vertex_count || t.c >= d.vertex_count)
                {
                    return Status::InvalidParam;
                }
            }
        }
        tile.polys.Push(p);
    }
    Slot& slot = slots_[slot_index];
    if (!slot.present)
    {
        ++tile_count_;
    }
    slot.salt = NextSalt(slot.salt);
    ++slot.stamp;
    slot.present = true;
    slot.tile = Move(tile);
    ++revision_;
    if (update)
    {
        RelinkAround(agent, coord);
        RefreshOrDefer();
    }
    if (out != nullptr)
    {
        TileRef::Make(slot.salt, slot_index, out);
    }
    return Status::Ok;
}

template Status NavMesh::AddFrom<NavTileView>(u32, const NavTileView&, TileCoord, TileRef*, bool);

Status NavMesh::RemoveTile(u32 agent, TileCoord coord)
{
    const u32 slot_index = SlotIndex(agent, coord);
    if (slot_index == 0xFFFFFFFFu)
    {
        return Status::InvalidParam;
    }
    Slot& slot = slots_[slot_index];
    if (!slot.present)
    {
        return Status::NotFound;
    }
    slot.present = false;
    ++slot.stamp;
    slot.salt = NextSalt(slot.salt);
    slot.tile = NavTile();
    --tile_count_;
    ++revision_;
    RelinkAround(agent, coord);
    RefreshOrDefer();
    return Status::Ok;
}

void NavMesh::RefreshOrDefer()
{
    if (batch_ > 0)
    {
        dirty_ = true;
        return;
    }
    Refresh();
}

void NavMesh::EndBatch()
{
    ENGINE_ASSERT(batch_ > 0, "EndBatch ends a batch that BeginBatch started");
    --batch_;
    if (batch_ == 0 && dirty_)
    {
        dirty_ = false;
        Refresh();
    }
}

Status NavMesh::SetTileKnown(u32 agent, TileCoord coord, bool known)
{
    const u32 index = SlotIndex(agent, coord);
    if (index == 0xFFFFFFFFu)
    {
        return Status::InvalidParam;
    }
    slots_[index].known = known;
    return Status::Ok;
}

bool NavMesh::IsTileMissing(u32 agent, TileCoord coord) const
{
    const u32 index = SlotIndex(agent, coord);
    return index != 0xFFFFFFFFu && slots_[index].known && !slots_[index].present;
}

usize NavMesh::TileBytes(u32 agent, TileCoord coord) const
{
    const u32 index = SlotIndex(agent, coord);
    return (index != 0xFFFFFFFFu && slots_[index].present) ? slots_[index].tile.Bytes() : 0;
}

usize NavTile::Bytes() const
{
    return sizeof(NavTile) + verts.Size() * sizeof(Vec3) + cells.Size() * sizeof(PolyVertex) +
           polys.Size() * sizeof(NavPoly) + links.Size() * sizeof(NavLink) + off_conns.Size() * sizeof(NavOffMeshConn) +
           detail.Size() * sizeof(DetailPoly) + detail_verts.Size() * sizeof(Vec3) +
           detail_tris.Size() * sizeof(DetailTri) +
           polys.Size() * sizeof(u32);  // the component of each polygon, which a batch fills in at its end
}

const AgentType& NavMesh::Agent(u32 index) const
{
    ENGINE_ASSERT(index < agents_.Size(), "an agent index is below AgentCount");
    return agents_[index];
}

u32 NavMesh::PolyCount() const
{
    u32 n = 0;
    for (const Slot& s : slots_)
    {
        n += s.present ? static_cast<u32>(s.tile.polys.Size()) : 0;
    }
    return n;
}

Status NavMesh::TileRefAt(u32 agent, TileCoord coord, TileRef* out) const
{
    const u32 index = SlotIndex(agent, coord);
    if (index == 0xFFFFFFFFu)
    {
        return Status::InvalidParam;
    }
    if (!slots_[index].present)
    {
        return Status::NotFound;
    }
    return TileRef::Make(slots_[index].salt, index, out);
}

bool NavMesh::IsValidTileRef(TileRef ref) const
{
    return Tile(ref) != nullptr;
}

const NavTile* NavMesh::Tile(TileRef ref) const
{
    if (!ref.IsValid() || ref.Tile() >= slots_.Size())
    {
        return nullptr;
    }
    const Slot& s = slots_[ref.Tile()];
    return s.present && s.salt == ref.Salt() ? &s.tile : nullptr;
}

const NavMesh::Slot* NavMesh::SlotOf(PolyRef ref) const
{
    if (!ref.IsValid() || ref.Tile() >= slots_.Size())
    {
        return nullptr;
    }
    const Slot& s = slots_[ref.Tile()];
    return s.present && s.salt == ref.Salt() && ref.Poly() < s.tile.polys.Size() ? &s : nullptr;
}

const NavTile* NavMesh::TileOf(PolyRef ref) const
{
    const Slot* s = SlotOf(ref);
    return s != nullptr ? &s->tile : nullptr;
}

const NavPoly* NavMesh::Poly(PolyRef ref) const
{
    const Slot* s = SlotOf(ref);
    return s != nullptr ? &s->tile.polys[ref.Poly()] : nullptr;
}

PolyRef NavMesh::RefOf(u32 slot_index, u32 poly) const
{
    PolyRef ref;
    PolyRef::Make(slots_[slot_index].salt, slot_index, poly, &ref);
    return ref;
}

PolyRef NavMesh::MakePolyRef(TileRef tile, u32 poly) const
{
    const NavTile* t = Tile(tile);
    if (t == nullptr || poly >= t->polys.Size())
    {
        return PolyRef();
    }
    return RefOf(tile.Tile(), poly);
}

Status NavMesh::PolyArea(PolyRef ref, AreaId* out) const
{
    const NavPoly* p = Poly(ref);
    if (p == nullptr)
    {
        return Status::Stale;
    }
    *out = p->area;
    return Status::Ok;
}

Status NavMesh::PolyFlags(PolyRef ref, u16* out) const
{
    const NavPoly* p = Poly(ref);
    if (p == nullptr)
    {
        return Status::Stale;
    }
    *out = p->flags;
    return Status::Ok;
}

Status NavMesh::SetPolyFlags(PolyRef ref, u16 flags)
{
    const Slot* s = SlotOf(ref);
    if (s == nullptr)
    {
        return Status::Stale;
    }
    NavPoly& p = slots_[ref.Tile()].tile.polys[ref.Poly()];
    const bool changes_links = ((p.flags ^ flags) & kFlagDisabled) != 0;
    p.flags = flags;
    if (changes_links)
    {
        // Inside a batch the connections may point into tiles that are gone: the end of the batch settles them.
        if (batch_ > 0)
        {
            dirty_ = true;
        }
        else
        {
            UpdateComponents();
        }
    }
    return Status::Ok;
}

Status NavMesh::ClosestPointOnPoly(PolyRef ref, const Vec3& pos, Vec3* closest, bool* over_poly) const
{
    const Slot* s = SlotOf(ref);
    if (s == nullptr)
    {
        return Status::Stale;
    }
    if (!IsFinitePoint(pos))
    {
        return Status::InvalidParam;
    }
    const NavTile& tile = s->tile;
    const u32 index = ref.Poly();
    const NavPoly& p = tile.polys[index];
    Vec3 c[kMaxPolyVerts];
    Corners(tile, p, c);
    if (PointInConvexPolygonXZ(pos, c, p.count))
    {
        *closest = Vec3(pos.x, SurfaceHeight(tile, index, pos), pos.z);
        if (over_poly != nullptr)
        {
            *over_poly = true;
        }
        return Status::Ok;
    }
    if (over_poly != nullptr)
    {
        *over_poly = false;
    }
    // Outside: the nearest place on the border, with the height along the edge.
    f32 best_d = 0.0f;
    Vec3 best;
    for (u32 i = 0, j = p.count - 1; i < p.count; j = i++)
    {
        const Vec3& a = c[j];
        const Vec3& b = c[i];
        const f32 ex = b.x - a.x;
        const f32 ez = b.z - a.z;
        const f32 len2 = ex * ex + ez * ez;
        f32 t = len2 > 0.0f ? ((pos.x - a.x) * ex + (pos.z - a.z) * ez) / len2 : 0.0f;
        t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
        const Vec3 q(a.x + ex * t, a.y + (b.y - a.y) * t, a.z + ez * t);
        const f32 d = DistanceSquaredXZ(q, pos);
        if (i == 0 || d < best_d)
        {
            best_d = d;
            best = q;
        }
    }
    *closest = best;
    return Status::Ok;
}

Status NavMesh::PolyHeight(PolyRef ref, const Vec3& pos, f32* y) const
{
    Vec3 closest;
    bool over = false;
    const Status s = ClosestPointOnPoly(ref, pos, &closest, &over);
    if (s != Status::Ok)
    {
        return s;
    }
    if (!over)
    {
        return Status::NotFound;
    }
    *y = closest.y;
    return Status::Ok;
}

Status NavMesh::FindNearestPoly(const Vec3& center, const Vec3& extents, const Filter& filter, PolyRef* out,
                                Vec3* point) const
{
    if (!IsFinitePoint(center) || !IsFinitePoint(extents) || extents.x < 0.0f || extents.y < 0.0f || extents.z < 0.0f ||
        extents.x > 1000.0f || extents.y > 1000.0f || extents.z > 1000.0f || filter.Validate() != Status::Ok ||
        filter.agent_type >= agents_.Size() || grid_.TileCount() == 0)
    {
        return Status::InvalidParam;
    }
    const f32 width = grid_.TileWidth();
    const Vec3 origin = grid_.Origin();
    const f64 fx0 = Floor((static_cast<f64>(center.x) - extents.x - origin.x) / width);
    const f64 fx1 = Floor((static_cast<f64>(center.x) + extents.x - origin.x) / width);
    const f64 fz0 = Floor((static_cast<f64>(center.z) - extents.z - origin.z) / width);
    const f64 fz1 = Floor((static_cast<f64>(center.z) + extents.z - origin.z) / width);
    const f64 maxx = static_cast<f64>(grid_.TilesX()) - 1.0;
    const f64 maxz = static_cast<f64>(grid_.TilesZ()) - 1.0;
    if (fx1 < 0.0 || fz1 < 0.0 || fx0 > maxx || fz0 > maxz)
    {
        return Status::NotFound;
    }
    const u32 x0 = fx0 < 0.0 ? 0u : static_cast<u32>(fx0);
    const u32 x1 = fx1 > maxx ? grid_.TilesX() - 1 : static_cast<u32>(fx1);
    const u32 z0 = fz0 < 0.0 ? 0u : static_cast<u32>(fz0);
    const u32 z1 = fz1 > maxz ? grid_.TilesZ() - 1 : static_cast<u32>(fz1);
    const Vec3 lo(center.x - extents.x, center.y - extents.y, center.z - extents.z);
    const Vec3 hi(center.x + extents.x, center.y + extents.y, center.z + extents.z);
    const f32 climb = agents_[filter.agent_type].max_climb;
    bool found = false;
    f32 best_d = 0.0f;
    PolyRef best_ref;
    Vec3 best_point;
    for (u32 z = z0; z <= z1; ++z)
    {
        for (u32 x = x0; x <= x1; ++x)
        {
            const u32 slot_index = filter.agent_type * grid_.TileCount() +
                                   grid_.IndexOf(TileCoord{static_cast<i32>(x), static_cast<i32>(z)});
            const Slot& slot = slots_[slot_index];
            if (!slot.present)
            {
                continue;
            }
            for (u32 i = 0; i < slot.tile.polys.Size(); ++i)
            {
                const NavPoly& p = slot.tile.polys[i];
                if ((p.flags & kFlagDisabled) != 0 || !filter.Passes(p.flags) || p.high.x < lo.x || p.low.x > hi.x ||
                    p.high.y < lo.y || p.low.y > hi.y || p.high.z < lo.z || p.low.z > hi.z)
                {
                    continue;
                }
                const PolyRef ref = RefOf(slot_index, i);
                Vec3 c;
                bool over = false;
                if (ClosestPointOnPoly(ref, center, &c, &over) != Status::Ok || c.x < lo.x || c.x > hi.x ||
                    c.y < lo.y || c.y > hi.y || c.z < lo.z || c.z > hi.z)
                {
                    continue;
                }
                const f32 dx = c.x - center.x;
                const f32 dy = c.y - center.y;
                const f32 dz = c.z - center.z;
                // Over the polygon the distance is the height above it beyond the agent's climb, so a point above
                // sloping ground belongs to the polygon under it, not to a neighbour nearer along the normal.
                const f32 above = (dy < 0.0f ? -dy : dy) - climb;
                const f32 d = over ? (above > 0.0f ? above * above : 0.0f) : dx * dx + dy * dy + dz * dz;
                if (!found || d < best_d || (d == best_d && ref < best_ref))
                {
                    found = true;
                    best_d = d;
                    best_ref = ref;
                    best_point = c;
                }
            }
        }
    }
    if (!found)
    {
        return Status::NotFound;
    }
    *out = best_ref;
    if (point != nullptr)
    {
        *point = best_point;
    }
    return Status::Ok;
}

// Links the portal edges of one tile to the polygons across: a function of this tile and the tiles now present
// beside it, so the order tiles came in does not matter.
void NavMesh::Relink(u32 slot_index)
{
    Slot& slot = slots_[slot_index];
    if (!slot.present)
    {
        return;
    }
    NavTile& tile = slot.tile;
    tile.links.Clear();
    const u32 tile_cells = grid_.Desc().tile_cells;
    const f32 vox = grid_.Desc().cell_height;
    const f32 climb = agents_[tile.agent].max_climb + 2.0f * vox;
    static const i32 kStepX[4] = {-1, 0, 1, 0};
    static const i32 kStepZ[4] = {0, 1, 0, -1};
    for (u32 pi = 0; pi < tile.polys.Size(); ++pi)
    {
        NavPoly& p = tile.polys[pi];
        p.first_link = static_cast<u32>(tile.links.Size());
        for (u32 e = 0; e < p.count; ++e)
        {
            const u32 nb = p.neighbors[e];
            if ((nb & kPortalFlag) == 0 || nb == kNoNeighbor)
            {
                continue;
            }
            const u32 side = nb & 3u;
            const TileCoord other{tile.coord.x + kStepX[side], tile.coord.z + kStepZ[side]};
            const u32 other_index = SlotIndex(tile.agent, other);
            if (other_index == 0xFFFFFFFFu || !slots_[other_index].present)
            {
                continue;
            }
            const NavTile& ot = slots_[other_index].tile;
            const bool along_z = (side & 1u) == 0;  // an X side runs along Z
            const PolyVertex& a = tile.cells[p.verts[e]];
            const PolyVertex& b = tile.cells[p.verts[(e + 1) % p.count]];
            const i64 base_a = static_cast<i64>(along_z ? tile.coord.z : tile.coord.x) * tile_cells;
            const i64 base_o = static_cast<i64>(along_z ? other.z : other.x) * tile_cells;
            const i64 a0 = base_a + (along_z ? a.z : a.x);
            const i64 a1 = base_a + (along_z ? b.z : b.x);
            if (a0 == a1)
            {
                continue;
            }
            const i64 mlo = a0 < a1 ? a0 : a1;
            const i64 mhi = a0 < a1 ? a1 : a0;
            for (u32 oi = 0; oi < ot.polys.Size(); ++oi)
            {
                const NavPoly& q = ot.polys[oi];
                for (u32 f = 0; f < q.count; ++f)
                {
                    const u32 qn = q.neighbors[f];
                    if (qn == kNoNeighbor || (qn & kPortalFlag) == 0 || (qn & 3u) != ((side + 2u) & 3u))
                    {
                        continue;
                    }
                    const PolyVertex& c = ot.cells[q.verts[f]];
                    const PolyVertex& d = ot.cells[q.verts[(f + 1) % q.count]];
                    const i64 c0 = base_o + (along_z ? c.z : c.x);
                    const i64 c1 = base_o + (along_z ? d.z : d.x);
                    const i64 olo = c0 < c1 ? c0 : c1;
                    const i64 ohi = c0 < c1 ? c1 : c0;
                    const i64 lo = mlo > olo ? mlo : olo;
                    const i64 hi = mhi < ohi ? mhi : ohi;
                    if (hi <= lo)
                    {
                        continue;
                    }
                    // Heights of both edges at the ends of the shared stretch.
                    const f32 my_len = static_cast<f32>(a1 - a0);
                    const f32 ot_len = static_cast<f32>(c1 - c0);
                    const Vec3& va = tile.verts[p.verts[e]];
                    const Vec3& vb = tile.verts[p.verts[(e + 1) % p.count]];
                    const Vec3& vc = ot.verts[q.verts[f]];
                    const Vec3& vd = ot.verts[q.verts[(f + 1) % q.count]];
                    bool near = true;
                    const i64 ends[2] = {lo, hi};
                    for (const i64 at : ends)
                    {
                        const f32 tm = static_cast<f32>(at - a0) / my_len;
                        const f32 to = static_cast<f32>(at - c0) / ot_len;
                        const f32 ym = va.y + (vb.y - va.y) * tm;
                        const f32 yo = vc.y + (vd.y - vc.y) * to;
                        const f32 dy = ym - yo;
                        near = near && (dy < 0.0f ? -dy : dy) <= climb;
                    }
                    if (!near)
                    {
                        continue;
                    }
                    NavLink link;
                    link.ref = RefOf(other_index, oi);
                    link.edge = static_cast<u8>(e);
                    link.side = static_cast<u8>(side);
                    const f32 t0 = static_cast<f32>(lo - a0) / my_len;
                    const f32 t1 = static_cast<f32>(hi - a0) / my_len;
                    link.t_min = t0 < t1 ? t0 : t1;
                    link.t_max = t0 < t1 ? t1 : t0;
                    tile.links.Push(link);
                }
            }
        }
        p.link_count = static_cast<u32>(tile.links.Size() - p.first_link);
    }
}

void NavMesh::RelinkAround(u32 agent, TileCoord coord)
{
    static const i32 kSlotDx[5] = {0, -1, 0, 1, 0};
    static const i32 kSlotDz[5] = {0, 0, 1, 0, -1};
    for (u32 k = 0; k < 5; ++k)
    {
        const u32 index = SlotIndex(agent, TileCoord{coord.x + kSlotDx[k], coord.z + kSlotDz[k]});
        if (index != 0xFFFFFFFFu)
        {
            Relink(index);
        }
    }
}

void NavMesh::UpdateComponents()
{
    Vector<u32> first;
    u32 total = 0;
    for (const Slot& s : slots_)
    {
        first.Push(total);
        total += s.present ? static_cast<u32>(s.tile.polys.Size()) : 0;
    }
    Vector<u32> parent;
    parent.Resize(total);
    for (u32 i = 0; i < total; ++i)
    {
        parent[i] = i;
    }
    const auto find = [&parent](u32 x)
    {
        while (parent[x] != x)
        {
            parent[x] = parent[parent[x]];
            x = parent[x];
        }
        return x;
    };
    const auto join = [&parent, &find](u32 a, u32 b)
    {
        const u32 ra = find(a);
        const u32 rb = find(b);
        if (ra != rb)
        {
            // The smaller index stays the root, so the labels do not depend on the order of the joins.
            parent[ra < rb ? rb : ra] = ra < rb ? ra : rb;
        }
    };
    for (u32 si = 0; si < slots_.Size(); ++si)
    {
        const Slot& s = slots_[si];
        if (!s.present)
        {
            continue;
        }
        for (u32 pi = 0; pi < s.tile.polys.Size(); ++pi)
        {
            const NavPoly& p = s.tile.polys[pi];
            if ((p.flags & kFlagDisabled) != 0)
            {
                continue;
            }
            for (u32 e = 0; e < p.count; ++e)
            {
                const u32 nb = p.neighbors[e];
                if (nb != kNoNeighbor && (nb & kPortalFlag) == 0 && (s.tile.polys[nb].flags & kFlagDisabled) == 0)
                {
                    join(first[si] + pi, first[si] + nb);
                }
            }
            for (u32 k = 0; k < p.link_count; ++k)
            {
                const NavLink& l = s.tile.links[p.first_link + k];
                const Slot& o = slots_[l.ref.Tile()];
                if ((o.tile.polys[l.ref.Poly()].flags & kFlagDisabled) == 0)
                {
                    join(first[si] + pi, first[l.ref.Tile()] + l.ref.Poly());
                }
            }
            for (u32 k = 0; k < p.off_count; ++k)
            {
                const NavOffMeshConn& c = s.tile.off_conns[p.off_first + k];
                const Slot& o = slots_[c.to.Tile()];
                if (links_[c.link - 1].enabled && links_[c.link - 1].def.two_way &&
                    (o.tile.polys[c.to.Poly()].flags & kFlagDisabled) == 0)
                {
                    join(first[si] + pi, first[c.to.Tile()] + c.to.Poly());
                }
            }
        }
    }
    Vector<u32> label;
    label.Resize(total);
    u32 next = 1;
    for (u32 i = 0; i < total; ++i)
    {
        const u32 root = find(i);
        label[i] = root == i ? next++ : label[root];
    }
    for (u32 si = 0; si < slots_.Size(); ++si)
    {
        Slot& s = slots_[si];
        if (!s.present)
        {
            continue;
        }
        s.tile.component.Resize(s.tile.polys.Size());
        for (u32 pi = 0; pi < s.tile.polys.Size(); ++pi)
        {
            s.tile.component[pi] = label[first[si] + pi];
        }
    }
}

u32 NavMesh::ComponentOf(PolyRef ref) const
{
    const Slot* s = SlotOf(ref);
    return s != nullptr && ref.Poly() < s->tile.component.Size() ? s->tile.component[ref.Poly()] : 0u;
}

bool NavMesh::Connected(PolyRef a, PolyRef b) const
{
    const u32 ca = ComponentOf(a);
    return ca != 0 && ca == ComponentOf(b);
}

u64 NavMesh::LinkTableHash() const
{
    Fnv1a64Builder fnv(kFnv1a64LegacyBasis);  // the basis this hash was first pinned with
    const auto mix = [&fnv](u64 v)
    {
        for (u32 i = 0; i < 8; ++i)
        {
            fnv.AddByte(static_cast<u8>((v >> (8 * i)) & 0xFF));
        }
    };
    for (u32 si = 0; si < slots_.Size(); ++si)
    {
        const Slot& s = slots_[si];
        if (!s.present)
        {
            continue;
        }
        mix(si);
        for (const NavLink& l : s.tile.links)
        {
            mix(static_cast<u64>(l.ref.Tile()) << 32 | l.ref.Poly());
            mix(static_cast<u64>(l.edge) | (static_cast<u64>(l.side) << 8));
            u32 a = 0;
            u32 b = 0;
            MemCopy(&a, &l.t_min, sizeof(a));
            MemCopy(&b, &l.t_max, sizeof(b));
            mix(static_cast<u64>(a) | (static_cast<u64>(b) << 32));
        }
    }
    return fnv.Value();
}

void NavMesh::Refresh()
{
    ResolveOffMesh();
    UpdateComponents();
}

Status NavMesh::AddLinkEntry(u32 agent, const OffMeshLink& l, u32* id)
{
    if (agent >= agents_.Size() || Validate(l) != Status::Ok)
    {
        return Status::InvalidParam;
    }
    LinkEntry e;
    e.alive = true;
    e.agent = agent;
    e.def = l;
    u32 slot = static_cast<u32>(links_.Size());
    if (slot >= kMaxOffMeshLinks)
    {
        // Every id was handed out once: the lowest removed one is used again (the same one on every run).
        slot = 0;
        while (slot < links_.Size() && links_[slot].alive)
        {
            ++slot;
        }
        if (slot == links_.Size())
        {
            return Status::Budget;  // the limit of links alive at once
        }
        links_[slot] = e;
    }
    else
    {
        links_.Push(e);
    }
    ++link_live_;
    if (id != nullptr)
    {
        *id = slot + 1;
    }
    return Status::Ok;
}

bool NavMesh::HasLinkBetween(PolyRef from, PolyRef to) const
{
    for (const LinkEntry& e : links_)
    {
        if (e.alive && e.resolved &&
            ((e.start_poly == from && e.end_poly == to) || (e.def.two_way && e.start_poly == to && e.end_poly == from)))
        {
            return true;
        }
    }
    return false;
}

bool NavMesh::SnapLink(u32 agent_index, const OffMeshLink& def, PolyRef* sp, PolyRef* ep, Vec3* spos, Vec3* epos) const
{
    const AgentType& agent = agents_[agent_index];
    Filter filter;
    filter.agent_type = static_cast<u8>(agent_index);
    filter.include_flags = kAllFlags;
    const f32 climb = agent.max_climb * 2.0f;
    const Vec3 extents(def.radius, climb > 0.25f ? climb : 0.25f, def.radius);
    return FindNearestPoly(def.start, extents, filter, sp, spos) == Status::Ok &&
           FindNearestPoly(def.end, extents, filter, ep, epos) == Status::Ok;
}

void NavMesh::ResolveOffMesh()
{
    for (Slot& s : slots_)
    {
        s.tile.off_conns.Clear();
        for (NavPoly& p : s.tile.polys)
        {
            p.off_first = 0;
            p.off_count = 0;
        }
    }
    for (u32 i = 0; i < links_.Size(); ++i)
    {
        LinkEntry& e = links_[i];
        if (!e.alive)
        {
            continue;
        }
        e.resolved = false;
        PolyRef sp;
        PolyRef ep;
        Vec3 spos;
        Vec3 epos;
        if (!SnapLink(e.agent, e.def, &sp, &ep, &spos, &epos))
        {
            continue;
        }
        e.resolved = true;
        e.start_poly = sp;
        e.end_poly = ep;
        e.start_pos = spos;
        e.end_pos = epos;
        NavOffMeshConn c;
        c.poly = sp.Poly();
        c.to = ep;
        c.from_pos = spos;
        c.to_pos = epos;
        c.link = i + 1;
        slots_[sp.Tile()].tile.off_conns.Push(c);
        if (e.def.two_way)
        {
            NavOffMeshConn r;
            r.poly = ep.Poly();
            r.to = sp;
            r.from_pos = epos;
            r.to_pos = spos;
            r.link = i + 1;
            slots_[ep.Tile()].tile.off_conns.Push(r);
        }
    }
    for (Slot& s : slots_)
    {
        Vector<NavOffMeshConn>& v = s.tile.off_conns;
        for (u32 i = 1; i < v.Size(); ++i)  // a stable insertion sort by polygon: equal polygons keep the link order
        {
            const NavOffMeshConn x = v[i];
            u32 j = i;
            while (j > 0 && v[j - 1].poly > x.poly)
            {
                v[j] = v[j - 1];
                --j;
            }
            v[j] = x;
        }
        for (u32 i = 0; i < v.Size(); ++i)
        {
            NavPoly& p = s.tile.polys[v[i].poly];
            if (p.off_count == 0)
            {
                p.off_first = i;
            }
            ++p.off_count;
        }
    }
}

Status NavMesh::AddOffMeshLink(u32 agent, const OffMeshLink& link, u32* id)
{
    u32 made = 0;
    if (agent < agents_.Size() && Validate(link) == Status::Ok)
    {
        PolyRef sp;
        PolyRef ep;
        Vec3 spos;
        Vec3 epos;
        if (!SnapLink(agent, link, &sp, &ep, &spos, &epos))
        {
            return Status::NotFound;  // an end is not near a surface: nothing is added, no id is used
        }
    }
    const Status s = AddLinkEntry(agent, link, &made);
    if (s != Status::Ok)
    {
        return s;
    }
    Refresh();
    if (id != nullptr)
    {
        *id = made;
    }
    return Status::Ok;
}

Status NavMesh::RemoveOffMeshLink(u32 id)
{
    if (id == 0 || id > links_.Size() || !links_[id - 1].alive)
    {
        return Status::NotFound;
    }
    links_[id - 1].alive = false;
    links_[id - 1].resolved = false;
    --link_live_;
    Refresh();
    return Status::Ok;
}

Status NavMesh::SetOffMeshLinkEnabled(u32 id, bool enabled)
{
    if (id == 0 || id > links_.Size() || !links_[id - 1].alive)
    {
        return Status::NotFound;
    }
    if (links_[id - 1].enabled != enabled)
    {
        links_[id - 1].enabled = enabled;
        if (batch_ > 0)
        {
            dirty_ = true;  // see SetPolyFlags
        }
        else
        {
            UpdateComponents();
        }
    }
    return Status::Ok;
}

Status NavMesh::FindOffMeshLink(u32 user_id, u32* id) const
{
    for (u32 i = 0; user_id != 0 && i < links_.Size(); ++i)
    {
        if (links_[i].alive && links_[i].def.user_id == user_id)
        {
            *id = i + 1;
            return Status::Ok;
        }
    }
    return Status::NotFound;
}

Status NavMesh::OffMeshLinkInfo(u32 id, OffMeshInfo* out) const
{
    if (id == 0 || id > links_.Size() || !links_[id - 1].alive)
    {
        return Status::NotFound;
    }
    const LinkEntry& e = links_[id - 1];
    out->link = e.def;
    out->agent = e.agent;
    out->enabled = e.enabled;
    out->resolved = e.resolved;
    out->start_poly = e.start_poly;
    out->end_poly = e.end_poly;
    out->start_pos = e.start_pos;
    out->end_pos = e.end_pos;
    return Status::Ok;
}

void NavMesh::OffMeshLinkIds(Vector<u32>* out) const
{
    out->Clear();
    for (u32 i = 0; i < links_.Size(); ++i)
    {
        if (links_[i].alive)
        {
            out->Push(i + 1);
        }
    }
}

bool NavMesh::OffMeshLinkUsable(u32 id, const Filter& filter) const
{
    if (id == 0 || id > links_.Size() || !links_[id - 1].alive)
    {
        return false;
    }
    const LinkEntry& e = links_[id - 1];
    return e.enabled && e.resolved && e.agent == filter.agent_type && filter.Passes(e.def.flags);
}

AreaId NavMesh::OffMeshLinkArea(u32 id) const
{
    if (id == 0 || id > links_.Size() || !links_[id - 1].alive)
    {
        return kAreaNotWalkable;
    }
    return links_[id - 1].def.area;
}

Status NavMesh::GenerateDropLinks(u32 agent, u32* added)
{
    if (added != nullptr)
    {
        *added = 0;
    }
    if (agent >= agents_.Size())
    {
        return Status::InvalidParam;
    }
    const AgentType& at = agents_[agent];
    if (!(at.max_drop > at.max_climb))
    {
        return Status::Ok;
    }
    struct Candidate
    {
        u32 id;
        PolyRef from;
        PolyRef lower;
    };
    Vector<Candidate> found;
    Filter filter;
    filter.agent_type = static_cast<u8>(agent);
    const f32 reach = at.radius * 2.0f + 0.25f;
    const f32 half_drop = at.max_drop * 0.5f;
    for (u32 si = 0; si < slots_.Size(); ++si)
    {
        const Slot& s = slots_[si];
        if (!s.present || s.tile.agent != agent)
        {
            continue;
        }
        for (u32 pi = 0; pi < s.tile.polys.Size(); ++pi)
        {
            const NavPoly& p = s.tile.polys[pi];
            if ((p.flags & kFlagDisabled) != 0)
            {
                continue;
            }
            Vec3 v[kMaxPolyVerts];
            for (u32 i = 0; i < p.count; ++i)
            {
                v[i] = s.tile.verts[p.verts[i]];
            }
            const f32 sign = PolygonArea2XZ(v, p.count) >= 0.0f ? 1.0f : -1.0f;
            const PolyRef me = RefOf(si, pi);
            for (u32 e = 0; e < p.count; ++e)
            {
                if (p.neighbors[e] != kNoNeighbor)
                {
                    continue;
                }
                const Vec3& a = v[e];
                const Vec3& b = v[(e + 1) % p.count];
                f32 nx = sign * (b.z - a.z);
                f32 nz = -sign * (b.x - a.x);
                const f32 len = Sqrt(nx * nx + nz * nz);
                if (!(len > 0.0f))
                {
                    continue;
                }
                nx /= len;
                nz /= len;
                const Vec3 mid((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f, (a.z + b.z) * 0.5f);
                const Vec3 centre(mid.x + nx * reach, mid.y - half_drop, mid.z + nz * reach);
                PolyRef lower;
                Vec3 lpos;
                if (FindNearestPoly(centre, Vec3(0.25f, half_drop, 0.25f), filter, &lower, &lpos) != Status::Ok ||
                    lower == me || lpos.y > mid.y - at.max_climb - 0.05f || lpos.y < mid.y - at.max_drop - 0.05f ||
                    Connected(me, lower) || HasLinkBetween(me, lower))
                {
                    continue;
                }
                bool seen = false;
                for (const Candidate& c : found)
                {
                    seen = seen || (c.from == me && c.lower == lower);
                }
                if (seen)
                {
                    continue;
                }
                OffMeshLink link;
                link.start = mid;
                link.end = lpos;
                link.radius = at.radius;
                u32 id = 0;
                if (AddLinkEntry(agent, link, &id) != Status::Ok)
                {
                    for (const Candidate& c :
                         found)  // roll back what this call added: it reports failure, so nothing stays
                    {
                        links_[c.id - 1].alive = false;
                        --link_live_;
                    }
                    Refresh();
                    return Status::Budget;
                }
                found.Push(Candidate{id, me, lower});
            }
        }
    }
    Refresh();
    u32 kept = 0;
    bool dropped = false;
    for (const Candidate& c : found)
    {
        LinkEntry& e = links_[c.id - 1];
        if (e.resolved && e.start_poly == c.from && e.end_poly == c.lower)
        {
            ++kept;
        }
        else
        {
            e.alive = false;  // an end snapped to another polygon than the one it was found over
            --link_live_;
            dropped = true;
        }
    }
    if (dropped)
    {
        Refresh();
    }
    if (added != nullptr)
    {
        *added = kept;
    }
    return Status::Ok;
}

}  // namespace vse::nav
