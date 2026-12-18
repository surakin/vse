#include "navigation/nav_grid.h"

#include "lang/scalar.h"

namespace vse::nav
{

namespace
{

constexpr f32 kGrSqrt2 = 1.41421356f;
constexpr f32 kGrUnreached = 3.0e38f;

struct GrStep
{
    i32 dx;
    i32 dy;
};

// Orthogonal steps first, then the diagonals: the order is part of the tie rule.
constexpr GrStep kGrSteps[8] = {{0, -1}, {1, 0}, {0, 1}, {-1, 0}, {1, -1}, {1, 1}, {-1, 1}, {-1, -1}};

u32 GrStepCount(const GridConfig& c)
{
    return c.neighbors == GridNeighbors::Eight ? 8u : 4u;
}

bool GrFinite3(const Vec3& v)
{
    return IsFinite(v.x) && IsFinite(v.y) && IsFinite(v.z);
}

// Whether a step from (x, y) by (dx, dy) may be taken: the cell entered passes the filter and a diagonal obeys the
// rule.
bool GrAllowed(const GridMap& map, const Filter& filter, i32 x, i32 y, i32 dx, i32 dy)
{
    if (!map.Passable(x + dx, y + dy, filter))
    {
        return false;
    }
    if (dx == 0 || dy == 0)
    {
        return true;
    }
    const bool px = map.Passable(x + dx, y, filter);
    const bool py = map.Passable(x, y + dy, filter);
    switch (map.Config().corners)
    {
    case GridCorners::Never: return px && py;
    case GridCorners::OneSide: return px || py;
    default: return true;
    }
}

f32 GrStepCost(const GridMap& map, const Filter& filter, i32 nx, i32 ny, bool diagonal)
{
    return map.Config().cell_size * (diagonal ? kGrSqrt2 : 1.0f) * filter.AreaCost(map.Area(nx, ny));
}

f32 GrHeuristic(const GridMap& map, const Filter& filter, i32 x, i32 y, GridCell goal)
{
    const f32 dx = static_cast<f32>(x < goal.x ? goal.x - x : x - goal.x);
    const f32 dy = static_cast<f32>(y < goal.y ? goal.y - y : y - goal.y);
    const f32 lo = dx < dy ? dx : dy;
    const f32 hi = dx < dy ? dy : dx;
    const f32 cells = map.Config().neighbors == GridNeighbors::Eight ? hi + (kGrSqrt2 - 1.0f) * lo : dx + dy;
    return cells * map.Config().cell_size * filter.MinAreaCost();
}

bool GrBefore(const detail::GridHeapEntry& a, const detail::GridHeapEntry& b)
{
    if (a.f != b.f)
    {
        return a.f < b.f;
    }
    if (a.g != b.g)
    {
        return a.g > b.g;
    }
    return a.index < b.index;
}

}  // namespace

namespace detail
{

void GridHeapPush(Vector<GridHeapEntry>* heap, const GridHeapEntry& e)
{
    heap->Push(e);
    usize i = heap->Size() - 1;
    while (i > 0)
    {
        const usize parent = (i - 1) / 2;
        if (!GrBefore((*heap)[i], (*heap)[parent]))
        {
            break;
        }
        const GridHeapEntry t = (*heap)[i];
        (*heap)[i] = (*heap)[parent];
        (*heap)[parent] = t;
        i = parent;
    }
}

GridHeapEntry GridHeapPop(Vector<GridHeapEntry>* heap)
{
    const GridHeapEntry top = (*heap)[0];
    (*heap)[0] = (*heap)[heap->Size() - 1];
    heap->Pop();
    usize i = 0;
    const usize n = heap->Size();
    for (;;)
    {
        const usize l = 2 * i + 1;
        const usize r = l + 1;
        usize best = i;
        if (l < n && GrBefore((*heap)[l], (*heap)[best]))
        {
            best = l;
        }
        if (r < n && GrBefore((*heap)[r], (*heap)[best]))
        {
            best = r;
        }
        if (best == i)
        {
            break;
        }
        const GridHeapEntry t = (*heap)[i];
        (*heap)[i] = (*heap)[best];
        (*heap)[best] = t;
        i = best;
    }
    return top;
}

}  // namespace detail

// ---- GridMap ----

Status GridMap::Validate(const GridConfig& c)
{
    if (c.width < 1 || c.width > 8192 || c.height < 1 || c.height > 8192 || !IsFinite(c.cell_size) ||
        !(c.cell_size > 0.0f) || !GrFinite3(c.origin) || static_cast<u8>(c.neighbors) > 1 ||
        static_cast<u8>(c.corners) > 2)
    {
        return Status::InvalidParam;
    }
    return Status::Ok;
}

Status GridMap::Create(const GridConfig& config)
{
    ++epoch_;
    config_ = GridConfig();
    config_.width = 0;
    config_.height = 0;
    area_.Clear();
    flags_.Clear();
    generation_.Clear();
    for (u32 i = 0; i < kMaxAreas; ++i)
    {
        area_count_[i] = 0;
    }
    if (Validate(config) != Status::Ok)
    {
        return Status::InvalidParam;
    }
    config_ = config;
    const u32 cells = config.width * config.height;
    area_.Resize(cells);
    flags_.Resize(cells);
    for (u32 i = 0; i < cells; ++i)
    {
        area_[i] = kAreaGround;
        flags_[i] = kFlagWalk;
    }
    area_count_[kAreaGround] = cells;
    regions_x_ = (config.width + kGridRegionSize - 1) / kGridRegionSize;
    generation_.Resize(regions_x_ * ((config.height + kGridRegionSize - 1) / kGridRegionSize));
    return Status::Ok;
}

Status GridMap::CreateFromBytes(const GridConfig& config, Span<const u8> cells)
{
    if (Create(config) != Status::Ok)
    {
        return Status::InvalidParam;
    }
    if (cells.Size() != static_cast<usize>(config.width) * config.height)
    {
        Create(GridConfig());  // empties the grid
        return Status::InvalidParam;
    }
    for (u32 i = 0; i < cells.Size(); ++i)
    {
        if (cells[i] >= kMaxAreas)
        {
            Create(GridConfig());
            return Status::InvalidParam;
        }
    }
    for (u32 i = 0; i < kMaxAreas; ++i)
    {
        area_count_[i] = 0;
    }
    for (u32 i = 0; i < cells.Size(); ++i)
    {
        area_[i] = cells[i];
        flags_[i] = cells[i] == kAreaNotWalkable ? static_cast<u16>(0) : kFlagWalk;
        ++area_count_[cells[i]];
    }
    return Status::Ok;
}

Status GridMap::SetCell(i32 x, i32 y, AreaId area, u16 flags)
{
    if (!InBounds(x, y) || area >= kMaxAreas)
    {
        return Status::InvalidParam;
    }
    const u32 i = Index(x, y);
    if (area_[i] == area && flags_[i] == flags)
    {
        return Status::Ok;
    }
    --area_count_[area_[i]];
    ++area_count_[area];
    area_[i] = area;
    flags_[i] = flags;
    ++generation_[RegionIndex(x, y)];
    return Status::Ok;
}

Status GridMap::SetBlocked(i32 x, i32 y, bool blocked)
{
    if (blocked)
    {
        return SetCell(x, y, kAreaNotWalkable, 0);
    }
    if (InBounds(x, y) && area_[Index(x, y)] != kAreaNotWalkable)
    {
        return Status::Ok;
    }
    return SetCell(x, y, kAreaGround, kFlagWalk);
}

u32 GridMap::Generation(i32 x, i32 y) const
{
    return InBounds(x, y) ? generation_[RegionIndex(x, y)] : 0;
}

bool GridMap::UniformCost(const Filter& filter) const
{
    bool have = false;
    f32 first = 0.0f;
    for (u32 a = 1; a < kMaxAreas; ++a)
    {
        if (area_count_[a] == 0)
        {
            continue;
        }
        const f32 c = filter.AreaCost(static_cast<AreaId>(a));
        if (have && c != first)
        {
            return false;
        }
        first = c;
        have = true;
    }
    return true;
}

bool GridMap::CellAt(const Vec3& pos, GridCell* cell) const
{
    if (!GrFinite3(pos) || config_.width == 0)
    {
        return false;
    }
    const f32 fx = Floor((pos.x - config_.origin.x) / config_.cell_size);
    const f32 fy = Floor((pos.z - config_.origin.z) / config_.cell_size);
    if (!(fx >= 0.0f && fy >= 0.0f && fx < static_cast<f32>(config_.width) && fy < static_cast<f32>(config_.height)))
    {
        return false;
    }
    cell->x = static_cast<i32>(fx);
    cell->y = static_cast<i32>(fy);
    return true;
}

Vec3 GridMap::CenterOf(i32 x, i32 y) const
{
    return Vec3(config_.origin.x + (static_cast<f32>(x) + 0.5f) * config_.cell_size, config_.origin.y,
                config_.origin.z + (static_cast<f32>(y) + 0.5f) * config_.cell_size);
}

bool GridPath::IsCurrent(const GridMap& map) const
{
    if (map.Epoch() != epoch)
    {
        return false;
    }
    for (u32 i = 0; i < region_index.Size(); ++i)
    {
        if (map.RegionGeneration(region_index[i]) != region_generation[i])
        {
            return false;
        }
    }
    return true;
}

// ---- GridQuery ----

bool GridQuery::Jump(const GridMap& map, const Filter& filter, i32 x, i32 y, i32 dx, i32 dy, GridCell goal,
                     GridCell* out, u32* steps) const
{
    u32 n = 0;
    for (;;)
    {
        if (dx != 0 && dy != 0 && !(map.Passable(x + dx, y, filter) && map.Passable(x, y + dy, filter)))
        {
            return false;
        }
        if (!map.Passable(x + dx, y + dy, filter))
        {
            return false;
        }
        x += dx;
        y += dy;
        ++n;
        ++work_;
        if (x == goal.x && y == goal.y)
        {
            break;
        }
        if (dx != 0 && dy != 0)
        {
            GridCell unused;
            u32 unused_steps = 0;
            if (Jump(map, filter, x, y, dx, 0, goal, &unused, &unused_steps) ||
                Jump(map, filter, x, y, 0, dy, goal, &unused, &unused_steps))
            {
                break;
            }
        }
        else if (dx != 0)
        {
            if ((!map.Passable(x - dx, y + 1, filter) && map.Passable(x, y + 1, filter)) ||
                (!map.Passable(x - dx, y - 1, filter) && map.Passable(x, y - 1, filter)))
            {
                break;
            }
        }
        else
        {
            if ((!map.Passable(x + 1, y - dy, filter) && map.Passable(x + 1, y, filter)) ||
                (!map.Passable(x - 1, y - dy, filter) && map.Passable(x - 1, y, filter)))
            {
                break;
            }
        }
    }
    out->x = x;
    out->y = y;
    *steps = n;
    return true;
}

Status GridQuery::Search(const GridMap& map, GridCell start, GridCell goal, const Filter& filter, bool jump,
                         GridPath* path, f32* cost)
{
    const GridConfig& cfg = map.Config();
    const u32 cells = cfg.width * cfg.height;
    if (nodes_.Size() != cells)
    {
        nodes_.Clear();
        nodes_.Resize(cells);
        stamp_ = 0;
    }
    if (++stamp_ == 0)
    {
        for (u32 i = 0; i < cells; ++i)
        {
            nodes_[i].stamp = 0;
        }
        stamp_ = 1;
    }
    heap_.Clear();
    expansions_ = 0;
    work_ = 0;
    const u32 start_index = map.Index(start.x, start.y);
    const u32 goal_index = map.Index(goal.x, goal.y);
    nodes_[start_index].g = 0.0f;
    nodes_[start_index].parent = start_index;
    nodes_[start_index].stamp = stamp_;
    nodes_[start_index].closed = false;
    detail::GridHeapPush(&heap_, {GrHeuristic(map, filter, start.x, start.y, goal), 0.0f, start_index});
    const u32 dirs = GrStepCount(cfg);
    bool found = false;
    while (heap_.Size() > 0)
    {
        const detail::GridHeapEntry top = detail::GridHeapPop(&heap_);
        Node& node = nodes_[top.index];
        if (node.closed || top.g > node.g)
        {
            continue;
        }
        node.closed = true;
        if (top.index == goal_index)
        {
            found = true;
            break;
        }
        if (++expansions_ > config_.max_expansions || work_ > config_.max_expansions * 16ull)
        {
            return Status::OutOfNodes;
        }
        const i32 x = static_cast<i32>(top.index % cfg.width);
        const i32 y = static_cast<i32>(top.index / cfg.width);
        const f32 g = node.g;
        for (u32 d = 0; d < dirs; ++d)
        {
            const i32 dx = kGrSteps[d].dx;
            const i32 dy = kGrSteps[d].dy;
            i32 nx = x + dx;
            i32 ny = y + dy;
            f32 ng = 0.0f;
            if (jump)
            {
                GridCell at;
                u32 steps = 0;
                if (!Jump(map, filter, x, y, dx, dy, goal, &at, &steps))
                {
                    continue;
                }
                nx = at.x;
                ny = at.y;
                ng = g + static_cast<f32>(steps) * cfg.cell_size * (dx != 0 && dy != 0 ? kGrSqrt2 : 1.0f) * unit_cost_;
            }
            else
            {
                if (!GrAllowed(map, filter, x, y, dx, dy))
                {
                    continue;
                }
                ng = g + GrStepCost(map, filter, nx, ny, dx != 0 && dy != 0);
            }
            const u32 ni = map.Index(nx, ny);
            Node& next = nodes_[ni];
            if (next.stamp == stamp_)
            {
                if (next.closed || ng >= next.g)
                {
                    continue;
                }
            }
            next.stamp = stamp_;
            next.closed = false;
            next.g = ng;
            next.parent = top.index;
            detail::GridHeapPush(&heap_, {ng + GrHeuristic(map, filter, nx, ny, goal), ng, ni});
        }
    }
    if (!found)
    {
        return Status::NotFound;
    }
    // Walk back, then lay out the cells (a jump covers the cells between its ends).
    Vector<u32> chain;
    for (u32 i = goal_index;; i = nodes_[i].parent)
    {
        chain.Push(i);
        if (i == start_index)
        {
            break;
        }
    }
    path->cells.Push(start);
    for (usize k = chain.Size() - 1; k > 0; --k)
    {
        const i32 fx = static_cast<i32>(chain[k] % cfg.width);
        const i32 fy = static_cast<i32>(chain[k] / cfg.width);
        const i32 tx = static_cast<i32>(chain[k - 1] % cfg.width);
        const i32 ty = static_cast<i32>(chain[k - 1] / cfg.width);
        const i32 sx = tx > fx ? 1 : (tx < fx ? -1 : 0);
        const i32 sy = ty > fy ? 1 : (ty < fy ? -1 : 0);
        i32 cx = fx;
        i32 cy = fy;
        while (cx != tx || cy != ty)
        {
            cx += sx;
            cy += sy;
            GridCell c;
            c.x = cx;
            c.y = cy;
            path->cells.Push(c);
        }
    }
    if (cost != nullptr)
    {
        *cost = nodes_[goal_index].g;
    }
    return Status::Ok;
}

Status GridQuery::FindPath(const GridMap& map, GridCell start, GridCell goal, const Filter& filter, GridPath* path,
                           f32* cost)
{
    path->cells.Clear();
    path->region_index.Clear();
    path->region_generation.Clear();
    used_jump_ = false;
    expansions_ = 0;
    if (cost != nullptr)
    {
        *cost = 0.0f;
    }
    if (map.Config().width == 0 || !map.InBounds(start.x, start.y) || !map.InBounds(goal.x, goal.y) ||
        filter.Validate() != Status::Ok)
    {
        return Status::InvalidParam;
    }
    if (!map.Passable(start.x, start.y, filter) || !map.Passable(goal.x, goal.y, filter))
    {
        return Status::NotFound;
    }
    const GridConfig& cfg = map.Config();
    bool jump = false;
    if (config_.jump_points && cfg.neighbors == GridNeighbors::Eight && cfg.corners == GridCorners::Never &&
        map.UniformCost(filter))
    {
        jump = true;
        unit_cost_ = 1.0f;
        for (u32 a = 1; a < kMaxAreas; ++a)
        {
            if (map.AreaCount(static_cast<AreaId>(a)) > 0)
            {
                unit_cost_ = filter.AreaCost(static_cast<AreaId>(a));
                break;
            }
        }
    }
    used_jump_ = jump;
    const Status st = Search(map, start, goal, filter, jump, path, cost);
    if (st != Status::Ok)
    {
        path->cells.Clear();
        return st;
    }
    // The blocks the path depends on, sorted and each once: its cells, and the cells beside each diagonal step.
    path->epoch = map.Epoch();
    const auto add = [&](i32 x, i32 y)
    {
        if (!map.InBounds(x, y))
        {
            return;
        }
        const u32 r = map.RegionIndex(x, y);
        u32 at = 0;
        while (at < path->region_index.Size() && path->region_index[at] < r)
        {
            ++at;
        }
        if (at == path->region_index.Size() || path->region_index[at] != r)
        {
            path->region_index.Insert(at, r);
        }
    };
    for (u32 i = 0; i < path->cells.Size(); ++i)
    {
        add(path->cells[i].x, path->cells[i].y);
        if (i > 0)
        {
            const i32 dx = path->cells[i].x - path->cells[i - 1].x;
            const i32 dy = path->cells[i].y - path->cells[i - 1].y;
            if (dx != 0 && dy != 0)
            {
                add(path->cells[i - 1].x + dx, path->cells[i - 1].y);
                add(path->cells[i - 1].x, path->cells[i - 1].y + dy);
            }
        }
    }
    for (u32 i = 0; i < path->region_index.Size(); ++i)
    {
        path->region_generation.Push(map.RegionGeneration(path->region_index[i]));
    }
    return Status::Ok;
}

bool GridQuery::LineOfSight(const GridMap& map, GridCell a, GridCell b, const Filter& filter)
{
    const AreaId area = map.Area(a.x, a.y);
    const auto ok = [&](i32 x, i32 y) { return map.Passable(x, y, filter) && map.Area(x, y) == area; };
    i32 x = a.x;
    i32 y = a.y;
    const i32 adx = b.x > a.x ? b.x - a.x : a.x - b.x;
    const i32 ady = b.y > a.y ? b.y - a.y : a.y - b.y;
    const i32 sx = b.x > a.x ? 1 : -1;
    const i32 sy = b.y > a.y ? 1 : -1;
    i32 n = 1 + adx + ady;
    i32 error = adx - ady;
    const i32 dx2 = adx * 2;
    const i32 dy2 = ady * 2;
    for (; n > 0; --n)
    {
        if (!ok(x, y))
        {
            return false;
        }
        if (x == b.x && y == b.y)
        {
            return true;
        }
        if (error > 0)
        {
            x += sx;
            error -= dy2;
        }
        else if (error < 0)
        {
            y += sy;
            error += dx2;
        }
        else
        {
            // The line runs exactly through a corner: the two cells beside it obey the corner rule.
            const bool px = ok(x + sx, y);
            const bool py = ok(x, y + sy);
            const GridCorners rule = map.Config().corners;
            if ((rule == GridCorners::Never && !(px && py)) || (rule == GridCorners::OneSide && !(px || py)))
            {
                return false;
            }
            x += sx;
            y += sy;
            error += dx2 - dy2;
            --n;
        }
    }
    return true;
}

void GridQuery::Smooth(const GridMap& map, const GridPath& path, const Filter& filter, const Vec3& start_pos,
                       const Vec3& end_pos, Vector<Vec3>* out)
{
    out->Clear();
    const u32 count = static_cast<u32>(path.cells.Size());
    if (count == 0)
    {
        return;
    }
    GridCell here;
    const bool start_in = map.CellAt(start_pos, &here) && here == path.cells[0];
    out->Push(start_in ? start_pos : map.CenterOf(path.cells[0].x, path.cells[0].y));
    u32 anchor = 0;
    while (anchor + 1 < count)
    {
        u32 far = anchor + 1;
        for (u32 j = count - 1; j > anchor + 1; --j)
        {
            if (LineOfSight(map, path.cells[anchor], path.cells[j], filter))
            {
                far = j;
                break;
            }
        }
        anchor = far;
        const GridCell c = path.cells[anchor];
        GridCell there;
        const bool end_in = anchor + 1 == count && map.CellAt(end_pos, &there) && there == c;
        out->Push(end_in ? end_pos : map.CenterOf(c.x, c.y));
    }
}

// ---- FlowField ----

Status FlowField::Build(const GridMap& map, GridCell goal, const Filter& filter)
{
    dist_.Clear();
    next_.Clear();
    generations_.Clear();
    config_ = GridConfig();
    const GridConfig& cfg = map.Config();
    if (cfg.width == 0 || !map.InBounds(goal.x, goal.y) || filter.Validate() != Status::Ok)
    {
        return Status::InvalidParam;
    }
    if (!map.Passable(goal.x, goal.y, filter))
    {
        return Status::NotFound;
    }
    config_ = cfg;
    goal_ = goal;
    const u32 cells = cfg.width * cfg.height;
    dist_.Resize(cells);
    next_.Resize(cells);
    for (u32 i = 0; i < cells; ++i)
    {
        dist_[i] = kGrUnreached;
        next_[i] = i;
    }
    Vector<detail::GridHeapEntry> heap;
    const u32 gi = map.Index(goal.x, goal.y);
    dist_[gi] = 0.0f;
    detail::GridHeapPush(&heap, {0.0f, 0.0f, gi});
    const u32 dirs = GrStepCount(cfg);
    while (heap.Size() > 0)
    {
        const detail::GridHeapEntry top = detail::GridHeapPop(&heap);
        if (top.f > dist_[top.index])
        {
            continue;
        }
        const i32 nx = static_cast<i32>(top.index % cfg.width);
        const i32 ny = static_cast<i32>(top.index / cfg.width);
        for (u32 d = 0; d < dirs; ++d)
        {
            // The step from the neighbor c to this cell n goes in direction (dx, dy).
            const i32 dx = kGrSteps[d].dx;
            const i32 dy = kGrSteps[d].dy;
            const i32 cx = nx - dx;
            const i32 cy = ny - dy;
            if (!map.Passable(cx, cy, filter) || !GrAllowed(map, filter, cx, cy, dx, dy))
            {
                continue;
            }
            const f32 cand = top.f + GrStepCost(map, filter, nx, ny, dx != 0 && dy != 0);
            const u32 ci = map.Index(cx, cy);
            if (cand < dist_[ci])
            {
                dist_[ci] = cand;
                next_[ci] = top.index;
                detail::GridHeapPush(&heap, {cand, 0.0f, ci});
            }
        }
    }
    epoch_ = map.Epoch();
    generations_.Resize(map.RegionCount());
    for (u32 i = 0; i < generations_.Size(); ++i)
    {
        generations_[i] = map.RegionGeneration(i);
    }
    return Status::Ok;
}

f32 FlowField::Distance(GridCell cell) const
{
    if (config_.width == 0 || cell.x < 0 || cell.y < 0 || static_cast<u32>(cell.x) >= config_.width ||
        static_cast<u32>(cell.y) >= config_.height)
    {
        return -1.0f;
    }
    const f32 d = dist_[static_cast<u32>(cell.y) * config_.width + static_cast<u32>(cell.x)];
    return d >= kGrUnreached ? -1.0f : d;
}

bool FlowField::Next(GridCell cell, GridCell* next) const
{
    if (Distance(cell) <= 0.0f)
    {
        return false;
    }
    const u32 n = next_[static_cast<u32>(cell.y) * config_.width + static_cast<u32>(cell.x)];
    next->x = static_cast<i32>(n % config_.width);
    next->y = static_cast<i32>(n / config_.width);
    return true;
}

Vec3 FlowField::SampleFlow(GridCell cell) const
{
    GridCell n;
    if (!Next(cell, &n))
    {
        return Vec3(0.0f, 0.0f, 0.0f);
    }
    const f32 dx = static_cast<f32>(n.x - cell.x);
    const f32 dy = static_cast<f32>(n.y - cell.y);
    const f32 len = Sqrt(dx * dx + dy * dy);
    return Vec3(dx / len, 0.0f, dy / len);
}

bool FlowField::IsCurrent(const GridMap& map) const
{
    if (config_.width == 0 || map.Epoch() != epoch_ || map.Config().width != config_.width ||
        map.Config().height != config_.height || map.RegionCount() != generations_.Size())
    {
        return false;
    }
    for (u32 i = 0; i < generations_.Size(); ++i)
    {
        if (map.RegionGeneration(i) != generations_[i])
        {
            return false;
        }
    }
    return true;
}

}  // namespace vse::nav
