#include "navigation/nav_contours.h"

#include "algorithm.h"
#include "lang/scalar.h"
#include "lang/utility.h"
#include "log/assert.h"

namespace vse::nav
{

namespace
{

constexpr u32 kPinch = 0x40000;  // while tracing: three regions meet at this corner

struct Pt
{
    i32 x = 0;
    i32 y = 0;
    i32 z = 0;
    u32 r = 0;
    u32 raw = 0;  // while simplifying: the index in the raw contour
};

// Twice the signed area of the triangle a, b, c in the ground plane.
i64 Area2(const Pt& a, const Pt& b, const Pt& c)
{
    return static_cast<i64>(b.x - a.x) * (c.z - a.z) - static_cast<i64>(c.x - a.x) * (b.z - a.z);
}

bool Left(const Pt& a, const Pt& b, const Pt& c)
{
    return Area2(a, b, c) < 0;
}

bool LeftOn(const Pt& a, const Pt& b, const Pt& c)
{
    return Area2(a, b, c) <= 0;
}

bool Collinear(const Pt& a, const Pt& b, const Pt& c)
{
    return Area2(a, b, c) == 0;
}

bool Between(const Pt& a, const Pt& b, const Pt& c)
{
    if (!Collinear(a, b, c))
    {
        return false;
    }
    if (a.x != b.x)
    {
        return (a.x <= c.x && c.x <= b.x) || (a.x >= c.x && c.x >= b.x);
    }
    return (a.z <= c.z && c.z <= b.z) || (a.z >= c.z && c.z >= b.z);
}

bool Xor(bool a, bool b)
{
    return a != b;
}

bool IntersectProp(const Pt& a, const Pt& b, const Pt& c, const Pt& d)
{
    if (Collinear(a, b, c) || Collinear(a, b, d) || Collinear(c, d, a) || Collinear(c, d, b))
    {
        return false;
    }
    return Xor(Left(a, b, c), Left(a, b, d)) && Xor(Left(c, d, a), Left(c, d, b));
}

bool Intersect(const Pt& a, const Pt& b, const Pt& c, const Pt& d)
{
    return IntersectProp(a, b, c, d) || Between(a, b, c) || Between(a, b, d) || Between(c, d, a) || Between(c, d, b);
}

bool SamePoint(const Pt& a, const Pt& b)
{
    return a.x == b.x && a.z == b.z;
}

// Whether the diagonal from vertex `i` of a polygon to `pj` leaves the polygon through its inside at `i`.
bool InCone(u32 i, const Vector<Pt>& v, const Pt& pj)
{
    const u32 n = v.Size();
    const Pt& pi = v[i];
    const Pt& pi1 = v[(i + 1) % n];
    const Pt& pin1 = v[(i + n - 1) % n];
    if (LeftOn(pin1, pi, pi1))
    {
        return Left(pi, pj, pin1) && Left(pj, pi, pi1);
    }
    return !(LeftOn(pi, pj, pi1) && LeftOn(pj, pi, pin1));
}

bool IntersectsContour(const Pt& d0, const Pt& d1, i32 skip, const Vector<Pt>& v)
{
    const u32 n = v.Size();
    for (u32 k = 0; k < n; ++k)
    {
        const u32 k1 = (k + 1) % n;
        if (skip == static_cast<i32>(k) || skip == static_cast<i32>(k1))
        {
            continue;
        }
        const Pt& p0 = v[k];
        const Pt& p1 = v[k1];
        if (SamePoint(d0, p0) || SamePoint(d1, p0) || SamePoint(d0, p1) || SamePoint(d1, p1))
        {
            continue;
        }
        if (Intersect(d0, d1, p0, p1))
        {
            return true;
        }
    }
    return false;
}

// Twice the signed area of a polygon.
i64 PolygonArea2(const Vector<Pt>& v)
{
    i64 a = 0;
    const u32 n = v.Size();
    for (u32 i = 0, j = n - 1; i < n; j = i++)
    {
        a += static_cast<i64>(v[i].x) * v[j].z - static_cast<i64>(v[j].x) * v[i].z;
    }
    return a;
}

bool PointInPolygon(const Vector<Pt>& poly, i32 x, i32 z)
{
    bool inside = false;
    const u32 n = poly.Size();
    // The crossing test in integers: a ray towards +X, an edge counts when it spans the row and passes right of x.
    for (u32 i = 0, j = n - 1; i < n; j = i++)
    {
        const Pt& a = poly[i];
        const Pt& b = poly[j];
        if ((a.z > z) == (b.z > z))
        {
            continue;
        }
        // x_cross = a.x + (z - a.z) * (b.x - a.x) / (b.z - a.z); compare x < x_cross without dividing.
        const i64 num = static_cast<i64>(z - a.z) * (b.x - a.x);
        const i64 den = b.z - a.z;
        const i64 lhs = static_cast<i64>(x - a.x) * den;
        const bool right = den > 0 ? lhs < num : lhs > num;
        if (right)
        {
            inside = !inside;
        }
    }
    return inside;
}

struct Hole
{
    Vector<Pt> verts;
    i32 min_x = 0;
    i32 min_z = 0;
    u32 leftmost = 0;
};

struct Diag
{
    u32 vert;
    i64 dist;
};

}  // namespace

struct ContourBuilder
{
    const CompactHeightField& chf;
    const RegionField& regions;
    const ContourOptions& opt;
    Vector<u16> cx;
    Vector<u16> cz;
    Vector<u8> flags;
    i64 max_error16 = 0;

