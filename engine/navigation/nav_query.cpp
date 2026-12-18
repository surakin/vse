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
    const u32 mask = static_cast<u32>(table_.Size() - 1);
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
    const u32 mask = static_cast<u32>(table_.Size() - 1);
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
    const u32 n = static_cast<u32>(heap_.Size());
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
    Up(static_cast<u32>(heap_.Size() - 1));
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
    const Status init = InitSliced(start, end, start_pos, end_pos, filter);
    if (init != Status::Ok)
    {
        return init;
    }
    u32 used = 0;
    const Status ran = UpdateSliced(0xFFFFFFFFu, &used);
    ENGINE_ASSERT(ran != Status::InProgress, "an unlimited slice finishes the search");
    if (ran == Status::Stale)
    {
        slice_.active = false;
        return Status::Stale;
    }
    return FinalizeSliced(path, cost);
}

Status NavMeshQuery::InitSliced(PolyRef start, PolyRef end, const Vec3& start_pos, const Vec3& end_pos,
                                const Filter& filter)
{
    slice_ = SlicedSearch();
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
    slice_.active = true;
    slice_.filter = filter;
    slice_.end = end;
    slice_.end_pos = end_pos;
    slice_.scale = filter.MinAreaCost();
    slice_.start = start;
    slice_.start_pos = start_pos;
    open_.Clear();
    pool_.Reset();
    if (start == end)
    {
        const u32 only = pool_.FindOrAdd(start, PolyRef());
        pool_.At(only).cost = Dist(start_pos, end_pos) * filter.AreaCost(sp->area);
        slice_.best = only;
        slice_.goal = only;
        slice_.done = true;
        slice_.status = Status::Ok;
        return Status::Ok;
    }
    if (coarse_graph_ != nullptr && coarse_graph_->IsCurrent(*mesh_))
    {
        const TileCoord a = mesh_->TileOf(start)->coord;
        const TileCoord b = mesh_->TileOf(end)->coord;
        const u32 dx = static_cast<u32>(a.x > b.x ? a.x - b.x : b.x - a.x);
        const u32 dz = static_cast<u32>(a.z > b.z ? a.z - b.z : b.z - a.z);
        if ((dx > dz ? dx : dz) > far_tiles_)
        {
            const u32 from = coarse_graph_->NodeOf(start);
            const u32 to = coarse_graph_->NodeOf(end);
            if (from != kNoCoarseNode && to != kNoCoarseNode &&
                coarse_graph_->FindRoute(from, to, end_pos, &coarse_) == Status::Ok)
            {
                allowed_.Resize(coarse_graph_->NodeCount());
                for (u32 i = 0; i < allowed_.Size(); ++i)
                {
                    allowed_[i] = 0;
                }
                for (u32 i = 0; i < coarse_.route.Size(); ++i)
                {
                    allowed_[coarse_.route[i]] = 1;
                }
                slice_.restricted = true;
            }
        }
    }
    SeedSearch(start, start_pos, end_pos);
    return Status::Ok;
}

void NavMeshQuery::SeedSearch(PolyRef start, const Vec3& start_pos, const Vec3& end_pos)
{
    const u32 first = pool_.FindOrAdd(start, PolyRef());
    SearchNode& n = pool_.At(first);
    n.x = start_pos.x;
    n.y = start_pos.y;
    n.z = start_pos.z;
    n.total = Dist(start_pos, end_pos) * slice_.scale;
    open_.Push(first);
    slice_.best = first;
    slice_.best_h = n.total;
}

