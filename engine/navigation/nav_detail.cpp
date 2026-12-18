#include "navigation/nav_detail.h"

#include "algorithm.h"
#include "lang/scalar.h"
#include "lang/utility.h"
#include "log/assert.h"

namespace vse::nav
{

namespace
{

constexpr u32 kMaxCandidates = 1u << 12;  // the spacing widens until a polygon has at most this many samples

struct DV
{
    f32 x;  // field cells
    f32 y;  // voxels
    f32 z;
};

struct Tri
{
    u32 a;
    u32 b;
    u32 c;
};

// Twice the area of a, b, c; positive for the winding the polygon corners have.
f32 Cross(const DV& a, const DV& b, const DV& c)
{
    return (b.x - a.x) * (c.z - a.z) - (c.x - a.x) * (b.z - a.z);
}

// Where p lies against a triangle: 0 outside, 1 inside, 2 on an edge (edge `edge`).
u32 Locate(const Vector<DV>& v, const Tri& t, const DV& p, u32* edge)
{
    const DV& a = v[t.a];
    const DV& b = v[t.b];
    const DV& c = v[t.c];
    // The polygon's corners wind with `Left` (negative area): inside means every cross is not positive.
    const f32 d0 = Cross(a, b, p);
    const f32 d1 = Cross(b, c, p);
    const f32 d2 = Cross(c, a, p);
    if (d0 > 0.0f || d1 > 0.0f || d2 > 0.0f)
    {
        return 0;
    }
    if (d0 == 0.0f)
    {
        *edge = 0;
        return 2;
    }
    if (d1 == 0.0f)
    {
        *edge = 1;
        return 2;
    }
    if (d2 == 0.0f)
    {
        *edge = 2;
        return 2;
    }
    return 1;
}

f32 HeightIn(const Vector<DV>& v, const Tri& t, const DV& p)
{
    const DV& a = v[t.a];
    const DV& b = v[t.b];
    const DV& c = v[t.c];
    const f32 area = Cross(a, b, c);
    if (area == 0.0f)
    {
        return a.y;
    }
    const f32 wa = Cross(p, b, c) / area;
    const f32 wb = Cross(a, p, c) / area;
    const f32 wc = Cross(a, b, p) / area;
    return wa * a.y + wb * b.y + wc * c.y;
}

}  // namespace

const DetailPoly& DetailMesh::At(u32 poly) const
{
    ENGINE_ASSERT(poly < polys_.Size(), "a polygon index is below PolyCount");
    return polys_[poly];
}

Span<const Vec3> DetailMesh::Vertices(u32 poly) const
{
    if (poly >= polys_.Size())
    {
        return Span<const Vec3>();
    }
    return Span<const Vec3>(verts_.Data() + polys_[poly].vertex_first, polys_[poly].vertex_count);
}

Span<const DetailTri> DetailMesh::Triangles(u32 poly) const
{
    if (poly >= polys_.Size())
    {
        return Span<const DetailTri>();
    }
    return Span<const DetailTri>(tris_.Data() + polys_[poly].tri_first, polys_[poly].tri_count);
}

bool DetailMesh::HeightAt(u32 poly, f32 x, f32 z, f32* y) const
{
    if (poly >= polys_.Size())
    {
        return false;
    }
    const Span<const Vec3> v = Vertices(poly);
    for (const DetailTri& t : Triangles(poly))
    {
        const Vec3& a = v[t.a];
        const Vec3& b = v[t.b];
        const Vec3& c = v[t.c];
        const f32 d0 = (b.x - a.x) * (z - a.z) - (x - a.x) * (b.z - a.z);
        const f32 d1 = (c.x - b.x) * (z - b.z) - (x - b.x) * (c.z - b.z);
        const f32 d2 = (a.x - c.x) * (z - c.z) - (x - c.x) * (a.z - c.z);
        if (d0 > 0.0f || d1 > 0.0f || d2 > 0.0f)
        {
            continue;
        }
        const f32 area = (b.x - a.x) * (c.z - a.z) - (c.x - a.x) * (b.z - a.z);
        if (area == 0.0f)
        {
            continue;
        }
        const f32 wa = ((b.x - x) * (c.z - z) - (c.x - x) * (b.z - z)) / area;
        const f32 wb = ((x - a.x) * (c.z - a.z) - (c.x - a.x) * (z - a.z)) / area;
        const f32 wc = 1.0f - wa - wb;
        *y = wa * a.y + wb * b.y + wc * c.y;
        return true;
    }
    return false;
}

Status DetailMesh::Build(const PolyMesh& mesh, const CompactHeightField& compact, const RegionField& regions,
                         u32 border_cells, const DetailOptions& options, DetailMesh* out)
{
    *out = DetailMesh();
    if (options.sample_distance < 1 || options.sample_distance > 64 || !IsFinite(options.max_error) ||
        options.max_error < 0.0f || options.max_error > 100.0f || regions.SpanCount() != compact.SpanCount() ||
        static_cast<u64>(border_cells) * 2 >= compact.Width() ||
        static_cast<u64>(border_cells) * 2 >= compact.Depth() ||
        mesh.TileCellsX() != compact.Width() - border_cells * 2 ||
        mesh.TileCellsZ() != compact.Depth() - border_cells * 2)
    {
        return Status::InvalidParam;
    }
    const f32 max_error_voxels = options.max_error / compact.CellHeight();
    const Vec3 origin = compact.Origin();
    const f32 cell = compact.CellSize();
    const f32 vox = compact.CellHeight();
    DetailMesh result;
    for (u32 p = 0; p < mesh.PolyCount(); ++p)
    {
        const MeshPoly& poly = mesh.At(p);
        Vector<DV> v;
        for (u32 k = 0; k < poly.count; ++k)
        {
            const PolyVertex& pv = mesh.Vertex(poly.verts[k]);
            v.Push(DV{static_cast<f32>(pv.x + border_cells), static_cast<f32>(pv.y),
                      static_cast<f32>(pv.z + border_cells)});
        }
        Vector<Tri> tris;
        for (u32 k = 1; k + 1 < poly.count; ++k)
        {
            tris.Push(Tri{0, k, k + 1});
        }
        // The heights of the ground at the cell centres on the sampling grid that lie inside the polygon.
        f32 min_x = v[0].x;
        f32 max_x = v[0].x;
        f32 min_z = v[0].z;
        f32 max_z = v[0].z;
        for (const DV& c : v)
        {
            min_x = Min(min_x, c.x);
            max_x = Max(max_x, c.x);
            min_z = Min(min_z, c.z);
            max_z = Max(max_z, c.z);
        }
        Vector<DV> samples;
        u32 sd = options.sample_distance;
        const u32 span_x = static_cast<u32>(max_x) - static_cast<u32>(min_x);
        const u32 span_z = static_cast<u32>(max_z) - static_cast<u32>(min_z);
        while (static_cast<u64>(span_x / sd + 1) * (span_z / sd + 1) > kMaxCandidates)
        {
            sd *= 2;
        }
        const u32 x0 = static_cast<u32>(min_x);
        const u32 x1 = static_cast<u32>(max_x);
        const u32 z0 = static_cast<u32>(min_z);
        const u32 z1 = static_cast<u32>(max_z);
        for (u32 z = (z0 + sd - 1) / sd * sd; z < z1 && samples.Size() < kMaxCandidates; z += sd)
        {
            for (u32 x = (x0 + sd - 1) / sd * sd; x < x1 && samples.Size() < kMaxCandidates; x += sd)
            {
                const DV centre{static_cast<f32>(x) + 0.5f, 0.0f, static_cast<f32>(z) + 0.5f};
                bool inside = true;
                for (u32 k = 0; k < poly.count && inside; ++k)
                {
                    inside = Cross(v[k], v[(k + 1) % poly.count], centre) < 0.0f;
                }
                if (!inside)
                {
                    continue;
                }
                const u32 first = compact.First(x, z);
                for (u32 s = 0; s < compact.Count(x, z); ++s)
                {
                    if (regions.RegionOf(first + s) == poly.region)
                    {
                        samples.Push(DV{centre.x, static_cast<f32>(compact.At(first + s).y), centre.z});
                        break;
                    }
                }
            }
        }
        // Add the sample that is farthest from the surface while it is outside the error.
        while (v.Size() < kMaxDetailVerts)
        {
            f32 worst = max_error_voxels;
            i32 pick = -1;
            for (u32 s = 0; s < samples.Size(); ++s)
            {
                for (const Tri& t : tris)
                {
                    u32 edge = 0;
                    if (Locate(v, t, samples[s], &edge) == 0)
                    {
                        continue;
                    }
                    const f32 err = Abs(HeightIn(v, t, samples[s]) - samples[s].y);
                    if (err > worst)
                    {
                        worst = err;
                        pick = static_cast<i32>(s);
                    }
                    break;
                }
            }
            if (pick < 0)
            {
                break;
            }
            const DV point = samples[static_cast<u32>(pick)];
            samples.Remove(static_cast<u32>(pick));
            const u32 index = static_cast<u32>(v.Size());
            v.Push(point);
            Vector<Tri> next;
            for (const Tri& t : tris)
            {
                u32 edge = 0;
                const u32 where = Locate(v, t, point, &edge);
                if (where == 0)
                {
                    next.Push(t);
                }
                else if (where == 1)
                {
                    next.Push(Tri{t.a, t.b, index});
                    next.Push(Tri{t.b, t.c, index});
                    next.Push(Tri{t.c, t.a, index});
                }
                else
                {
                    // On an edge: the triangle becomes two, split from the opposite corner.
                    const u32 e0 = edge == 0 ? t.a : (edge == 1 ? t.b : t.c);
                    const u32 e1 = edge == 0 ? t.b : (edge == 1 ? t.c : t.a);
                    const u32 opp = edge == 0 ? t.c : (edge == 1 ? t.a : t.b);
                    next.Push(Tri{e0, index, opp});
                    next.Push(Tri{index, e1, opp});
                }
            }
            tris = Move(next);
        }
        DetailPoly dp;
        dp.vertex_first = static_cast<u32>(result.verts_.Size());
        dp.vertex_count = static_cast<u32>(v.Size());
        dp.tri_first = static_cast<u32>(result.tris_.Size());
        dp.tri_count = static_cast<u32>(tris.Size());
        for (const DV& c : v)
        {
            result.verts_.Push(Vec3(origin.x + c.x * cell, origin.y + c.y * vox, origin.z + c.z * cell));
        }
        for (const Tri& t : tris)
        {
            result.tris_.Push(DetailTri{static_cast<u8>(t.a), static_cast<u8>(t.b), static_cast<u8>(t.c)});
        }
        result.polys_.Push(dp);
    }
    *out = Move(result);
    return Status::Ok;
}

}  // namespace vse::nav