    ContourBuilder(const CompactHeightField& c, const RegionField& r, const ContourOptions& o)
        : chf(c), regions(r), opt(o)
    {
    }

    u32 Nb(u32 span, u32 dir) const { return chf.Neighbor(cx[span], cz[span], span, dir); }
    u32 Reg(u32 span) const { return regions.RegionOf(span); }

    // The height of the corner at the end of the edge `dir` of a span: the highest floor of the four cells around it.
    // Sets `border_vertex` when the corner is where two band regions meet two interior ones.
    i32 CornerHeight(u32 i, u32 dir, bool* border_vertex, bool* pinch) const
    {
        const u32 dirp = (dir + 1) & 3;
        u32 regs[4] = {0, 0, 0, 0};
        i32 ch = chf.At(i).y;
        regs[0] = Reg(i) | (static_cast<u32>(chf.At(i).area) << 16);
        const u32 a = Nb(i, dir);
        if (a != kNoSpan)
        {
            ch = Max<i32>(ch, chf.At(a).y);
            regs[1] = Reg(a) | (static_cast<u32>(chf.At(a).area) << 16);
            const u32 b = chf.Neighbor(cx[a], cz[a], a, dirp);
            if (b != kNoSpan)
            {
                ch = Max<i32>(ch, chf.At(b).y);
                regs[2] = Reg(b) | (static_cast<u32>(chf.At(b).area) << 16);
            }
        }
        const u32 c = Nb(i, dirp);
        if (c != kNoSpan)
        {
            ch = Max<i32>(ch, chf.At(c).y);
            regs[3] = Reg(c) | (static_cast<u32>(chf.At(c).area) << 16);
            const u32 d = chf.Neighbor(cx[c], cz[c], c, dir);
            if (d != kNoSpan)
            {
                ch = Max<i32>(ch, chf.At(d).y);
                regs[2] = Reg(d) | (static_cast<u32>(chf.At(d).area) << 16);
            }
        }
        // Three or more different regions (a wall counts as one) meet at the corner: both sides keep it.
        u32 distinct = 0;
        for (u32 j = 0; j < 4; ++j)
        {
            bool seen = false;
            for (u32 k = 0; k < j; ++k)
            {
                seen = seen || (regs[k] & 0xFFFF) == (regs[j] & 0xFFFF);
            }
            distinct += seen ? 0u : 1u;
        }
        *pinch = distinct >= 3;
        for (u32 j = 0; j < 4; ++j)
        {
            const u32 a0 = j;
            const u32 b0 = (j + 1) & 3;
            const u32 c0 = (j + 2) & 3;
            const u32 d0 = (j + 3) & 3;
            const bool two_same_exts = (regs[a0] & regs[b0] & kBorderRegion) != 0 && regs[a0] == regs[b0];
            const bool two_ints = ((regs[c0] | regs[d0]) & kBorderRegion) == 0;
            const bool ints_same_area = (regs[c0] >> 16) == (regs[d0] >> 16);
            const bool no_zeros = regs[a0] != 0 && regs[b0] != 0 && regs[c0] != 0 && regs[d0] != 0;
            if (two_same_exts && two_ints && ints_same_area && no_zeros)
            {
                *border_vertex = true;
                break;
            }
        }
        return ch;
    }

