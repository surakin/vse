#include "navigation/nav_voxel.h"

#include "algorithm.h"
#include "containers/array.h"
#include "lang/scalar.h"
#include "log/assert.h"

namespace vse::nav
{

namespace
{

constexpr i64 kSub = kVoxelSubsteps;

// A quantised coordinate beyond this is refused: the products of the clipping then stay below 2^62.
constexpr i64 kMaxLattice = i64{1} << 30;

constexpr i32 kOpenTop = 0x10000;  // the height above the highest span of a column

i64 FloorDiv(i64 a, i64 b)
{
    i64 q = a / b;
    const i64 r = a % b;
    if (r != 0 && ((r < 0) != (b < 0)))
    {
        --q;
    }
    return q;
}

i64 CeilDiv(i64 a, i64 b)
{
    return -FloorDiv(-a, b);
}

struct Vert
{
    i64 c[3] = {0, 0, 0};  // x, y, z in sub-steps
};

// A convex polygon of at most 7 corners plus those a division adds.
struct Poly
{
    Array<Vert, 16> v;
    u32 n = 0;
    void Push(const Vert& p)
    {
        ENGINE_ASSERT(n < 16, "a convex polygon cut by lines has fewer than 16 corners");
        v[n++] = p;
    }
};

// Cuts a polygon at the line `axis` = `plane`: `low` gets the part with coordinates up to the line, `high` the part
// from it; corners on the line are in both. The new corners come from integer interpolation rounded toward minus
// infinity.
void Divide(const Poly& in, i64 plane, u32 axis, Poly* low, Poly* high)
{
    low->n = 0;
    high->n = 0;
    i64 d[16];
    for (u32 i = 0; i < in.n; ++i)
    {
        d[i] = plane - in.v[i].c[axis];
    }
    for (u32 i = 0, j = in.n - 1; i < in.n; j = i, ++i)
    {
        const bool in_a = d[j] >= 0;
        const bool in_b = d[i] >= 0;
        if (in_a != in_b)
        {
            const i64 den = d[i] - d[j];  // not zero: the signs differ
            Vert p;
            for (u32 k = 0; k < 3; ++k)
            {
                p.c[k] = in.v[i].c[k] + FloorDiv((in.v[j].c[k] - in.v[i].c[k]) * d[i], den);
            }
            p.c[axis] = plane;
            low->Push(p);
            high->Push(p);
            if (d[i] > 0)
            {
                low->Push(in.v[i]);
            }
            else if (d[i] < 0)
            {
                high->Push(in.v[i]);
            }
        }
        else
        {
            if (d[i] >= 0)
            {
                low->Push(in.v[i]);
                if (d[i] != 0)
                {
                    continue;
                }
            }
            high->Push(in.v[i]);
        }
    }
}

void AppendInt(Vector<char>* out, i64 value)
{
    if (value < 0)
    {
        out->Push('-');
        value = -value;
    }
    char digits[24];
    u32 n = 0;
    do
    {
        digits[n++] = static_cast<char>('0' + value % 10);
        value /= 10;
    } while (value != 0);
    while (n > 0)
    {
        out->Push(digits[--n]);
    }
}

}  // namespace

Status SolidHeightField::Create(const TileGrid& grid, TileCoord tile, const AgentType& agent, u32 max_spans,
                                SolidHeightField* out)
{
    *out = SolidHeightField();
    if (grid.TileCount() == 0 || !grid.Contains(tile) || Validate(agent) != Status::Ok)
    {
        return Status::InvalidParam;
    }
    const TileGridDesc& desc = grid.Desc();
    const f64 range = static_cast<f64>(grid.MaxY()) - static_cast<f64>(grid.Origin().y);
    const f64 voxels = Ceil(range / static_cast<f64>(desc.cell_height)) + 1.0;
    if (voxels > static_cast<f64>(kMaxVoxelHeight))
    {
        return Status::Budget;
    }
    SolidHeightField field;
    field.width_ = desc.tile_cells + 2 * desc.border_cells;
    field.depth_ = field.width_;
    field.height_ = static_cast<u32>(voxels);
    field.climb_ = static_cast<i32>(Floor(static_cast<f64>(agent.max_climb) / static_cast<f64>(desc.cell_height)));
    field.agent_height_ = static_cast<i32>(Ceil(static_cast<f64>(agent.height) / static_cast<f64>(desc.cell_height)));
    const f32 cosine = WalkableCosine(agent);
    field.slope_cos2_ = cosine * cosine;
    field.lattice_x_ = (static_cast<i64>(tile.x) * desc.tile_cells - static_cast<i64>(desc.border_cells)) * kSub;
    field.lattice_z_ = (static_cast<i64>(tile.z) * desc.tile_cells - static_cast<i64>(desc.border_cells)) * kSub;
    field.origin_x_ = static_cast<f64>(grid.Origin().x);
    field.origin_y_ = static_cast<f64>(grid.Origin().y);
    field.origin_z_ = static_cast<f64>(grid.Origin().z);
    field.substep_xz_ = static_cast<f64>(desc.cell_size) / static_cast<f64>(kSub);
    field.substep_y_ = static_cast<f64>(desc.cell_height) / static_cast<f64>(kSub);
    field.max_spans_ = max_spans == 0 ? 1 : max_spans;
    field.cell_size_ = desc.cell_size;
    field.cell_height_ = desc.cell_height;
    field.world_min_ = Vec3(static_cast<f32>(field.origin_x_ + static_cast<f64>(field.lattice_x_) * field.substep_xz_),
                            grid.Origin().y,
                            static_cast<f32>(field.origin_z_ + static_cast<f64>(field.lattice_z_) * field.substep_xz_));
    field.heads_.Resize(static_cast<usize>(field.width_) * field.depth_);
    for (u32& head : field.heads_)
    {
        head = kNoSpan;
    }
    *out = Move(field);
    return Status::Ok;
}

const SolidSpan& SolidHeightField::At(u32 index) const
{
    ENGINE_ASSERT(index < spans_.Size(), "a span index comes from First or next");
    return spans_[index];
}

u32 SolidHeightField::WalkableCount() const
{
    u32 count = 0;
    for (u32 head : heads_)
    {
        for (u32 s = head; s != kNoSpan; s = spans_[s].next)
        {
            count += spans_[s].area != kAreaNotWalkable ? 1u : 0u;
        }
    }
    return count;
}

u32 SolidHeightField::AddSpan(u32 column, u32 min, u32 max, u8 area, Status* status)
{
    *status = Status::Ok;
    u32 prev = kNoSpan;
    u32 cur = heads_[column];
    u32 lo = min;
    u32 hi = max;
    u8 merged_area = area;
    while (cur != kNoSpan)
    {
        SolidSpan& s = spans_[cur];
        if (s.min > hi)
        {
            break;
        }
        if (s.max < lo)
        {
            prev = cur;
            cur = s.next;
            continue;
        }
        // Overlapping or touching: the areas first (against the top gathered so far, so the order of the triangles does
        // not matter), then one span from the lowest bottom to the highest top.
        const i32 gap = static_cast<i32>(hi) - static_cast<i32>(s.max);
        if (gap <= climb_ && gap >= -climb_)
        {
            merged_area = merged_area > s.area ? merged_area : s.area;
        }
        else if (gap < 0)
        {
            merged_area = s.area;  // the existing top is higher by more than the climb
        }
        if (s.min < lo)
        {
            lo = s.min;
        }
        if (s.max > hi)
        {
            hi = s.max;
        }
        const u32 next = s.next;
        if (prev != kNoSpan)
        {
            spans_[prev].next = next;
        }
        else
        {
            heads_[column] = next;
        }
        s.next = free_;
        free_ = cur;
        --live_;
        cur = next;
    }
    u32 slot;
    if (free_ != kNoSpan)
    {
        slot = free_;
        free_ = spans_[slot].next;
    }
    else
    {
        if (live_ >= max_spans_)
        {
            *status = Status::Budget;
            return kNoSpan;
        }
        slot = static_cast<u32>(spans_.Size());
        spans_.Push(SolidSpan());
    }
    ++live_;
    SolidSpan& n = spans_[slot];
    n.min = static_cast<u16>(lo);
    n.max = static_cast<u16>(hi);
    n.area = merged_area;
    n.next = cur;
    if (prev != kNoSpan)
    {
        spans_[prev].next = slot;
    }
    else
    {
        heads_[column] = slot;
    }
    return slot;
}

Status SolidHeightField::RasterizeOne(const SourceTriangle& tri)
{
    // The slope test on the original corners: `+ - *` and comparisons only, the same on every machine.
    const Vec3 e1 = tri.b - tri.a;
    const Vec3 e2 = tri.c - tri.a;
    const f32 nx = e1.y * e2.z - e1.z * e2.y;
    const f32 ny = e1.z * e2.x - e1.x * e2.z;
    const f32 nz = e1.x * e2.y - e1.y * e2.x;
    const bool walkable = ny > 0.0f && ny * ny >= slope_cos2_ * (nx * nx + ny * ny + nz * nz);
    const u8 area = walkable ? tri.area : kAreaNotWalkable;

    Poly poly;
    i64 lo[3] = {0, 0, 0};
    i64 hi[3] = {0, 0, 0};
    const Vec3* corners[3] = {&tri.a, &tri.b, &tri.c};
    for (u32 k = 0; k < 3; ++k)
    {
        Vert v;
        v.c[0] = static_cast<i64>(Floor((static_cast<f64>(corners[k]->x) - origin_x_) / substep_xz_ + 0.5)) -
                 lattice_x_;
        v.c[1] = static_cast<i64>(Floor((static_cast<f64>(corners[k]->y) - origin_y_) / substep_y_ + 0.5));
        v.c[2] = static_cast<i64>(Floor((static_cast<f64>(corners[k]->z) - origin_z_) / substep_xz_ + 0.5)) -
                 lattice_z_;
        for (u32 a = 0; a < 3; ++a)
        {
            if (v.c[a] > kMaxLattice || v.c[a] < -kMaxLattice)
            {
                return Status::InvalidParam;
            }
            lo[a] = k == 0 || v.c[a] < lo[a] ? v.c[a] : lo[a];
            hi[a] = k == 0 || v.c[a] > hi[a] ? v.c[a] : hi[a];
        }
        poly.Push(v);
    }
    // The cell columns that the triangle covers (a box ending exactly on a line does not reach the next column).
    i64 x0 = FloorDiv(lo[0], kSub);
    i64 x1 = CeilDiv(hi[0], kSub) - 1;
    i64 z0 = FloorDiv(lo[2], kSub);
    i64 z1 = CeilDiv(hi[2], kSub) - 1;
    x1 = x1 < x0 ? x0 : x1;
    z1 = z1 < z0 ? z0 : z1;
    x0 = x0 < 0 ? 0 : x0;
    z0 = z0 < 0 ? 0 : z0;
    x1 = x1 > static_cast<i64>(width_) - 1 ? static_cast<i64>(width_) - 1 : x1;
    z1 = z1 > static_cast<i64>(depth_) - 1 ? static_cast<i64>(depth_) - 1 : z1;
    if (x0 > x1 || z0 > z1)
    {
        return Status::Ok;
    }
    Poly discard;
    Poly rest;
    Poly row;
    Poly cell;
    Poly col_rest;
    Divide(poly, z0 * kSub, 2, &discard, &rest);
    for (i64 z = z0; z <= z1; ++z)
    {
        Divide(rest, (z + 1) * kSub, 2, &row, &poly);
        rest = poly;
        if (row.n < 3)
        {
            continue;
        }
        Divide(row, x0 * kSub, 0, &discard, &col_rest);
        for (i64 x = x0; x <= x1; ++x)
        {
            Divide(col_rest, (x + 1) * kSub, 0, &cell, &poly);
            col_rest = poly;
            if (cell.n < 3)
            {
                continue;
            }
            i64 y_min = cell.v[0].c[1];
            i64 y_max = cell.v[0].c[1];
            for (u32 i = 1; i < cell.n; ++i)
            {
                y_min = y_min < cell.v[i].c[1] ? y_min : cell.v[i].c[1];
                y_max = y_max > cell.v[i].c[1] ? y_max : cell.v[i].c[1];
            }
            i64 s_min = FloorDiv(y_min, kSub);
            i64 s_max = CeilDiv(y_max, kSub);
            if (s_max <= s_min)
            {
                s_max = s_min + 1;
            }
            s_min = s_min < 0 ? 0 : s_min;
            s_max = s_max > static_cast<i64>(height_) ? static_cast<i64>(height_) : s_max;
            if (s_max <= s_min)
            {
                continue;
            }
            Status status;
            AddSpan(static_cast<u32>(z) * width_ + static_cast<u32>(x), static_cast<u32>(s_min),
                    static_cast<u32>(s_max), area, &status);
            if (status != Status::Ok)
            {
                return status;
            }
        }
    }
    return Status::Ok;
}

Status SolidHeightField::Rasterize(const TriangleSet& triangles, Span<const u32> indices)
{
    for (const u32 index : indices)
    {
        if (index >= triangles.Count())
        {
            return Status::InvalidParam;
        }
    }
    for (const u32 index : indices)
    {
        const Status s = RasterizeOne(triangles.At(index));
        if (s != Status::Ok)
        {
            return s;
        }
    }
    return Status::Ok;
}

void SolidHeightField::FilterLowHangingObstacles()
{
    for (u32 head : heads_)
    {
        bool prev_walkable = false;
        u8 prev_area = 0;
        u32 prev = kNoSpan;
        for (u32 s = head; s != kNoSpan; s = spans_[s].next)
        {
            SolidSpan& span = spans_[s];
            const bool walkable = span.area != kAreaNotWalkable;
            if (!walkable && prev_walkable && static_cast<i32>(span.max) - static_cast<i32>(spans_[prev].max) <= climb_)
            {
                span.area = prev_area;
            }
            prev = s;
            prev_walkable = walkable;
            prev_area = span.area;
        }
    }
}

void SolidHeightField::FilterLedges()
{
    static const i32 kDx[4] = {-1, 0, 1, 0};
    static const i32 kDz[4] = {0, -1, 0, 1};
    for (u32 z = 0; z < depth_; ++z)
    {
        for (u32 x = 0; x < width_; ++x)
        {
            for (u32 s = heads_[static_cast<usize>(z) * width_ + x]; s != kNoSpan; s = spans_[s].next)
            {
                SolidSpan& span = spans_[s];
                if (span.area == kAreaNotWalkable)
                {
                    continue;
                }
                const i32 bottom = span.max;
                const i32 top = span.next != kNoSpan ? spans_[span.next].min : kOpenTop;
                i32 min_neighbor = kOpenTop;
                i32 access_min = bottom;
                i32 access_max = bottom;
                for (u32 dir = 0; dir < 4; ++dir)
                {
                    const i32 nx = static_cast<i32>(x) + kDx[dir];
                    const i32 nz = static_cast<i32>(z) + kDz[dir];
                    if (nx < 0 || nz < 0 || nx >= static_cast<i32>(width_) || nz >= static_cast<i32>(depth_))
                    {
                        min_neighbor = Min(min_neighbor, -climb_ - bottom);
                        continue;
                    }
                    u32 n = heads_[static_cast<usize>(nz) * width_ + static_cast<u32>(nx)];
                    // The gap between the world's floor and the neighbour's first span.
                    i32 n_bottom = -climb_;
                    i32 n_top = n != kNoSpan ? static_cast<i32>(spans_[n].min) : kOpenTop;
                    if (Min(top, n_top) - Max(bottom, n_bottom) > agent_height_)
                    {
                        min_neighbor = Min(min_neighbor, n_bottom - bottom);
                    }
                    for (; n != kNoSpan; n = spans_[n].next)
                    {
                        n_bottom = spans_[n].max;
                        n_top = spans_[n].next != kNoSpan ? static_cast<i32>(spans_[spans_[n].next].min) : kOpenTop;
                        if (Min(top, n_top) - Max(bottom, n_bottom) > agent_height_)
                        {
                            min_neighbor = Min(min_neighbor, n_bottom - bottom);
                            if (Abs(n_bottom - bottom) <= climb_)
                            {
                                access_min = Min(access_min, n_bottom);
                                access_max = Max(access_max, n_bottom);
                            }
                        }
                    }
                }
                if (min_neighbor < -climb_ || access_max - access_min > climb_)
                {
                    span.area = kAreaNotWalkable;
                }
            }
        }
    }
}

void SolidHeightField::FilterLowHeadroom()
{
    for (u32 head : heads_)
    {
        for (u32 s = head; s != kNoSpan; s = spans_[s].next)
        {
            SolidSpan& span = spans_[s];
            const i32 bottom = span.max;
            const i32 top = span.next != kNoSpan ? static_cast<i32>(spans_[span.next].min) : kOpenTop;
            if (top - bottom < agent_height_)
            {
                span.area = kAreaNotWalkable;
            }
        }
    }
}

void SolidHeightField::Dump(Vector<char>* out) const
{
    out->Clear();
    for (u32 z = 0; z < depth_; ++z)
    {
        for (u32 x = 0; x < width_; ++x)
        {
            const u32 head = heads_[static_cast<usize>(z) * width_ + x];
            if (head == kNoSpan)
            {
                continue;
            }
            AppendInt(out, x);
            out->Push(' ');
            AppendInt(out, z);
            out->Push(':');
            for (u32 s = head; s != kNoSpan; s = spans_[s].next)
            {
                out->Push(' ');
                out->Push('[');
                AppendInt(out, spans_[s].min);
                out->Push(',');
                AppendInt(out, spans_[s].max);
                out->Push(')');
                AppendInt(out, spans_[s].area);
            }
            out->Push('\n');
        }
    }
}

}  // namespace vse::nav
