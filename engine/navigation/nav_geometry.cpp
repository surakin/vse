#include "navigation/nav_geometry.h"

#include "asset/height_map.h"
#include "log/assert.h"
#include "algorithm.h"
#include "lang/scalar.h"
#include "renderer/instance_set.h"
#include "renderer/mesh.h"

namespace vse::nav
{

namespace
{

bool CornerInRange(const Vec3& p)
{
    return Abs(p.x) <= kMaxWorldCoordinate && Abs(p.y) <= kMaxWorldCoordinate && Abs(p.z) <= kMaxWorldCoordinate;
}

// Whether the box of a triangle overlaps a bound (touching counts).
bool TriangleTouches(const Vec3& a, const Vec3& b, const Vec3& c, const Aabb& bound)
{
    const f32 lo_x = Min(a.x, Min(b.x, c.x));
    const f32 hi_x = Max(a.x, Max(b.x, c.x));
    const f32 lo_y = Min(a.y, Min(b.y, c.y));
    const f32 hi_y = Max(a.y, Max(b.y, c.y));
    const f32 lo_z = Min(a.z, Min(b.z, c.z));
    const f32 hi_z = Max(a.z, Max(b.z, c.z));
    return hi_x >= bound.min.x && lo_x <= bound.max.x && hi_y >= bound.min.y && lo_y <= bound.max.y &&
           hi_z >= bound.min.z && lo_z <= bound.max.z;
}

// The chunk origin is kept in f64 so a far instance stays exact: add the offset there, narrow once.
Vec3 InstancePosition(const Vec3d& origin, const Vec3& offset)
{
    return Vec3(static_cast<f32>(origin.x + static_cast<f64>(offset.x)),
                static_cast<f32>(origin.y + static_cast<f64>(offset.y)),
                static_cast<f32>(origin.z + static_cast<f64>(offset.z)));
}

bool FiniteTransform(const Transform& t)
{
    return IsFinitePoint(t.position) && IsFinitePoint(t.scale) && IsFinite(t.rotation.x) && IsFinite(t.rotation.y) &&
           IsFinite(t.rotation.z) && IsFinite(t.rotation.w);
}

Vec3 Place(const Transform& t, const Vec3& local)
{
    return t.position + t.rotation.RotateVector(Vec3(local.x * t.scale.x, local.y * t.scale.y, local.z * t.scale.z));
}

// The eight corners of a box, transformed, as one box.
Aabb TransformedBox(const Transform& t, const Aabb& box)
{
    Aabb out = Aabb::Empty();
    for (u32 i = 0; i < 8; ++i)
    {
        const Vec3 corner((i & 1) ? box.max.x : box.min.x, (i & 2) ? box.max.y : box.min.y,
                          (i & 4) ? box.max.z : box.min.z);
        const Vec3 p = Place(t, corner);
        out.min = Vec3(Min(out.min.x, p.x), Min(out.min.y, p.y), Min(out.min.z, p.z));
        out.max = Vec3(Max(out.max.x, p.x), Max(out.max.y, p.y), Max(out.max.z, p.z));
    }
    return out;
}

bool BoxesTouch(const Aabb& a, const Aabb& b)
{
    return a.max.x >= b.min.x && a.min.x <= b.max.x && a.max.y >= b.min.y && a.min.y <= b.max.y && a.max.z >= b.min.z &&
           a.min.z <= b.max.z;
}

// The triangles of a list mesh placed by `placement` that touch `bound`, numbered from `first_index`.
Status EmitMesh(const renderer::MeshData& mesh, const Transform& placement, AreaId area, const Aabb& bound, u32 source,
                u32 first_index, TriangleSet* out)
{
    const u32 count = mesh.IndexCount() / 3;
    const bool mirrored = placement.scale.x * placement.scale.y * placement.scale.z < 0.0f;
    for (u32 t = 0; t < count; ++t)
    {
        const f32* pa = mesh.PositionAt(mesh.IndexAt(t * 3));
        const f32* pb = mesh.PositionAt(mesh.IndexAt(t * 3 + 1));
        const f32* pc = mesh.PositionAt(mesh.IndexAt(t * 3 + 2));
        const Vec3 a = Place(placement, Vec3(pa[0], pa[1], pa[2]));
        Vec3 b = Place(placement, Vec3(pb[0], pb[1], pb[2]));
        Vec3 c = Place(placement, Vec3(pc[0], pc[1], pc[2]));
        if (mirrored)
        {
            // A mirrored placement turns every face inside out; turn the winding back so the faces keep their side.
            const Vec3 swap = b;
            b = c;
            c = swap;
        }
        if (!(IsFinitePoint(a) && IsFinitePoint(b) && IsFinitePoint(c)) || TriangleTouches(a, b, c, bound))
        {
            const Status s = out->Add(a, b, c, area, source, first_index + t);
            if (s != Status::Ok)
            {
                return s;
            }
        }
    }
    return Status::Ok;
}

}  // namespace

TriangleSet::TriangleSet(u32 max_triangles)
    : limit_(max_triangles == 0 ? 1 : (max_triangles > kMaxTriangleLimit ? kMaxTriangleLimit : max_triangles))
{
}

Status TriangleSet::Add(const Vec3& a, const Vec3& b, const Vec3& c, AreaId area, u32 source, u32 index)
{
    if (area >= kMaxAreas)
    {
        return Status::InvalidParam;
    }
    if (!IsFinitePoint(a) || !IsFinitePoint(b) || !IsFinitePoint(c))
    {
        ++stats_.dropped_non_finite;
        return Status::Ok;
    }
    if (!CornerInRange(a) || !CornerInRange(b) || !CornerInRange(c))
    {
        return Status::InvalidParam;
    }
    const Vec3 n = (b - a).Cross(c - a);
    if (n.x == 0.0f && n.y == 0.0f && n.z == 0.0f)
    {
        ++stats_.dropped_degenerate;
        return Status::Ok;
    }
    if (triangles_.Size() >= limit_)
    {
        return Status::Budget;
    }
    SourceTriangle t;
    t.a = a;
    t.b = b;
    t.c = c;
    t.area = area;
    t.source = source;
    t.index = index;
    triangles_.Push(t);
    return Status::Ok;
}

const SourceTriangle& TriangleSet::At(u32 i) const
{
    ENGINE_ASSERT(i < triangles_.Size(), "TriangleSet::At: the index is out of range");
    return triangles_[i];
}

void TriangleSet::Clear()
{
    triangles_.Clear();
    stats_ = CleanStats();
}

MeshSource::MeshSource(const renderer::MeshDataConstPtr& mesh, const Transform& placement, AreaId area)
    : mesh_(mesh), placement_(placement), area_(area)
{
}

Status MeshSource::GetBounds(Aabb* out) const
{
    if (mesh_.Get() == nullptr || !mesh_->Valid() || !FiniteTransform(placement_))
    {
        return Status::InvalidParam;
    }
    *out = TransformedBox(placement_, mesh_->GetBounds().box);
    return IsFinitePoint(out->min) && IsFinitePoint(out->max) ? Status::Ok : Status::InvalidParam;
}

Status MeshSource::Emit(const Aabb& bound, u32 source, TriangleSet* out) const
{
    if (mesh_.Get() == nullptr || !mesh_->Valid() || !FiniteTransform(placement_))
    {
        return Status::InvalidParam;
    }
    if (mesh_->Topology() != rhi::PrimitiveTopology::TriangleList)
    {
        return Status::Unsupported;
    }
    return EmitMesh(*mesh_, placement_, area_, bound, source, 0, out);
}

HeightMapSource::HeightMapSource(const asset::HeightMapView* map, const Vec3& origin, AreaId area)
    : map_(map), origin_(origin), area_(area)
{
}

Status HeightMapSource::GetBounds(Aabb* out) const
{
    if (map_ == nullptr || map_->Bytes() == nullptr || !IsFinitePoint(origin_))
    {
        return Status::InvalidParam;
    }
    const asset::HeightMapHeader& h = map_->Header();
    *out = Aabb::FromMinMax(Vec3(origin_.x, origin_.y + h.range_min, origin_.z),
                            Vec3(origin_.x + static_cast<f32>(h.width - 1) * h.cell_size, origin_.y + h.range_max,
                                 origin_.z + static_cast<f32>(h.height - 1) * h.cell_size));
    return Status::Ok;
}

Status HeightMapSource::Emit(const Aabb& bound, u32 source, TriangleSet* out) const
{
    if (map_ == nullptr || map_->Bytes() == nullptr || !IsFinitePoint(origin_))
    {
        return Status::InvalidParam;
    }
    if (!IsFinitePoint(bound.min) || !IsFinitePoint(bound.max) || bound.IsEmpty())
    {
        return Status::Ok;  // nothing is inside an empty or non-finite region
    }
    const asset::HeightMapHeader& h = map_->Header();
    const u32 cells_x = h.width - 1;
    const u32 cells_z = h.height - 1;
    // The cell range of the bound, computed in double precision and clamped to the map.
    const f64 cs = static_cast<f64>(h.cell_size);
    const f64 fx0 = Floor((static_cast<f64>(bound.min.x) - static_cast<f64>(origin_.x)) / cs);
    const f64 fx1 = Floor((static_cast<f64>(bound.max.x) - static_cast<f64>(origin_.x)) / cs);
    const f64 fz0 = Floor((static_cast<f64>(bound.min.z) - static_cast<f64>(origin_.z)) / cs);
    const f64 fz1 = Floor((static_cast<f64>(bound.max.z) - static_cast<f64>(origin_.z)) / cs);
    if (fx1 < 0.0 || fz1 < 0.0 || fx0 > static_cast<f64>(cells_x - 1) || fz0 > static_cast<f64>(cells_z - 1))
    {
        return Status::Ok;
    }
    const u32 x0 = fx0 < 0.0 ? 0u : static_cast<u32>(fx0);
    const u32 z0 = fz0 < 0.0 ? 0u : static_cast<u32>(fz0);
    const u32 x1 = fx1 > static_cast<f64>(cells_x - 1) ? cells_x - 1 : static_cast<u32>(fx1);
    const u32 z1 = fz1 > static_cast<f64>(cells_z - 1) ? cells_z - 1 : static_cast<u32>(fz1);
    for (u32 z = z0; z <= z1; ++z)
    {
        for (u32 x = x0; x <= x1; ++x)
        {
            const auto corner = [&](u32 cx, u32 cz)
            {
                return Vec3(origin_.x + static_cast<f32>(cx) * h.cell_size,
                            origin_.y + map_->SampleToHeight(map_->Sample(cx, cz)),
                            origin_.z + static_cast<f32>(cz) * h.cell_size);
            };
            const Vec3 p00 = corner(x, z);
            const Vec3 p10 = corner(x + 1, z);
            const Vec3 p01 = corner(x, z + 1);
            const Vec3 p11 = corner(x + 1, z + 1);
            const u32 cell = z * cells_x + x;
            // The cell is cut from its minimum corner to its maximum corner, as the renderer and the collider cut it.
            if (TriangleTouches(p00, p01, p11, bound))
            {
                const Status s = out->Add(p00, p01, p11, area_, source, 2 * cell);
                if (s != Status::Ok)
                {
                    return s;
                }
            }
            if (TriangleTouches(p00, p11, p10, bound))
            {
                const Status s = out->Add(p00, p11, p10, area_, source, 2 * cell + 1);
                if (s != Status::Ok)
                {
                    return s;
                }
            }
        }
    }
    return Status::Ok;
}

InstanceSetSource::InstanceSetSource(const renderer::InstanceSetConstPtr& set, const renderer::MeshDataConstPtr& mesh,
                                     AreaId area)
    : set_(set), mesh_(mesh), area_(area)
{
}

Status InstanceSetSource::GetBounds(Aabb* out) const
{
    if (set_.Get() == nullptr || mesh_.Get() == nullptr || !mesh_->Valid())
    {
        return Status::InvalidParam;
    }
    if (set_->Count() == 0)
    {
        return Status::NotFound;
    }
    Aabb all = Aabb::Empty();
    for (u32 c = 0; c < set_->ChunkCount(); ++c)
    {
        const renderer::InstanceChunkInfo info = set_->Chunk(c);
        const Span<const renderer::InstanceRecord> records = set_->Records(c);
        for (u32 i = 0; i < info.count; ++i)
        {
            Transform t;
            t.position = InstancePosition(info.origin, records[i].position);
            t.rotation = records[i].rotation;
            t.scale = records[i].scale;
            const Aabb box = TransformedBox(t, mesh_->GetBounds().box);
            all.min = Vec3(Min(all.min.x, box.min.x), Min(all.min.y, box.min.y), Min(all.min.z, box.min.z));
            all.max = Vec3(Max(all.max.x, box.max.x), Max(all.max.y, box.max.y), Max(all.max.z, box.max.z));
        }
    }
    *out = all;
    return IsFinitePoint(all.min) && IsFinitePoint(all.max) ? Status::Ok : Status::InvalidParam;
}

Status InstanceSetSource::Emit(const Aabb& bound, u32 source, TriangleSet* out) const
{
    if (set_.Get() == nullptr || mesh_.Get() == nullptr || !mesh_->Valid())
    {
        return Status::InvalidParam;
    }
    if (mesh_->Topology() != rhi::PrimitiveTopology::TriangleList)
    {
        return Status::Unsupported;
    }
    const u32 per_instance = mesh_->IndexCount() / 3;
    if (static_cast<u64>(set_->Count()) * per_instance > 0xFFFFFFFFull)
    {
        return Status::Budget;  // the indexes of its triangles would not be unique
    }
    u32 ordinal = 0;
    for (u32 c = 0; c < set_->ChunkCount(); ++c)
    {
        const renderer::InstanceChunkInfo info = set_->Chunk(c);
        const Span<const renderer::InstanceRecord> records = set_->Records(c);
        for (u32 i = 0; i < info.count; ++i, ++ordinal)
        {
            Transform t;
            t.position = InstancePosition(info.origin, records[i].position);
            t.rotation = records[i].rotation;
            t.scale = records[i].scale;
            if (!FiniteTransform(t))
            {
                return Status::InvalidParam;
            }
            if (!BoxesTouch(TransformedBox(t, mesh_->GetBounds().box), bound))
            {
                continue;
            }
            const Status s = EmitMesh(*mesh_, t, area_, bound, source, ordinal * per_instance, out);
            if (s != Status::Ok)
            {
                return s;
            }
        }
    }
    return Status::Ok;
}

Status GeometryList::Add(const GeometrySource* source)
{
    if (source == nullptr)
    {
        return Status::InvalidParam;
    }
    sources_.Push(source);
    return Status::Ok;
}

Status GeometryList::GetBounds(Aabb* out) const
{
    if (sources_.Size() == 0)
    {
        return Status::NotFound;
    }
    Aabb all = Aabb::Empty();
    bool any = false;
    for (const GeometrySource* source : sources_)
    {
        Aabb box;
        const Status s = source->GetBounds(&box);
        if (s == Status::NotFound)
        {
            continue;  // a source with nothing in it has no bounds and adds none
        }
        if (s != Status::Ok)
        {
            return s;
        }
        any = true;
        all.min = Vec3(Min(all.min.x, box.min.x), Min(all.min.y, box.min.y), Min(all.min.z, box.min.z));
        all.max = Vec3(Max(all.max.x, box.max.x), Max(all.max.y, box.max.y), Max(all.max.z, box.max.z));
    }
    if (!any)
    {
        return Status::NotFound;
    }
    *out = all;
    return Status::Ok;
}

Status GeometryList::Emit(const Aabb& bound, TriangleSet* out) const
{
    for (u32 i = 0; i < sources_.Size(); ++i)
    {
        const Status s = sources_[i]->Emit(bound, i, out);
        if (s != Status::Ok)
        {
            return s;
        }
    }
    return Status::Ok;
}

}  // namespace vse::nav