    // Walks the outside edge of a region from a span and appends its corners to `points`; false when it does not close.
    bool Walk(u32 start, Vector<Pt>* points)
    {
        u32 dir = 0;
        while ((flags[start] & (1u << dir)) == 0)
        {
            ++dir;
        }
        const u32 start_dir = dir;
        u32 i = start;
        const u32 limit = chf.SpanCount() * 4 + 8;
        for (u32 iter = 0; iter < limit; ++iter)
        {
            if ((flags[i] & (1u << dir)) != 0)
            {
                bool border_vertex = false;
                bool area_border = false;
                bool pinch = false;
                Pt p;
                p.x = cx[i];
                p.z = cz[i];
                p.y = CornerHeight(i, dir, &border_vertex, &pinch);
                switch (dir)
                {
                case 0: ++p.z; break;
                case 1:
                    ++p.x;
                    ++p.z;
                    break;
                case 2: ++p.x; break;
                default: break;
                }
                u32 r = 0;
                const u32 n = Nb(i, dir);
                if (n != kNoSpan)
                {
                    r = Reg(n);
                    area_border = chf.At(i).area != chf.At(n).area;
                }
                if (border_vertex)
                {
                    r |= kContourBorderVertex;
                }
                if (area_border)
                {
                    r |= kContourAreaBorder;
                }
                if (pinch)
                {
                    r |= kPinch;
                }
                p.r = r;
                points->Push(p);
                flags[i] = static_cast<u8>(flags[i] & ~(1u << dir));
                dir = (dir + 1) & 3;
            }
            else
            {
                const u32 n = Nb(i, dir);
                if (n == kNoSpan)
                {
                    return false;
                }
                i = n;
                dir = (dir + 3) & 3;
            }
            if (i == start && dir == start_dir)
            {
                return true;
            }
        }
        return false;
    }

    // The squared distance of a point to a segment as a fraction `num / den`.
    static void SegDist(const Pt& p, const Pt& a, const Pt& b, i64* num, i64* den)
    {
        const i64 dx = b.x - a.x;
        const i64 dz = b.z - a.z;
        const i64 px = p.x - a.x;
        const i64 pz = p.z - a.z;
        const i64 len2 = dx * dx + dz * dz;
        const i64 dot = px * dx + pz * dz;
        if (len2 == 0 || dot <= 0)
        {
            *num = px * px + pz * pz;
            *den = 1;
        }
        else if (dot >= len2)
        {
            const i64 qx = p.x - b.x;
            const i64 qz = p.z - b.z;
            *num = qx * qx + qz * qz;
            *den = 1;
        }
        else
        {
            const i64 cross = px * dz - pz * dx;
            *num = cross * cross;
            *den = len2;
        }
    }

