#include "navigation/nav_compact.h"

#include "algorithm.h"
#include "lang/scalar.h"
#include "log/assert.h"
#include "navigation/nav_math.h"

namespace vse::nav
{

namespace
{

constexpr i32 kDx[4] = {-1, 0, 1, 0};
constexpr i32 kDz[4] = {0, 1, 0, -1};
constexpr i32 kOpen = 0x10000;  // the free height of a span with nothing above it

bool FiniteRange(f32 a, f32 b)
{
    return IsFinite(a) && IsFinite(b) && a < b;
}

}  // namespace

Status MakeBoxVolume(const Aabb& box, AreaId area, AreaVolume* out)
{
    if (area >= kMaxAreas || box.IsEmpty() || !IsFinitePoint(box.min) || !IsFinitePoint(box.max))
    {
        return Status::InvalidParam;
    }
    AreaVolume v;
    v.shape = VolumeShape::Box;
    v.area = area;
    v.min = box.min;
    v.max = box.max;
    v.min_y = box.min.y;
    v.max_y = box.max.y;
    *out = v;
    return Status::Ok;
}

Status MakeCylinderVolume(const Vec3& centre, f32 radius, f32 min_y, f32 max_y, AreaId area, AreaVolume* out)
{
    if (area >= kMaxAreas || !IsFinitePoint(centre) || !IsFinite(radius) || radius <= 0.0f ||
        !FiniteRange(min_y, max_y))
    {
        return Status::InvalidParam;
    }
    AreaVolume v;
    v.shape = VolumeShape::Cylinder;
    v.area = area;
    v.min = centre;
    v.radius = radius;
    v.min_y = min_y;
    v.max_y = max_y;
    *out = v;
    return Status::Ok;
}

Status MakePolygonVolume(Span<const Vec3> vertices, f32 min_y, f32 max_y, AreaId area, AreaVolume* out)
{
    const u32 n = static_cast<u32>(vertices.Size());
    if (area >= kMaxAreas || n < 3 || n > kMaxVolumeVertices || !FiniteRange(min_y, max_y))
    {
        return Status::InvalidParam;
    }
    bool positive = false;
    bool negative = false;
    for (u32 i = 0; i < n; ++i)
    {
        if (!IsFinitePoint(vertices[i]))
        {
            return Status::InvalidParam;
        }
        const f32 turn = TriangleArea2XZ(vertices[(i + n - 1) % n], vertices[i], vertices[(i + 1) % n]);
        positive = positive || turn > 0.0f;
        negative = negative || turn < 0.0f;
    }
    if ((positive && negative) || PolygonArea2XZ(vertices.Data(), n) == 0.0f)
    {
        return Status::InvalidParam;
    }
    AreaVolume v;
    v.shape = VolumeShape::Polygon;
    v.area = area;
    v.min_y = min_y;
    v.max_y = max_y;
    v.vertex_count = n;
    for (u32 i = 0; i < n; ++i)
    {
        v.vertices[i] = vertices[i];
    }
    *out = v;
    return Status::Ok;
}

u32 RadiusCells(const AgentType& agent, f32 cell_size)
{
    const f64 size = IsFinite(cell_size) && cell_size > 0.0f ? static_cast<f64>(cell_size) : 1.0;
    const f64 cells = Ceil(static_cast<f64>(agent.radius) / size);
    if (!(cells >= 1.0))  // also a number that is not a number
    {
        return 1u;
    }
    return cells >= 4294967295.0 ? 0xFFFFFFFFu : static_cast<u32>(cells);
}

Status CompactHeightField::Build(const SolidHeightField& solid, CompactHeightField* out)
{
    *out = CompactHeightField();
    if (solid.Width() == 0 || solid.Depth() == 0)
    {
        return Status::InvalidParam;
    }
    CompactHeightField field;
    field.width_ = solid.Width();
    field.depth_ = solid.Depth();
    field.agent_height_ = solid.HeightVoxels();
    field.climb_ = solid.ClimbVoxels();
    field.origin_ = solid.Origin();
    field.cell_size_ = solid.CellSize();
    field.cell_height_ = solid.CellHeight();
    const usize columns = static_cast<usize>(field.width_) * field.depth_;
    field.first_.Resize(columns);
    field.count_.Resize(columns);
    for (u32 z = 0; z < field.depth_; ++z)
    {
        for (u32 x = 0; x < field.width_; ++x)
        {
            const usize c = field.Column(x, z);
            field.first_[c] = static_cast<u32>(field.spans_.Size());
            u32 n = 0;
            for (u32 s = solid.First(x, z); s != kNoSpan; s = solid.At(s).next)
            {
                const SolidSpan& span = solid.At(s);
                if (span.area == kAreaNotWalkable)
                {
                    continue;
                }
                if (n >= kMaxLayers)
                {
                    return Status::Budget;
                }
                CompactSpan cs;
                cs.y = span.max;
                const i32 top = span.next != kNoSpan ? static_cast<i32>(solid.At(span.next).min) : kOpen;
                const i32 free_height = top - static_cast<i32>(span.max);
                cs.height = static_cast<u16>(free_height > 0xFFFF ? 0xFFFF : free_height);
                cs.area = span.area;
                field.spans_.Push(cs);
                ++n;
            }
            field.count_[c] = static_cast<u8>(n);
        }
    }
    // The links: the first span of the neighbour column that opens wide enough and is within the climb.
    for (u32 z = 0; z < field.depth_; ++z)
    {
        for (u32 x = 0; x < field.width_; ++x)
        {
            const usize c = field.Column(x, z);
            for (u32 i = 0; i < field.count_[c]; ++i)
            {
                CompactSpan& span = field.spans_[field.first_[c] + i];
                const i32 floor = span.y;
                const i32 ceiling = floor + span.height;
                for (u32 dir = 0; dir < 4; ++dir)
                {
                    const i32 nx = static_cast<i32>(x) + kDx[dir];
                    const i32 nz = static_cast<i32>(z) + kDz[dir];
                    if (nx < 0 || nz < 0 || nx >= static_cast<i32>(field.width_) ||
                        nz >= static_cast<i32>(field.depth_))
                    {
                        continue;
                    }
                    const usize nc = field.Column(static_cast<u32>(nx), static_cast<u32>(nz));
                    for (u32 k = 0; k < field.count_[nc]; ++k)
                    {
                        const CompactSpan& other = field.spans_[field.first_[nc] + k];
                        const i32 n_floor = other.y;
                        const i32 n_ceiling = n_floor + other.height;
                        const i32 bottom = Max(floor, n_floor);
                        const i32 top = Min(ceiling, n_ceiling);
                        if (top - bottom >= field.agent_height_ && Abs(n_floor - floor) <= field.climb_)
                        {
                            span.link[dir] = static_cast<u8>(k);
                            break;
                        }
                    }
                }
            }
        }
    }
    *out = Move(field);
    return Status::Ok;
}

const CompactSpan& CompactHeightField::At(u32 index) const
{
    ENGINE_ASSERT(index < spans_.Size(), "a span index comes from First or Neighbor");
    return spans_[index];
}

void CompactHeightField::Clone(CompactHeightField* out) const
{
    out->width_ = width_;
    out->depth_ = depth_;
    out->agent_height_ = agent_height_;
    out->climb_ = climb_;
    out->origin_ = origin_;
    out->cell_size_ = cell_size_;
    out->cell_height_ = cell_height_;
    out->first_.Resize(first_.Size());
    out->count_.Resize(count_.Size());
    out->spans_.Resize(spans_.Size());
    for (usize i = 0; i < first_.Size(); ++i)
    {
        out->first_[i] = first_[i];
    }
    for (usize i = 0; i < count_.Size(); ++i)
    {
        out->count_[i] = count_[i];
    }
    for (usize i = 0; i < spans_.Size(); ++i)
    {
        out->spans_[i] = spans_[i];
    }
}

u32 CompactHeightField::WalkableCount() const
{
    u32 n = 0;
    for (const CompactSpan& s : spans_)
    {
        n += s.area != kAreaNotWalkable ? 1u : 0u;
    }
    return n;
}

u32 CompactHeightField::Neighbor(u32 x, u32 z, u32 span, u32 dir) const
{
    if (span >= spans_.Size() || dir >= 4 || spans_[span].link[dir] == kNoLink)
    {
        return kNoSpan;
    }
    const i32 nx = static_cast<i32>(x) + kDx[dir];
    const i32 nz = static_cast<i32>(z) + kDz[dir];
    if (nx < 0 || nz < 0 || nx >= static_cast<i32>(width_) || nz >= static_cast<i32>(depth_))
    {
        return kNoSpan;
    }
    return first_[Column(static_cast<u32>(nx), static_cast<u32>(nz))] + spans_[span].link[dir];
}

Vec3 CompactHeightField::Position(u32 x, u32 z, u32 span) const
{
    const f32 y = span < spans_.Size() ? static_cast<f32>(spans_[span].y) : 0.0f;
    return Vec3(origin_.x + (static_cast<f32>(x) + 0.5f) * cell_size_, origin_.y + y * cell_height_,
                origin_.z + (static_cast<f32>(z) + 0.5f) * cell_size_);
}

void CompactHeightField::BorderDistances(Vector<u8>* out) const
{
    const u32 count = static_cast<u32>(spans_.Size());
    out->Resize(count);
    for (u32 i = 0; i < count; ++i)
    {
        (*out)[i] = 255;
    }
    // Edge spans are 0: a missing link or a neighbour that is not walkable.
    for (u32 z = 0; z < depth_; ++z)
    {
        for (u32 x = 0; x < width_; ++x)
        {
            const usize c = Column(x, z);
            for (u32 i = 0; i < count_[c]; ++i)
            {
                const u32 index = first_[c] + i;
                if (spans_[index].area == kAreaNotWalkable)
                {
                    (*out)[index] = 0;
                    continue;
                }
                for (u32 dir = 0; dir < 4; ++dir)
                {
                    const u32 n = Neighbor(x, z, index, dir);
                    if (n == kNoSpan || spans_[n].area == kAreaNotWalkable)
                    {
                        (*out)[index] = 0;
                        break;
                    }
                }
            }
        }
    }
    // Pass one runs from the first column and row: the neighbours at -X and -Z are final.
    for (u32 z = 0; z < depth_; ++z)
    {
        for (u32 x = 0; x < width_; ++x)
        {
            const usize c = Column(x, z);
            for (u32 i = 0; i < count_[c]; ++i)
            {
                const u32 index = first_[c] + i;
                u8& dist = (*out)[index];
                const u32 west = Neighbor(x, z, index, 0);
                if (west != kNoSpan)
                {
                    dist = static_cast<u8>(Min<u32>(dist, Min<u32>((*out)[west] + 2u, 255u)));
                    const u32 diag = Neighbor(x - 1, z, west, 3);  // west, then -Z
                    if (diag != kNoSpan)
                    {
                        dist = static_cast<u8>(Min<u32>(dist, Min<u32>((*out)[diag] + 3u, 255u)));
                    }
                }
                const u32 south = Neighbor(x, z, index, 3);
                if (south != kNoSpan)
                {
                    dist = static_cast<u8>(Min<u32>(dist, Min<u32>((*out)[south] + 2u, 255u)));
                    const u32 diag = Neighbor(x, z - 1, south, 2);  // -Z, then +X
                    if (diag != kNoSpan)
                    {
                        dist = static_cast<u8>(Min<u32>(dist, Min<u32>((*out)[diag] + 3u, 255u)));
                    }
                }
            }
        }
    }
    // Pass two runs from the last: the neighbours at +X and +Z.
    for (u32 z = depth_; z-- > 0;)
    {
        for (u32 x = width_; x-- > 0;)
        {
            const usize c = Column(x, z);
            for (u32 i = 0; i < count_[c]; ++i)
            {
                const u32 index = first_[c] + i;
                u8& dist = (*out)[index];
                const u32 east = Neighbor(x, z, index, 2);
                if (east != kNoSpan)
                {
                    dist = static_cast<u8>(Min<u32>(dist, Min<u32>((*out)[east] + 2u, 255u)));
                    const u32 diag = Neighbor(x + 1, z, east, 1);  // +X, then +Z
                    if (diag != kNoSpan)
                    {
                        dist = static_cast<u8>(Min<u32>(dist, Min<u32>((*out)[diag] + 3u, 255u)));
                    }
                }
                const u32 north = Neighbor(x, z, index, 1);
                if (north != kNoSpan)
                {
                    dist = static_cast<u8>(Min<u32>(dist, Min<u32>((*out)[north] + 2u, 255u)));
                    const u32 diag = Neighbor(x, z + 1, north, 0);  // +Z, then -X
                    if (diag != kNoSpan)
                    {
                        dist = static_cast<u8>(Min<u32>(dist, Min<u32>((*out)[diag] + 3u, 255u)));
                    }
                }
            }
        }
    }
}

void CompactHeightField::ErodeWalkableArea(u32 radius_cells)
{
    if (radius_cells == 0 || spans_.Size() == 0)
    {
        return;
    }
    Vector<u8> dist;
    BorderDistances(&dist);
    const u32 keep = radius_cells > 127 ? 254u : radius_cells * 2u;
    for (u32 i = 0; i < spans_.Size(); ++i)
    {
        if (dist[i] < keep)
        {
            spans_[i].area = kAreaNotWalkable;
        }
    }
}

void CompactHeightField::PaintVolumes(Span<const AreaVolume> volumes)
{
    if (spans_.Size() == 0 || !(cell_size_ > 0.0f))
    {
        return;
    }
    for (const AreaVolume& v : volumes)
    {
        if (v.vertex_count > kMaxVolumeVertices || (v.shape == VolumeShape::Polygon && v.vertex_count < 3))
        {
            continue;  // a volume that was not made by the Make functions
        }
        // The columns the volume's box covers.
        f32 lo_x = v.min.x;
        f32 hi_x = v.max.x;
        f32 lo_z = v.min.z;
        f32 hi_z = v.max.z;
        if (v.shape == VolumeShape::Cylinder)
        {
            lo_x = v.min.x - v.radius;
            hi_x = v.min.x + v.radius;
            lo_z = v.min.z - v.radius;
            hi_z = v.min.z + v.radius;
        }
        else if (v.shape == VolumeShape::Polygon)
        {
            lo_x = hi_x = v.vertices[0].x;
            lo_z = hi_z = v.vertices[0].z;
            for (u32 i = 1; i < v.vertex_count; ++i)
            {
                lo_x = Min(lo_x, v.vertices[i].x);
                hi_x = Max(hi_x, v.vertices[i].x);
                lo_z = Min(lo_z, v.vertices[i].z);
                hi_z = Max(hi_z, v.vertices[i].z);
            }
        }
        const f64 x0f = Floor((static_cast<f64>(lo_x) - static_cast<f64>(origin_.x)) / static_cast<f64>(cell_size_));
        const f64 x1f = Floor((static_cast<f64>(hi_x) - static_cast<f64>(origin_.x)) / static_cast<f64>(cell_size_));
        const f64 z0f = Floor((static_cast<f64>(lo_z) - static_cast<f64>(origin_.z)) / static_cast<f64>(cell_size_));
        const f64 z1f = Floor((static_cast<f64>(hi_z) - static_cast<f64>(origin_.z)) / static_cast<f64>(cell_size_));
        if (x1f < 0.0 || z1f < 0.0 || x0f >= static_cast<f64>(width_) || z0f >= static_cast<f64>(depth_))
        {
            continue;
        }
        const u32 x0 = x0f < 0.0 ? 0u : static_cast<u32>(x0f);
        const u32 z0 = z0f < 0.0 ? 0u : static_cast<u32>(z0f);
        const u32 x1 = x1f >= static_cast<f64>(width_) ? width_ - 1 : static_cast<u32>(x1f);
        const u32 z1 = z1f >= static_cast<f64>(depth_) ? depth_ - 1 : static_cast<u32>(z1f);
        for (u32 z = z0; z <= z1; ++z)
        {
            for (u32 x = x0; x <= x1; ++x)
            {
                const usize c = Column(x, z);
                for (u32 i = 0; i < count_[c]; ++i)
                {
                    CompactSpan& span = spans_[first_[c] + i];
                    if (span.area == kAreaNotWalkable)
                    {
                        continue;
                    }
                    const Vec3 p = Position(x, z, first_[c] + i);
                    if (p.y < v.min_y || p.y > v.max_y)
                    {
                        continue;
                    }
                    bool inside = false;
                    switch (v.shape)
                    {
                    case VolumeShape::Box:
                        inside = p.x >= v.min.x && p.x <= v.max.x && p.z >= v.min.z && p.z <= v.max.z;
                        break;
                    case VolumeShape::Cylinder: inside = DistanceSquaredXZ(p, v.min) <= v.radius * v.radius; break;
                    case VolumeShape::Polygon: inside = PointInConvexPolygonXZ(p, v.vertices, v.vertex_count); break;
                    }
                    if (inside)
                    {
                        span.area = v.area;
                    }
                }
            }
        }
    }
}

void CompactHeightField::MedianFilterAreas()
{
    Vector<u8> result;
    result.Resize(spans_.Size());
    for (u32 z = 0; z < depth_; ++z)
    {
        for (u32 x = 0; x < width_; ++x)
        {
            const usize c = Column(x, z);
            for (u32 i = 0; i < count_[c]; ++i)
            {
                const u32 index = first_[c] + i;
                const u8 own = spans_[index].area;
                result[index] = own;
                if (own == kAreaNotWalkable)
                {
                    continue;
                }
                // Slots 0 to 7 are the four neighbours and the four diagonals reached through them, slot 8 is the span
                // itself; a slot with nothing walkable there holds the span's own area.
                u8 around[9];
                for (u32 k = 0; k < 9; ++k)
                {
                    around[k] = own;
                }
                for (u32 dir = 0; dir < 4; ++dir)
                {
                    const u32 n = Neighbor(x, z, index, dir);
                    if (n == kNoSpan)
                    {
                        continue;
                    }
                    if (spans_[n].area != kAreaNotWalkable)
                    {
                        around[dir * 2] = spans_[n].area;
                    }
                    const u32 nx = static_cast<u32>(static_cast<i32>(x) + kDx[dir]);
                    const u32 nz = static_cast<u32>(static_cast<i32>(z) + kDz[dir]);
                    const u32 turn = (dir + 1) & 3;  // the diagonal through the next direction
                    const u32 d = Neighbor(nx, nz, n, turn);
                    if (d != kNoSpan && spans_[d].area != kAreaNotWalkable)
                    {
                        around[dir * 2 + 1] = spans_[d].area;
                    }
                }
                // The median of nine, by insertion sort (a fixed order, so the answer never depends on the platform).
                for (u32 a = 1; a < 9; ++a)
                {
                    const u8 key = around[a];
                    u32 b = a;
                    while (b > 0 && around[b - 1] > key)
                    {
                        around[b] = around[b - 1];
                        --b;
                    }
                    around[b] = key;
                }
                result[index] = around[4];
            }
        }
    }
    for (u32 i = 0; i < spans_.Size(); ++i)
    {
        spans_[i].area = result[i];
    }
}

}  // namespace vse::nav
