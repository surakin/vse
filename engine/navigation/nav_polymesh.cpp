#include "navigation/nav_polymesh.h"

#include "algorithm.h"
#include "lang/utility.h"
#include "log/assert.h"
#include "navigation/nav_grid2d.h"

namespace vse::nav
{

namespace
{

using namespace grid2d;

constexpr u32 kDiagFlag = 0x80000000u;
constexpr u32 kIndexMask = 0x0FFFFFFFu;

struct TV
{
    i32 x = 0;
    i32 y = 0;
    i32 z = 0;
};

u32 Next(u32 i, u32 n)
{
    return i + 1 < n ? i + 1 : 0;
}

u32 Prev(u32 i, u32 n)
{
    return i > 0 ? i - 1 : n - 1;
}

bool InCone(u32 i, u32 j, u32 n, const Vector<TV>& v, const Vector<u32>& idx, bool loose)
{
    const TV& pi = v[idx[i] & kIndexMask];
    const TV& pj = v[idx[j] & kIndexMask];
    const TV& pi1 = v[idx[Next(i, n)] & kIndexMask];
    const TV& pin1 = v[idx[Prev(i, n)] & kIndexMask];
    if (LeftOn(pin1, pi, pi1))
    {
        return loose ? (LeftOn(pi, pj, pin1) && LeftOn(pj, pi, pi1)) : (Left(pi, pj, pin1) && Left(pj, pi, pi1));
    }
    return !(LeftOn(pi, pj, pi1) && LeftOn(pj, pi, pin1));
}

bool DiagonalIe(u32 i, u32 j, u32 n, const Vector<TV>& v, const Vector<u32>& idx, bool loose)
{
    const TV& d0 = v[idx[i] & kIndexMask];
    const TV& d1 = v[idx[j] & kIndexMask];
    for (u32 k = 0; k < n; ++k)
    {
        const u32 k1 = Next(k, n);
        if (k == i || k1 == i || k == j || k1 == j)
        {
            continue;
        }
        const TV& p0 = v[idx[k] & kIndexMask];
        const TV& p1 = v[idx[k1] & kIndexMask];
        if (SamePoint(d0, p0) || SamePoint(d1, p0) || SamePoint(d0, p1) || SamePoint(d1, p1))
        {
            continue;
        }
        if (loose ? IntersectProp(d0, d1, p0, p1) : Intersect(d0, d1, p0, p1))
        {
            return false;
        }
    }
    return true;
}

bool Diagonal(u32 i, u32 j, u32 n, const Vector<TV>& v, const Vector<u32>& idx, bool loose)
{
    return InCone(i, j, n, v, idx, loose) && DiagonalIe(i, j, n, v, idx, loose);
}

// Ear clipping, the shortest diagonal first. Returns false when the outline is too tangled to finish: the triangles
// found so far are kept.
bool Triangulate(const Vector<TV>& v, Vector<u32>* tris)
{
    u32 n = static_cast<u32>(v.Size());
    Vector<u32> idx;
    for (u32 i = 0; i < n; ++i)
    {
        idx.Push(i);
    }
    for (u32 i = 0; i < n; ++i)
    {
        const u32 i1 = Next(i, n);
        const u32 i2 = Next(i1, n);
        if (Diagonal(i, i2, n, v, idx, false))
        {
            idx[i1] |= kDiagFlag;
        }
    }
    while (n > 3)
    {
        i64 min_len = -1;
        i32 mini = -1;
        for (int pass = 0; pass < 2 && mini < 0; ++pass)
        {
            for (u32 i = 0; i < n; ++i)
            {
                const u32 i1 = Next(i, n);
                const bool ear = pass == 0 ? (idx[i1] & kDiagFlag) != 0 : Diagonal(i, Next(i1, n), n, v, idx, true);
                if (!ear)
                {
                    continue;
                }
                const TV& p0 = v[idx[i] & kIndexMask];
                const TV& p2 = v[idx[Next(i1, n)] & kIndexMask];
                const i64 dx = p2.x - p0.x;
                const i64 dz = p2.z - p0.z;
                const i64 len = dx * dx + dz * dz;
                if (min_len < 0 || len < min_len)
                {
                    min_len = len;
                    mini = static_cast<i32>(i);
                }
            }
        }
        if (mini < 0)
        {
            return false;
        }
        u32 i = static_cast<u32>(mini);
        u32 i1 = Next(i, n);
        const u32 i2 = Next(i1, n);
        tris->Push(idx[i] & kIndexMask);
        tris->Push(idx[i1] & kIndexMask);
        tris->Push(idx[i2] & kIndexMask);
        --n;
        for (u32 k = i1; k < n; ++k)
        {
            idx[k] = idx[k + 1];
        }
        if (i1 >= n)
        {
            i1 = 0;
        }
        i = Prev(i1, n);
        if (Diagonal(Prev(i, n), i1, n, v, idx, false))
        {
            idx[i] |= kDiagFlag;
        }
        else
        {
            idx[i] &= kIndexMask;
        }
        if (Diagonal(i, Next(i1, n), n, v, idx, false))
        {
            idx[i1] |= kDiagFlag;
        }
        else
        {
            idx[i1] &= kIndexMask;
        }
    }
    tris->Push(idx[0] & kIndexMask);
    tris->Push(idx[1] & kIndexMask);
    tris->Push(idx[2] & kIndexMask);
    return true;
}

struct Pg
{
    u16 v[kMaxPolyVerts] = {};
    u32 n = 0;
};

// The squared length of the edge two polygons share, or -1 when they cannot be merged into one convex polygon.
i64 MergeValue(const Pg& a, const Pg& b, const Vector<PolyVertex>& verts, u32 max_verts, u32* ea, u32* eb)
{
    if (a.n + b.n - 2 > max_verts)
    {
        return -1;
    }
    i32 sa = -1;
    i32 sb = -1;
    for (u32 i = 0; i < a.n && sa < 0; ++i)
    {
        u32 a0 = a.v[i];
        u32 a1 = a.v[(i + 1) % a.n];
        if (a0 > a1)
        {
            const u32 t = a0;
            a0 = a1;
            a1 = t;
        }
        for (u32 j = 0; j < b.n; ++j)
        {
            u32 b0 = b.v[j];
            u32 b1 = b.v[(j + 1) % b.n];
            if (b0 > b1)
            {
                const u32 t = b0;
                b0 = b1;
                b1 = t;
            }
            if (a0 == b0 && a1 == b1)
            {
                sa = static_cast<i32>(i);
                sb = static_cast<i32>(j);
                break;
            }
        }
    }
    if (sa < 0)
    {
        return -1;
    }
    const u32 ia = static_cast<u32>(sa);
    const u32 ib = static_cast<u32>(sb);
    const PolyVertex& a0 = verts[a.v[(ia + a.n - 1) % a.n]];
    const PolyVertex& a1 = verts[a.v[ia]];
    const PolyVertex& a2 = verts[b.v[(ib + 2) % b.n]];
    if (!Left(a0, a1, a2))
    {
        return -1;
    }
    const PolyVertex& b0 = verts[b.v[(ib + b.n - 1) % b.n]];
    const PolyVertex& b1 = verts[b.v[ib]];
    const PolyVertex& b2 = verts[a.v[(ia + 2) % a.n]];
    if (!Left(b0, b1, b2))
    {
        return -1;
    }
    const PolyVertex& e0 = verts[a.v[ia]];
    const PolyVertex& e1 = verts[a.v[(ia + 1) % a.n]];
    const i64 dx = e0.x - e1.x;
    const i64 dz = e0.z - e1.z;
    *ea = ia;
    *eb = ib;
    return dx * dx + dz * dz;
}

void MergePg(Pg* a, const Pg& b, u32 ea, u32 eb)
{
    u16 tmp[2 * kMaxPolyVerts];
    u32 n = 0;
    for (u32 i = 0; i + 1 < a->n; ++i)
    {
        tmp[n++] = a->v[(ea + 1 + i) % a->n];
    }
    for (u32 i = 0; i + 1 < b.n; ++i)
    {
        tmp[n++] = b.v[(eb + 1 + i) % b.n];
    }
    for (u32 i = 0; i < n; ++i)
    {
        a->v[i] = tmp[i];
    }
    a->n = n;
}

u16 FlagsOf(u8 area)
{
    switch (area)
    {
    case kAreaWater: return kFlagSwim;
    case kAreaDoor: return static_cast<u16>(kFlagWalk | kFlagDoor);
    case kAreaJump: return static_cast<u16>(kFlagWalk | kFlagJump);
    default: return kFlagWalk;
    }
}

struct EdgeKey
{
    u32 a;
    u32 b;
    u32 poly;
    u32 edge;
};

}  // namespace

const MeshPoly& PolyMesh::At(u32 index) const
{
    ENGINE_ASSERT(index < polys_.Size(), "a polygon index is below PolyCount");
    return polys_[index];
}

const PolyVertex& PolyMesh::Vertex(u32 index) const
{
    ENGINE_ASSERT(index < verts_.Size(), "a vertex index is below VertexCount");
    return verts_[index];
}

Status PolyMesh::Build(const ContourSet& contours, const CompactHeightField& compact, u32 border_cells, u32 max_verts,
                       PolyMesh* out)
{
    *out = PolyMesh();
    if (max_verts < 3 || max_verts > kMaxPolyVerts || static_cast<u64>(border_cells) * 2 >= compact.Width() ||
        static_cast<u64>(border_cells) * 2 >= compact.Depth())
    {
        return Status::InvalidParam;
    }
    PolyMesh mesh;
    mesh.cells_x_ = compact.Width() - border_cells * 2;
    mesh.cells_z_ = compact.Depth() - border_cells * 2;
    const i32 bc = static_cast<i32>(border_cells);
    const u32 stride = mesh.cells_x_ + 1;
    Vector<u32> head;
    head.Resize(static_cast<usize>(stride) * (mesh.cells_z_ + 1));
    for (u32 i = 0; i < head.Size(); ++i)
    {
        head[i] = 0xFFFFFFFFu;
    }
    Vector<u32> chain;
    for (u32 c = 0; c < contours.ContourCount(); ++c)
    {
        const Span<const ContourVertex> cv = contours.Vertices(c);
        Vector<TV> local;
        Vector<u32> global;
        for (const ContourVertex& v : cv)
        {
            const i32 x = v.x - bc;
            const i32 z = v.z - bc;
            if (x < 0 || z < 0 || x > static_cast<i32>(mesh.cells_x_) || z > static_cast<i32>(mesh.cells_z_))
            {
                return Status::InvalidParam;
            }
            local.Push(TV{x, v.y, z});
            // Welded to a vertex of the same corner within two voxels of height.
            const u32 cell = static_cast<u32>(z) * stride + static_cast<u32>(x);
            u32 found = 0xFFFFFFFFu;
            for (u32 k = head[cell]; k != 0xFFFFFFFFu; k = chain[k])
            {
                const i32 dy = static_cast<i32>(mesh.verts_[k].y) - v.y;
                if (dy >= -2 && dy <= 2)
                {
                    found = k;
                    break;
                }
            }
            if (found == 0xFFFFFFFFu)
            {
                if (mesh.verts_.Size() >= kMaxTileVerts)
                {
                    return Status::Budget;
                }
                found = static_cast<u32>(mesh.verts_.Size());
                PolyVertex pv;
                pv.x = static_cast<u16>(x);
                pv.y = static_cast<u16>(v.y);
                pv.z = static_cast<u16>(z);
                mesh.verts_.Push(pv);
                chain.Push(head[cell]);
                head[cell] = found;
            }
            global.Push(found);
        }
        Vector<u32> tris;
        if (!Triangulate(local, &tris))
        {
            ++mesh.incomplete_;
        }
        Vector<Pg> pgs;
        for (u32 t = 0; t + 2 < tris.Size(); t += 3)
        {
            const u32 a = global[tris[t]];
            const u32 b = global[tris[t + 1]];
            const u32 d = global[tris[t + 2]];
            if (a == b || b == d || a == d)
            {
                continue;
            }
            Pg g;
            g.v[0] = static_cast<u16>(a);
            g.v[1] = static_cast<u16>(b);
            g.v[2] = static_cast<u16>(d);
            g.n = 3;
            pgs.Push(g);
        }
        // Merge across the longest shared edge until no pair can be.
        while (max_verts > 3 && pgs.Size() > 1)
        {
            i64 best = -1;
            u32 ba = 0;
            u32 bb = 0;
            u32 bea = 0;
            u32 beb = 0;
            for (u32 i = 0; i + 1 < pgs.Size(); ++i)
            {
                for (u32 j = i + 1; j < pgs.Size(); ++j)
                {
                    u32 ea = 0;
                    u32 eb = 0;
                    const i64 value = MergeValue(pgs[i], pgs[j], mesh.verts_, max_verts, &ea, &eb);
                    if (value > best)
                    {
                        best = value;
                        ba = i;
                        bb = j;
                        bea = ea;
                        beb = eb;
                    }
                }
            }
            if (best < 0)
            {
                break;
            }
            MergePg(&pgs[ba], pgs[bb], bea, beb);
            pgs.Remove(bb);
        }
        for (const Pg& g : pgs)
        {
            if (mesh.polys_.Size() >= kMaxTilePolys)
            {
                return Status::Budget;
            }
            MeshPoly p;
            p.count = static_cast<u8>(g.n);
            for (u32 k = 0; k < kMaxPolyVerts; ++k)
            {
                p.verts[k] = k < g.n ? g.v[k] : static_cast<u16>(0);
                p.neighbors[k] = kNoNeighbor;
            }
            p.area = contours.At(c).area;
            p.flags = FlagsOf(p.area);
            p.region = contours.At(c).region;
            mesh.polys_.Push(p);
        }
    }
    // Neighbours: two polygons that hold the same two corners as an edge are across it from each other.
    Vector<EdgeKey> edges;
    for (u32 p = 0; p < mesh.polys_.Size(); ++p)
    {
        const MeshPoly& poly = mesh.polys_[p];
        for (u32 e = 0; e < poly.count; ++e)
        {
            u32 a = poly.verts[e];
            u32 b = poly.verts[(e + 1) % poly.count];
            if (a > b)
            {
                const u32 t = a;
                a = b;
                b = t;
            }
            edges.Push(EdgeKey{a, b, p, e});
        }
    }
    if (edges.Size() > 1)
    {
        Sort(Span<EdgeKey>(edges.Data(), edges.Size()),
             [](const EdgeKey& l, const EdgeKey& r)
             {
                 if (l.a != r.a)
                 {
                     return l.a < r.a;
                 }
                 if (l.b != r.b)
                 {
                     return l.b < r.b;
                 }
                 if (l.poly != r.poly)
                 {
                     return l.poly < r.poly;
                 }
                 return l.edge < r.edge;
             });
    }
    for (u32 i = 0; i < edges.Size();)
    {
        u32 j = i + 1;
        while (j < edges.Size() && edges[j].a == edges[i].a && edges[j].b == edges[i].b)
        {
            ++j;
        }
        if (j - i >= 2 && edges[i].poly != edges[i + 1].poly)
        {
            mesh.polys_[edges[i].poly].neighbors[edges[i].edge] = static_cast<u16>(edges[i + 1].poly);
            mesh.polys_[edges[i + 1].poly].neighbors[edges[i + 1].edge] = static_cast<u16>(edges[i].poly);
        }
        i = j;
    }
    // Edges on the tile's border with nobody across are portals to the next tile.
    const u32 w = mesh.cells_x_;
    const u32 d = mesh.cells_z_;
    for (MeshPoly& poly : mesh.polys_)
    {
        for (u32 e = 0; e < poly.count; ++e)
        {
            if (poly.neighbors[e] != kNoNeighbor)
            {
                continue;
            }
            const PolyVertex& a = mesh.verts_[poly.verts[e]];
            const PolyVertex& b = mesh.verts_[poly.verts[(e + 1) % poly.count]];
            if (a.x == 0 && b.x == 0)
            {
                poly.neighbors[e] = kPortalFlag | 0;
            }
            else if (a.z == d && b.z == d)
            {
                poly.neighbors[e] = kPortalFlag | 1;
            }
            else if (a.x == w && b.x == w)
            {
                poly.neighbors[e] = kPortalFlag | 2;
            }
            else if (a.z == 0 && b.z == 0)
            {
                poly.neighbors[e] = kPortalFlag | 3;
            }
        }
    }
    *out = Move(mesh);
    return Status::Ok;
}

}  // namespace vse::nav