    void Simplify(const Vector<Pt>& raw, Vector<Pt>* out)
    {
        const u32 pn = raw.Size();
        out->Clear();
        bool has_connections = false;
        for (const Pt& p : raw)
        {
            has_connections = has_connections || (p.r & kContourRegionMask) != 0;
        }
        if (has_connections)
        {
            for (u32 i = 0; i < pn; ++i)
            {
                const u32 ii = (i + 1) % pn;
                const bool different = (raw[i].r & kContourRegionMask) != (raw[ii].r & kContourRegionMask);
                const bool areas = (raw[i].r & kContourAreaBorder) != (raw[ii].r & kContourAreaBorder);
                if (different || areas || (raw[i].r & kPinch) != 0)
                {
                    Pt p = raw[i];
                    p.raw = i;
                    out->Push(p);
                }
            }
        }
        if (out->Size() == 0)
        {
            u32 lli = 0;
            u32 uri = 0;
            for (u32 i = 1; i < pn; ++i)
            {
                if (raw[i].x < raw[lli].x || (raw[i].x == raw[lli].x && raw[i].z < raw[lli].z))
                {
                    lli = i;
                }
                if (raw[i].x > raw[uri].x || (raw[i].x == raw[uri].x && raw[i].z > raw[uri].z))
                {
                    uri = i;
                }
            }
            Pt a = raw[lli];
            a.raw = lli;
            Pt b = raw[uri];
            b.raw = uri;
            out->Push(a);
            out->Push(b);
        }
        // Add the raw point farthest from each segment while it strays more than the error.
        for (u32 i = 0; i < out->Size();)
        {
            const u32 ii = (i + 1) % out->Size();
            Pt a = (*out)[i];
            Pt b = (*out)[ii];
            const u32 ai = a.raw;
            const u32 bi = b.raw;
            i64 best_num = -1;
            i64 best_den = 1;
            i32 best = -1;
            u32 ci;
            u32 cinc;
            u32 endi;
            if (b.x > a.x || (b.x == a.x && b.z > a.z))
            {
                cinc = 1;
                ci = (ai + cinc) % pn;
                endi = bi;
            }
            else
            {
                cinc = pn - 1;
                ci = (bi + cinc) % pn;
                endi = ai;
                const Pt t = a;
                a = b;
                b = t;
            }
            // Only edges against walls or between areas are made to follow the outline.
            if ((raw[ci].r & kContourRegionMask) == 0 || (raw[ci].r & kContourAreaBorder) != 0)
            {
                while (ci != endi)
                {
                    i64 num = 0;
                    i64 den = 1;
                    SegDist(raw[ci], a, b, &num, &den);
                    if (best < 0 || num * best_den > best_num * den)
                    {
                        best = static_cast<i32>(ci);
                        best_num = num;
                        best_den = den;
                    }
                    ci = (ci + cinc) % pn;
                }
            }
            // Strays more than the error: num / den > (max_error16 / 16)^2.
            if (best >= 0 && best_num * 256 > max_error16 * max_error16 * best_den)
            {
                Pt p = raw[static_cast<u32>(best)];
                p.raw = static_cast<u32>(best);
                out->Insert(i + 1, p);
            }
            else
            {
                ++i;
            }
        }
        // Split long edges.
        if (opt.max_edge_cells > 0 && (opt.tessellate_walls || opt.tessellate_areas))
        {
            const i64 limit2 = static_cast<i64>(opt.max_edge_cells) * opt.max_edge_cells;
            for (u32 i = 0; i < out->Size();)
            {
                const u32 ii = (i + 1) % out->Size();
                const Pt a = (*out)[i];
                const Pt b = (*out)[ii];
                i32 split = -1;
                const u32 ci = (a.raw + 1) % pn;
                bool tess = false;
                tess = tess || (opt.tessellate_walls && (raw[ci].r & kContourRegionMask) == 0);
                tess = tess || (opt.tessellate_areas && (raw[ci].r & kContourAreaBorder) != 0);
                if (tess)
                {
                    const i64 dx = b.x - a.x;
                    const i64 dz = b.z - a.z;
                    if (dx * dx + dz * dz > limit2)
                    {
                        const u32 n = b.raw < a.raw ? b.raw + pn - a.raw : b.raw - a.raw;
                        if (n > 1)
                        {
                            // Rounded by the direction in lexical order so both sides of an edge split at one place.
                            split = (b.x > a.x || (b.x == a.x && b.z > a.z))
                                        ? static_cast<i32>((a.raw + n / 2) % pn)
                                        : static_cast<i32>((a.raw + (n + 1) / 2) % pn);
                        }
                    }
                }
                if (split >= 0)
                {
                    Pt p = raw[static_cast<u32>(split)];
                    p.raw = static_cast<u32>(split);
                    out->Insert(i + 1, p);
                }
                else
                {
                    ++i;
                }
            }
        }
        // The neighbour comes from the raw point after the vertex, the border-vertex flag from the vertex itself.
        for (Pt& p : *out)
        {
            const u32 ai = (p.raw + 1) % pn;
            p.r = (raw[ai].r & (kContourRegionMask | kContourAreaBorder)) | (raw[p.raw].r & kContourBorderVertex);
        }
        // Drop repeated corners.
        for (u32 i = 0; i < out->Size();)
        {
            const u32 n = out->Size();
            if (n > 1 && SamePoint((*out)[i], (*out)[(i + 1) % n]))
            {
                out->Remove(i);
            }
            else
            {
                ++i;
            }
        }
    }

