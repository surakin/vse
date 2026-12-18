#include "navigation/nav_coarse.h"

#include "algorithm.h"
#include "lang/scalar.h"
#include "lang/utility.h"
#include "log/assert.h"

namespace vse::nav
{

namespace
{

f32 CoDist(const Vec3& a, const Vec3& b)
{
    const f32 dx = b.x - a.x;
    const f32 dy = b.y - a.y;
    const f32 dz = b.z - a.z;
    return Sqrt(dx * dx + dy * dy + dz * dz);
}

u64 CoMix(u64 h, u64 v)
{
    h ^= v + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2);
    return h;
}

struct CoPending
{
    u32 comp;
    u32 slot;
    u32 target;
};

}  // namespace

void CoarseGraph::BuildParts(const NavMesh& mesh, u32 slot)
{
    Entry& e = entries_[slot];
    const NavMesh::Slot& s = mesh.slots_[slot];
    e.comp_of.Clear();
    e.center.Clear();
    e.comp_count = 0;
    e.key = s.present ? s.stamp : 0;
    e.sig = ~0ull;
    if (!s.present)
    {
        return;
    }
    const NavTile& tile = s.tile;
    const u32 polys = static_cast<u32>(tile.polys.Size());
    Vector<u32> parent;
    parent.Resize(polys);
    for (u32 i = 0; i < polys; ++i)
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
    for (u32 i = 0; i < polys; ++i)
    {
        const NavPoly& p = tile.polys[i];
        for (u32 k = 0; k < p.count; ++k)
        {
            const u32 nb = p.neighbors[k];
            if (nb != kNoNeighbor && (nb & kPortalFlag) == 0 && nb < polys)
            {
                const u32 a = find(i);
                const u32 b = find(nb);
                if (a != b)
                {
                    parent[a < b ? b : a] = a < b ? a : b;  // the smaller index stays the root: fixed numbering
                }
            }
        }
    }
    // Number the parts by the first polygon that has them.
    Vector<u32> number;
    number.Resize(polys);
    for (u32 i = 0; i < polys; ++i)
    {
        number[i] = 0xFFFFFFFFu;
    }
    e.comp_of.Resize(polys);
    for (u32 i = 0; i < polys; ++i)
    {
        const u32 r = find(i);
        if (number[r] == 0xFFFFFFFFu)
        {
            number[r] = e.comp_count++;
        }
        e.comp_of[i] = static_cast<u16>(number[r]);
    }
    Vector<Vec3> sum;
    Vector<f32> count;
    sum.Resize(e.comp_count);
    count.Resize(e.comp_count);
    for (u32 c = 0; c < e.comp_count; ++c)
    {
        sum[c] = Vec3(0.0f, 0.0f, 0.0f);
        count[c] = 0.0f;
    }
    for (u32 i = 0; i < polys; ++i)
    {
        const NavPoly& p = tile.polys[i];
        const u32 c = e.comp_of[i];
        for (u32 k = 0; k < p.count; ++k)
        {
            const Vec3& v = tile.verts[p.verts[k]];
            sum[c] = Vec3(sum[c].x + v.x, sum[c].y + v.y, sum[c].z + v.z);
            count[c] += 1.0f;
        }
    }
    for (u32 c = 0; c < e.comp_count; ++c)
    {
        const f32 n = count[c] > 0.0f ? count[c] : 1.0f;
        e.center.Push(Vec3(sum[c].x / n, sum[c].y / n, sum[c].z / n));
    }
}