Status NavMeshQuery::UpdateSliced(u32 max_expansions, u32* used)
{
    *used = 0;
    if (!slice_.active)
    {
        return Status::InvalidParam;
    }
    if (slice_.done)
    {
        return slice_.status;
    }
    const Filter& filter = slice_.filter;
    const PolyRef end = slice_.end;
    const Vec3 end_pos = slice_.end_pos;
    const f32 scale = slice_.scale;
    bool again = false;
    do
    {
        again = false;
        for (;;)
        {
            if (open_.Empty())
            {
                break;
            }
            if (slice_.expansions >= budget_)
            {
                slice_.out_of_nodes = true;
                break;
            }
            if (*used >= max_expansions)
            {
                return Status::InProgress;
            }
            const u32 current = open_.Pop();
            ++slice_.expansions;
            ++*used;
            if (mesh_->Poly(pool_.At(current).poly) == nullptr)
            {
                slice_.done = true;
                slice_.status = Status::Stale;  // a tile was replaced under the search
                return Status::Stale;
            }
            pool_.At(current).closed = true;
            const SearchNode cur = pool_.At(current);
            if (cur.poly == end)
            {
                slice_.goal = current;
                break;
            }
            const Vec3 here(cur.x, cur.y, cur.z);
            const f32 h_here = Dist(here, end_pos) * scale;
            if (h_here < slice_.best_h)
            {
                slice_.best_h = h_here;
                slice_.best = current;
            }
            const NavTile* tile = mesh_->TileOf(cur.poly);
            const NavPoly& poly = tile->polys[cur.poly.Poly()];
            const TileRef tile_ref = cur.poly.ToTileRef();
            const f32 area_cost = filter.AreaCost(poly.area);
            // Reaching `next` at `land` after a leg that costs `leg` from here.
            const auto relax = [&](PolyRef next, const Vec3& land, f32 leg)
            {
                const NavPoly* np = mesh_->Poly(next);
                if (np == nullptr || !Usable(*np, filter))
                {
                    return;
                }
                if (slice_.restricted)
                {
                    const u32 part = coarse_graph_->NodeOf(next);
                    if (part == kNoCoarseNode || allowed_[part] == 0)
                    {
                        return;
                    }
                }
                f32 new_cost = cur.cost + leg;
                f32 h = Dist(land, end_pos) * scale;
                if (next == end)
                {
                    new_cost += Dist(land, end_pos) * filter.AreaCost(np->area);  // the last stretch, exactly
                    h = 0.0f;
                }
                const u32 before = pool_.Count();
                const u32 m = pool_.FindOrAdd(next, cur.poly);
                if (m == kNoNode)
                {
                    slice_.pool_full = true;  // a crossing was left out: a route that is found may not be the cheapest
                    return;
                }
                SearchNode& node = pool_.At(m);
                const bool fresh = pool_.Count() != before;
                if (!fresh && new_cost >= node.cost)
                {
                    return;
                }
                node.parent = current;
                node.cost = new_cost;
                node.total = new_cost + h;
                node.x = land.x;
                node.y = land.y;
                node.z = land.z;
                node.closed = false;
                open_.Push(m);
            };
            // Neighbours: the polygons across edges of this tile in edge order, then the links across tile borders.
            const u32 total = poly.count + poly.link_count;
            for (u32 k = 0; k < total; ++k)
            {
                PolyRef next;
                Vec3 cross;
                if (k < poly.count)
                {
                    const u32 nb = poly.neighbors[k];
                    if (nb != kNoNeighbor && (nb & kPortalFlag) != 0)
                    {
                        // A border with no polygon across: a wall, unless the tile beyond it exists in the world and is
                        // not loaded, which the search reports.
                        static const i32 kSideX[4] = {-1, 0, 1, 0};
                        static const i32 kSideZ[4] = {0, 1, 0, -1};
                        const u32 side = nb & 3u;
                        const TileCoord beyond{tile->coord.x + kSideX[side], tile->coord.z + kSideZ[side]};
                        if (mesh_->IsTileMissing(tile->agent, beyond))
                        {
                            const Vec3& a = tile->verts[poly.verts[k]];
                            const Vec3& b = tile->verts[poly.verts[(k + 1) % poly.count]];
                            const f32 h = Dist(Vec3((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f, (a.z + b.z) * 0.5f),
                                               end_pos);
                            if (!slice_.need || h < slice_.need_h)
                            {
                                slice_.need = true;
                                slice_.need_tile = beyond;
                                slice_.need_h = h;
                            }
                        }
                    }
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
                relax(next, cross, Dist(here, cross) * area_cost);
            }
            // Off-mesh links: walk to the step-on point, then cross at the link's own cost; the node is the landing.
            for (u32 k = 0; k < poly.off_count; ++k)
            {
                const NavOffMeshConn& c = tile->off_conns[poly.off_first + k];
                if (!mesh_->OffMeshLinkUsable(c.link, filter))
                {
                    continue;
                }
                const f32 leg = Dist(here, c.from_pos) * area_cost +
                                Dist(c.from_pos, c.to_pos) * filter.AreaCost(mesh_->OffMeshLinkArea(c.link));
                relax(c.to, c.to_pos, leg);
            }
        }
        if (slice_.restricted && slice_.goal == kNoNode && !slice_.out_of_nodes && !slice_.pool_full)
        {
            // The guided search found no route: the graph only guides, so search again among every polygon.
            slice_.restricted = false;
            slice_.expansions = 0;  // the full search has the whole budget; the guided one only guided
            open_.Clear();
            pool_.Reset();
            SeedSearch(slice_.start, slice_.start_pos, end_pos);
            again = true;
        }
    } while (again);
    slice_.done = true;
    if (slice_.goal != kNoNode)
    {
        slice_.status = slice_.pool_full ? Status::OutOfNodes : Status::Ok;
    }
    else
    {
        slice_.status = (slice_.out_of_nodes || slice_.pool_full) ? Status::OutOfNodes : Status::PartialPath;
    }
    // A tile replaced since a polygon of the route was closed leaves a stale reference in it: refuse such a route.
    for (u32 n = slice_.goal != kNoNode ? slice_.goal : slice_.best; n != kNoNode; n = pool_.At(n).parent)
    {
        if (mesh_->Poly(pool_.At(n).poly) == nullptr)
        {
            slice_.status = Status::Stale;
            break;
        }
    }
    return slice_.status;
}

Status NavMeshQuery::FinalizeSliced(Vector<PolyRef>* path, f32* cost)
{
    path->Clear();
    if (cost != nullptr)
    {
        *cost = 0.0f;
    }
    if (!slice_.active || !slice_.done)
    {
        return Status::InvalidParam;
    }
    slice_.active = false;
    if (slice_.status == Status::Stale)
    {
        return Status::Stale;
    }
    const u32 last = slice_.goal != kNoNode ? slice_.goal : slice_.best;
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
    return slice_.status;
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