    // Joins a hole into an outline along the shortest diagonal that crosses nothing.
    bool MergeHoles(Vector<Pt>* outline, Vector<Hole>* holes)
    {
        for (u32 h = 0; h < holes->Size(); ++h)
        {
            Hole& hole = (*holes)[h];
            hole.leftmost = 0;
            hole.min_x = hole.verts[0].x;
            hole.min_z = hole.verts[0].z;
            for (u32 k = 1; k < hole.verts.Size(); ++k)
            {
                if (hole.verts[k].x < hole.min_x || (hole.verts[k].x == hole.min_x && hole.verts[k].z < hole.min_z))
                {
                    hole.min_x = hole.verts[k].x;
                    hole.min_z = hole.verts[k].z;
                    hole.leftmost = k;
                }
            }
        }
        // By leftmost vertex (a total order: the ties keep the order the holes were found in).
        for (u32 a = 1; a < holes->Size(); ++a)
        {
            for (u32 b = a; b > 0; --b)
            {
                Hole& p = (*holes)[b - 1];
                Hole& q = (*holes)[b];
                if (q.min_x < p.min_x || (q.min_x == p.min_x && q.min_z < p.min_z))
                {
                    Hole t = Move(p);
                    p = Move(q);
                    q = Move(t);
                }
                else
                {
                    break;
                }
            }
        }
        for (u32 h = 0; h < holes->Size(); ++h)
        {
            Hole& hole = (*holes)[h];
            i32 index = -1;
            u32 best = hole.leftmost;
            for (u32 iter = 0; iter < hole.verts.Size(); ++iter)
            {
                const Pt corner = hole.verts[best];
                Vector<Diag> diags;
                for (u32 j = 0; j < outline->Size(); ++j)
                {
                    if (InCone(j, *outline, corner))
                    {
                        const i64 dx = (*outline)[j].x - corner.x;
                        const i64 dz = (*outline)[j].z - corner.z;
                        diags.Push(Diag{j, dx * dx + dz * dz});
                    }
                }
                if (diags.Size() > 1)
                {
                    Sort(Span<Diag>(diags.Data(), diags.Size()), [](const Diag& a, const Diag& b)
                         { return a.dist != b.dist ? a.dist < b.dist : a.vert < b.vert; });
                }
                for (const Diag& d : diags)
                {
                    const Pt& pt = (*outline)[d.vert];
                    bool hit = IntersectsContour(pt, corner, static_cast<i32>(d.vert), *outline);
                    for (u32 k = h; k < holes->Size() && !hit; ++k)
                    {
                        hit = IntersectsContour(pt, corner, -1, (*holes)[k].verts);
                    }
                    if (!hit)
                    {
                        index = static_cast<i32>(d.vert);
                        break;
                    }
                }
                if (index >= 0)
                {
                    break;
                }
                best = (best + 1) % hole.verts.Size();
            }
            if (index < 0)
            {
                return false;
            }
            // outline up to and including `index`, the whole hole from `best` round to `best`, back to `index`.
            Vector<Pt> merged;
            const u32 na = outline->Size();
            const u32 nb = hole.verts.Size();
            for (u32 k = 0; k <= na; ++k)
            {
                merged.Push((*outline)[(static_cast<u32>(index) + k) % na]);
            }
            for (u32 k = 0; k <= nb; ++k)
            {
                merged.Push(hole.verts[(best + k) % nb]);
            }
            *outline = Move(merged);
        }
        return true;
    }
};

const Contour& ContourSet::At(u32 index) const
{
    ENGINE_ASSERT(index < contours_.Size(), "a contour index is below ContourCount");
    return contours_[index];
}

Span<const ContourVertex> ContourSet::Vertices(u32 index) const
{
    if (index >= contours_.Size())
    {
        return Span<const ContourVertex>();
    }
    return Span<const ContourVertex>(vertices_.Data() + contours_[index].first, contours_[index].count);
}

Status ContourSet::Build(const CompactHeightField& compact, const RegionField& regions, const ContourOptions& options,
                         ContourSet* out)
{
    *out = ContourSet();
    if (compact.Width() > kMaxContourExtent || compact.Depth() > kMaxContourExtent ||
        regions.SpanCount() != compact.SpanCount() || !IsFinite(options.max_error) || options.max_error < 0.0f ||
        options.max_error > 64.0f)
    {
        return Status::InvalidParam;
    }
    const u32 spans = compact.SpanCount();
    if (spans == 0)
    {
        return Status::Ok;
    }
    ContourBuilder b(compact, regions, options);
    b.max_error16 = static_cast<i64>(Floor(options.max_error * 16.0f + 0.5f));
    b.cx.Resize(spans);
    b.cz.Resize(spans);
    b.flags.Resize(spans);
    for (u32 z = 0; z < compact.Depth(); ++z)
    {
        for (u32 x = 0; x < compact.Width(); ++x)
        {
            const u32 first = compact.First(x, z);
            for (u32 k = 0; k < compact.Count(x, z); ++k)
            {
                b.cx[first + k] = static_cast<u16>(x);
                b.cz[first + k] = static_cast<u16>(z);
            }
        }
    }
    // The edges of each span that face another region (bit d set).
    for (u32 i = 0; i < spans; ++i)
    {
        b.flags[i] = 0;
        const u16 r = regions.RegionOf(i);
        if (r != 0 && !IsBorderRegion(r) && r > regions.RegionCount())
        {
            return Status::InvalidParam;
        }
        if (r == 0 || IsBorderRegion(r))
        {
            continue;
        }
        u8 same = 0;
        for (u32 dir = 0; dir < 4; ++dir)
        {
            const u32 n = b.Nb(i, dir);
            if (n != kNoSpan && regions.RegionOf(n) == r)
            {
                same = static_cast<u8>(same | (1u << dir));
            }
        }
        b.flags[i] = static_cast<u8>(same ^ 0xF);
    }
    // Trace in scan order; the outlines and holes of a region collect under its id.
    const u32 count = regions.RegionCount();
    Vector<Vector<Vector<Pt>>> outlines;
    Vector<Vector<Vector<Pt>>> holes;
    outlines.Resize(count + 1);
    holes.Resize(count + 1);
    Vector<Pt> raw;
    Vector<Pt> simple;
    for (u32 i = 0; i < spans; ++i)
    {
        if (b.flags[i] == 0)
        {
            continue;
        }
        raw.Clear();
        if (!b.Walk(i, &raw))
        {
            return Status::Budget;
        }
        b.Simplify(raw, &simple);
        if (simple.Size() < 3)
        {
            continue;
        }
        const u16 r = regions.RegionOf(i);
        Vector<Pt> copy;
        for (const Pt& p : simple)
        {
            copy.Push(p);
        }
        if (PolygonArea2(copy) > 0)
        {
            outlines[r].Push(Move(copy));
        }
        else
        {
            holes[r].Push(Move(copy));
        }
    }
    ContourSet set;
    for (u32 r = 1; r <= count; ++r)
    {
        const u32 no = outlines[r].Size();
        if (no == 0)
        {
            continue;
        }
        // Each hole goes to the outline that contains its leftmost corner.
        Vector<Vector<Hole>> mine;
        mine.Resize(no);
        for (Vector<Pt>& h : holes[r])
        {
            u32 owner = 0;
            if (no > 1)
            {
                // The first outline that strictly contains some corner of the hole (a corner on a boundary may count
                // either way); the first outline when none does.
                for (u32 o = 0; o < no && owner == 0; ++o)
                {
                    for (const Pt& hp : h)
                    {
                        if (PointInPolygon(outlines[r][o], hp.x, hp.z))
                        {
                            owner = o + 1;
                            break;
                        }
                    }
                }
                owner = owner == 0 ? 0 : owner - 1;
            }
            if (owner < no)
            {
                Hole hole;
                hole.verts = Move(h);
                mine[owner].Push(Move(hole));
            }
        }
        for (u32 o = 0; o < no; ++o)
        {
            Vector<Pt>& outline = outlines[r][o];
            if (mine[o].Size() > 0 && !b.MergeHoles(&outline, &mine[o]))
            {
                return Status::Budget;  // no diagonal that crosses nothing: the outline cannot be made simple
            }
            Contour c;
            c.region = static_cast<u16>(r);
            c.area = regions.AreaOf(static_cast<u16>(r));
            c.first = set.vertices_.Size();
            c.count = outline.Size();
            for (const Pt& p : outline)
            {
                ContourVertex v;
                v.x = p.x;
                v.y = p.y;
                v.z = p.z;
                v.flags = p.r;
                set.vertices_.Push(v);
            }
            set.contours_.Push(c);
        }
    }
    *out = Move(set);
    return Status::Ok;
}

}  // namespace vse::nav