void CoarseGraph::BuildEdges(const NavMesh& mesh, u32 slot)
{
    Entry& e = entries_[slot];
    const NavMesh::Slot& s = mesh.slots_[slot];
    e.edges.Clear();
    e.edge_first.Clear();
    if (!s.present)
    {
        return;
    }
    Vector<CoPending> pending;
    for (u32 i = 0; i < s.tile.polys.Size(); ++i)
    {
        const NavPoly& p = s.tile.polys[i];
        for (u32 k = 0; k < p.link_count; ++k)
        {
            const NavLink& l = s.tile.links[p.first_link + k];
            const u32 t = l.ref.Tile();
            if (t >= entries_.Size() || entries_[t].comp_count == 0 || l.ref.Poly() >= entries_[t].comp_of.Size())
            {
                continue;
            }
            pending.Push(CoPending{e.comp_of[i], t, entries_[t].comp_of[l.ref.Poly()]});
        }
    }
    Sort(pending, [](const CoPending& a, const CoPending& b)
         { return a.comp != b.comp ? a.comp < b.comp : (a.slot != b.slot ? a.slot < b.slot : a.target < b.target); });
    e.edge_first.Resize(e.comp_count + 1);
    u32 at = 0;
    for (u32 c = 0; c < e.comp_count; ++c)
    {
        e.edge_first[c] = static_cast<u32>(e.edges.Size());
        while (at < pending.Size() && pending[at].comp == c)
        {
            const CoPending& q = pending[at];
            const bool repeat = e.edges.Size() > e.edge_first[c] && e.edges[e.edges.Size() - 1].slot == q.slot &&
                                e.edges[e.edges.Size() - 1].comp == q.target;
            if (!repeat)
            {
                Edge edge;
                edge.slot = q.slot;
                edge.comp = q.target;
                edge.cost = CoDist(e.center[c], entries_[q.slot].center[q.target]);
                e.edges.Push(edge);
            }
            ++at;
        }
    }
    e.edge_first[e.comp_count] = static_cast<u32>(e.edges.Size());
}

void CoarseGraph::Sync(const NavMesh& mesh)
{
    const u32 n = static_cast<u32>(mesh.slots_.Size());
    if (!built_ || built_for_ != &mesh || entries_.Size() != n || tiles_x_ != mesh.grid_.TilesX())
    {
        entries_.Clear();
        entries_.Resize(n);
    }
    tiles_x_ = mesh.grid_.TilesX();
    tile_count_ = mesh.grid_.TileCount();
    for (u32 i = 0; i < n; ++i)
    {
        const NavMesh::Slot& s = mesh.slots_[i];
        const u32 key = s.present ? s.stamp : 0;
        if (entries_[i].key != key || (key == 0 && entries_[i].comp_count != 0))
        {
            BuildParts(mesh, i);
        }
    }
    // The edges depend on the tile and the four around it.
    const u32 tiles_z = tile_count_ / (tiles_x_ == 0 ? 1 : tiles_x_);
    for (u32 i = 0; i < n; ++i)
    {
        const u32 within = i % tile_count_;
        const u32 base = i - within;
        const u32 x = within % tiles_x_;
        const u32 z = within / tiles_x_;
        u64 sig = CoMix(0, entries_[i].key);
        sig = CoMix(sig, x > 0 ? entries_[base + within - 1].key : 0xFFFFFFFFu);
        sig = CoMix(sig, x + 1 < tiles_x_ ? entries_[base + within + 1].key : 0xFFFFFFFFu);
        sig = CoMix(sig, z > 0 ? entries_[base + within - tiles_x_].key : 0xFFFFFFFFu);
        sig = CoMix(sig, z + 1 < tiles_z ? entries_[base + within + tiles_x_].key : 0xFFFFFFFFu);
        if (entries_[i].sig != sig)
        {
            BuildEdges(mesh, i);
            entries_[i].sig = sig;
        }
    }
    first_.Clear();
    u32 total = 0;
    for (u32 i = 0; i < n; ++i)
    {
        first_.Push(total);
        total += entries_[i].comp_count;
    }
    first_.Push(total);
    node_count_ = total;
    revision_ = mesh.Revision();
    built_for_ = &mesh;
    built_ = true;
}

u32 CoarseGraph::NodeOf(PolyRef ref) const
{
    const u32 slot = ref.Tile();
    if (!built_ || slot >= entries_.Size() || ref.Poly() >= entries_[slot].comp_of.Size())
    {
        return kNoCoarseNode;
    }
    return first_[slot] + entries_[slot].comp_of[ref.Poly()];
}

u32 CoarseGraph::SlotOfNode(u32 node, u32* comp) const
{
    // The last slot whose first node is at most `node` and that holds one.
    u32 lo = 0;
    u32 hi = static_cast<u32>(first_.Size() - 1);  // slots
    while (lo + 1 < hi)
    {
        const u32 mid = lo + (hi - lo) / 2;
        if (first_[mid] <= node)
        {
            lo = mid;
        }
        else
        {
            hi = mid;
        }
    }
    // `lo` may be an empty slot sharing its first node with a later one: move forward over the empty ones.
    while (lo + 1 < first_.Size() - 1 && first_[lo + 1] <= node)
    {
        ++lo;
    }
    *comp = node - first_[lo];
    return lo;
}

