#include "navigation/nav_query.h"

#include "lang/scalar.h"
#include "log/assert.h"
#include "navigation/nav_math.h"

namespace vse::nav
{

namespace
{

u32 HashRef(PolyRef ref, PolyRef from)
{
    u64 x = (ref.value ^ (from.value * 0xC2B2AE3D27D4EB4Full)) * 0x9E3779B97F4A7C15ull;
    x ^= x >> 32;
    return static_cast<u32>(x);
}

}  // namespace

NodePool::NodePool(u32 capacity)
{
    const u32 cap = capacity < 1 ? 1u : (capacity > kMaxPoolNodes ? kMaxPoolNodes : capacity);
    nodes_.Resize(cap);
    u32 table = 2;
    while (table < cap * 2)
    {
        table <<= 1;
    }
    table_.Resize(table);
    at_.Resize(cap);
    for (u32 i = 0; i < table; ++i)
    {
        table_[i] = kNoNode;
    }
    count_ = 0;
    run_ = 1;
}

void NodePool::Reset()
{
    for (u32 i = 0; i < count_; ++i)
    {
        table_[at_[i]] = kNoNode;
    }
    count_ = 0;
    run_ = run_ == 0xFFFFFFFFu ? 1u : run_ + 1u;
}

u32 NodePool::Find(PolyRef poly, PolyRef from) const
{
    const u32 mask = table_.Size() - 1;
    for (u32 at = HashRef(poly, from) & mask;; at = (at + 1) & mask)
    {
        const u32 n = table_[at];
        if (n == kNoNode)
        {
            return kNoNode;
        }
        if (nodes_[n].poly == poly && nodes_[n].from == from)
        {
            return n;
        }
    }
}

u32 NodePool::FindOrAdd(PolyRef poly, PolyRef from)
{
    const u32 mask = table_.Size() - 1;
    u32 at = HashRef(poly, from) & mask;
    for (;; at = (at + 1) & mask)
    {
        const u32 n = table_[at];
        if (n == kNoNode)
        {
            break;
        }
        if (nodes_[n].poly == poly && nodes_[n].from == from)
        {
            return n;
        }
    }
    if (count_ == nodes_.Size())
    {
        return kNoNode;
    }
    const u32 index = count_++;
    nodes_[index] = SearchNode();
    nodes_[index].poly = poly;
    nodes_[index].from = from;
    table_[at] = index;
    at_[index] = at;
    return index;
}

SearchNode& NodePool::At(u32 index)
{
    ENGINE_ASSERT(index < count_, "a node index is below Count");
    return nodes_[index];
}

const SearchNode& NodePool::At(u32 index) const
{
    ENGINE_ASSERT(index < count_, "a node index is below Count");
    return nodes_[index];
}

NodeRef NodePool::Ref(u32 index) const
{
    ENGINE_ASSERT(index < count_, "a node index is below Count");
    return NodeRef::Make(run_, index);
}

Status NodePool::Resolve(NodeRef ref, u32* out) const
{
    if (!ref.IsValid() || ref.Run() != run_ || ref.Node() >= count_)
    {
        return Status::Stale;
    }
    *out = ref.Node();
    return Status::Ok;
}

OpenList::OpenList(NodePool* pool) : pool_(pool)
{
    heap_.Reserve(pool->Capacity());
}

void OpenList::Clear()
{
    for (const u32 n : heap_)
    {
        pool_->At(n).heap_index = kNoNode;
    }
    heap_.Clear();
}

bool OpenList::Before(u32 a, u32 b) const
{
    const f32 ta = pool_->At(a).total;
    const f32 tb = pool_->At(b).total;
    return ta != tb ? ta < tb : a < b;
}

void OpenList::Up(u32 at)
{
    const u32 node = heap_[at];
    while (at > 0)
    {
        const u32 parent = (at - 1) / 2;
        if (!Before(node, heap_[parent]))
        {
            break;
        }
        heap_[at] = heap_[parent];
        pool_->At(heap_[at]).heap_index = at;
        at = parent;
    }
    heap_[at] = node;
    pool_->At(node).heap_index = at;
}

void OpenList::Down(u32 at)
{
    const u32 node = heap_[at];
    const u32 n = heap_.Size();
    for (;;)
    {
        u32 child = at * 2 + 1;
        if (child >= n)
        {
            break;
        }
        if (child + 1 < n && Before(heap_[child + 1], heap_[child]))
        {
            ++child;
        }
        if (!Before(heap_[child], node))
        {
            break;
        }
        heap_[at] = heap_[child];
        pool_->At(heap_[at]).heap_index = at;
        at = child;
    }
    heap_[at] = node;
    pool_->At(node).heap_index = at;
}

void OpenList::Push(u32 index)
{
    SearchNode& node = pool_->At(index);
    if (node.heap_index != kNoNode)
    {
        Up(node.heap_index);
        Down(pool_->At(index).heap_index);
        return;
    }
    heap_.Push(index);
    Up(heap_.Size() - 1);
}

u32 OpenList::Pop()
{
    if (heap_.Size() == 0)
    {
        return kNoNode;
    }
    const u32 top = heap_[0];
    pool_->At(top).heap_index = kNoNode;
    const u32 last = heap_[heap_.Size() - 1];
    heap_.Pop();
    if (heap_.Size() > 0)
    {
        heap_[0] = last;
        Down(0);
    }
    return top;
}

NavMeshQuery::NavMeshQuery(const NavMesh* mesh, u32 max_nodes) : mesh_(mesh), pool_(max_nodes), open_(&pool_) {}

namespace
{

f32 Dist(const Vec3& a, const Vec3& b)
{
    const f32 dx = b.x - a.x;
    const f32 dy = b.y - a.y;
    const f32 dz = b.z - a.z;
    return Sqrt(dx * dx + dy * dy + dz * dz);
}

bool Usable(const NavPoly& p, const Filter& filter)
{
    return (p.flags & kFlagDisabled) == 0 && filter.Passes(p.flags);
}

}  // namespace

Status NavMeshQuery::FindPath(PolyRef start, PolyRef end, const Vec3& start_pos, const Vec3& end_pos,
                              const Filter& filter, Vector<PolyRef>* path, f32* cost)
{
    path->Clear();
    if (cost != nullptr)
    {
        *cost = 0.0f;
    }
    if (!IsFinitePoint(start_pos) || !IsFinitePoint(end_pos) || filter.Validate() != Status::Ok)
    {
        return Status::InvalidParam;
    }
    const NavPoly* sp = mesh_->Poly(start);
    const NavPoly* ep = mesh_->Poly(end);
    if (sp == nullptr || ep == nullptr)
    {
        return Status::Stale;
    }
    if (mesh_->TileOf(start)->agent != filter.agent_type || mesh_->TileOf(end)->agent != filter.agent_type)
    {
        return Status::InvalidParam;
    }
    if (!Usable(*sp, filter) || !Usable(*ep, filter))
    {
        return Status::NotFound;
    }
    const f32 scale = filter.MinAreaCost();
    if (start == end)
    {
        path->Push(start);
        if (cost != nullptr)
        {
            *cost = Dist(start_pos, end_pos) * filter.AreaCost(sp->area);
        }
        return Status::Ok;
    }
    open_.Clear();
    pool_.Reset();
    const u32 first = pool_.FindOrAdd(start, PolyRef());
    {
        SearchNode& n = pool_.At(first);
        n.x = start_pos.x;
        n.y = start_pos.y;
        n.z = start_pos.z;
        n.total = Dist(start_pos, end_pos) * scale;
        open_.Push(first);
    }
    u32 best = first;
    f32 best_h = pool_.At(first).total;
    u32 goal = kNoNode;
    u32 expansions = 0;
    bool out_of_nodes = false;
    bool pool_full = false;
    while (!open_.Empty())
    {
        if (expansions >= budget_)
        {
            out_of_nodes = true;
            break;
        }
        const u32 current = open_.Pop();
        ++expansions;
        pool_.At(current).closed = true;
        const SearchNode cur = pool_.At(current);
        if (cur.poly == end)
        {
            goal = current;
            break;
        }
        const Vec3 here(cur.x, cur.y, cur.z);
        const f32 h_here = Dist(here, end_pos) * scale;
        if (h_here < best_h)
        {
            best_h = h_here;
            best = current;
        }
        const NavTile* tile = mesh_->TileOf(cur.poly);
        const NavPoly& poly = tile->polys[cur.poly.Poly()];
        const TileRef tile_ref = cur.poly.ToTileRef();
        const f32 area_cost = filter.AreaCost(poly.area);
        // Neighbours: the polygons across edges of this tile in edge order, then the links across tile borders.
        const u32 total = poly.count + poly.link_count;
        for (u32 k = 0; k < total; ++k)
        {
            PolyRef next;
            Vec3 cross;
            if (k < poly.count)
            {
                const u32 nb = poly.neighbors[k];
                if (nb == kNoNeighbor || (nb & kPortalFlag) != 0)
                {
                    continue;
                }
                next = mesh_->MakePolyRef(tile_ref, nb);
                const Vec3& a = tile->verts[poly.verts[k]];
                const Vec3& b = tile->verts[poly.verts[(k + 1) % poly.count]];
                cross = Vec3((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f, (a.z + b.z) * 0.5f);
            }
            else
            {
                const NavLink& link = tile->links[poly.first_link + (k - poly.count)];
                next = link.ref;
                const Vec3& a = tile->verts[poly.verts[link.edge]];
                const Vec3& b = tile->verts[poly.verts[(link.edge + 1) % poly.count]];
                const f32 t = (link.t_min + link.t_max) * 0.5f;
                cross = Vec3(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t);
            }
            const NavPoly* np = mesh_->Poly(next);
            if (np == nullptr || !Usable(*np, filter))
            {
                continue;
            }
            f32 new_cost = cur.cost + Dist(here, cross) * area_cost;
            f32 h = Dist(cross, end_pos) * scale;
            if (next == end)
            {
                new_cost += Dist(cross, end_pos) * filter.AreaCost(np->area);  // the last stretch, exactly
                h = 0.0f;
            }
            const u32 before = pool_.Count();
            const u32 m = pool_.FindOrAdd(next, cur.poly);
            if (m == kNoNode)
            {
                pool_full = true;  // a crossing was left out: a route that is found may not be the cheapest
                continue;
            }
            SearchNode& node = pool_.At(m);
            const bool fresh = pool_.Count() != before;
            if (!fresh && new_cost >= node.cost)
            {
                continue;
            }
            node.parent = current;
            node.cost = new_cost;
            node.total = new_cost + h;
            node.x = cross.x;
            node.y = cross.y;
            node.z = cross.z;
            node.closed = false;
            open_.Push(m);
        }
    }
    const u32 last = goal != kNoNode ? goal : best;
    u32 length = 0;
    for (u32 n = last; n != kNoNode; n = pool_.At(n).parent)
    {
        ++length;
    }
    path->Resize(length);
    u32 at = length;
    for (u32 n = last; n != kNoNode; n = pool_.At(n).parent)
    {
        (*path)[--at] = pool_.At(n).poly;
    }
    if (cost != nullptr)
    {
        *cost = pool_.At(last).cost;
    }
    if (goal != kNoNode)
    {
        return pool_full ? Status::OutOfNodes : Status::Ok;
    }
    return (out_of_nodes || pool_full) ? Status::OutOfNodes : Status::PartialPath;
}

Status NavMeshQuery::IsReachable(PolyRef from, PolyRef to, bool* out) const
{
    if (!mesh_->IsValidPolyRef(from) || !mesh_->IsValidPolyRef(to))
    {
        return Status::Stale;
    }
    *out = mesh_->Connected(from, to);
    return Status::Ok;
}

}  // namespace vse::nav