TileCoord CoarseGraph::TileOfNode(u32 node, const TileGrid& grid) const
{
    ENGINE_ASSERT(node < node_count_, "a node is below NodeCount");
    u32 comp = 0;
    const u32 slot = SlotOfNode(node, &comp);
    return grid.CoordOf(slot % grid.TileCount());
}

Status CoarseGraph::FindRoute(u32 from, u32 to, const Vec3& goal_pos, CoarseScratch* scratch) const
{
    scratch->route.Clear();
    if (!built_ || from >= node_count_ || to >= node_count_)
    {
        return Status::InvalidParam;
    }
    scratch->cost.Resize(node_count_);
    scratch->parent.Resize(node_count_);
    scratch->state.Resize(node_count_);
    scratch->heap.Clear();
    for (u32 i = 0; i < node_count_; ++i)
    {
        scratch->state[i] = 0;
        scratch->parent[i] = kNoCoarseNode;
    }
    const auto center_of = [this](u32 node)
    {
        u32 comp = 0;
        const u32 slot = SlotOfNode(node, &comp);
        return entries_[slot].center[comp];
    };
    // The heap orders by key, the smaller node on a tie.
    const auto before = [](const CoarseScratch::Item& a, const CoarseScratch::Item& b)
    { return a.key != b.key ? a.key < b.key : a.node < b.node; };
    const auto push = [&](f32 key, u32 node)
    {
        Vector<CoarseScratch::Item>& h = scratch->heap;
        h.Push(CoarseScratch::Item{key, node});
        u32 at = static_cast<u32>(h.Size() - 1);
        while (at > 0)
        {
            const u32 up = (at - 1) / 2;
            if (!before(h[at], h[up]))
            {
                break;
            }
            const CoarseScratch::Item t = h[at];
            h[at] = h[up];
            h[up] = t;
            at = up;
        }
    };
    const auto pop = [&]()
    {
        Vector<CoarseScratch::Item>& h = scratch->heap;
        const u32 top = h[0].node;
        h[0] = h[h.Size() - 1];
        h.Resize(h.Size() - 1);
        u32 at = 0;
        for (;;)
        {
            const u32 l = 2 * at + 1;
            const u32 r = l + 1;
            u32 best = at;
            if (l < h.Size() && before(h[l], h[best]))
            {
                best = l;
            }
            if (r < h.Size() && before(h[r], h[best]))
            {
                best = r;
            }
            if (best == at)
            {
                break;
            }
            const CoarseScratch::Item t = h[at];
            h[at] = h[best];
            h[best] = t;
            at = best;
        }
        return top;
    };
    scratch->cost[from] = 0.0f;
    scratch->state[from] = 1;
    push(CoDist(center_of(from), goal_pos), from);
    while (scratch->heap.Size() > 0)
    {
        const u32 node = pop();
        if (scratch->state[node] == 2)
        {
            continue;  // a stale heap entry: the node was closed with a better key
        }
        scratch->state[node] = 2;
        if (node == to)
        {
            break;
        }
        u32 comp = 0;
        const u32 slot = SlotOfNode(node, &comp);
        const Entry& e = entries_[slot];
        for (u32 k = e.edge_first[comp]; k < e.edge_first[comp + 1]; ++k)
        {
            const Edge& edge = e.edges[k];
            const u32 next = first_[edge.slot] + edge.comp;
            if (scratch->state[next] == 2)
            {
                continue;
            }
            const f32 c = scratch->cost[node] + edge.cost;
            if (scratch->state[next] == 1 && c >= scratch->cost[next])
            {
                continue;
            }
            scratch->cost[next] = c;
            scratch->parent[next] = node;
            scratch->state[next] = 1;
            push(c + CoDist(center_of(next), goal_pos), next);
        }
    }
    if (scratch->state[to] != 2)
    {
        return Status::NotFound;
    }
    for (u32 n = to; n != kNoCoarseNode; n = scratch->parent[n])
    {
        scratch->route.Push(n);
    }
    // Reverse: start first.
    for (u32 i = 0, j = static_cast<u32>(scratch->route.Size() - 1); i < j; ++i, --j)
    {
        const u32 t = scratch->route[i];
        scratch->route[i] = scratch->route[j];
        scratch->route[j] = t;
    }
    return Status::Ok;
}

}  // namespace vse::nav
