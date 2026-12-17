// Straight paths, rays, local movement and random points over the loaded mesh (the second half of NavMeshQuery).

#include "lang/scalar.h"
#include "navigation/nav_math.h"
#include "navigation/nav_polymesh.h"
#include "navigation/nav_query.h"

namespace vse::nav
{

namespace
{

constexpr u32 kSpNone = 0xFFFFFFFFu;
constexpr u32 kSpMaxWalk = 4096;  // the most polygons a ray walks through
constexpr u32 kSpRandomTries = 32;

// Positive when c is on the left of the line a to b (counter-clockwise), seen on the ground plane.
f32 SpSide(const Vec3& a, const Vec3& b, const Vec3& c)
{
    return (b.x - a.x) * (c.z - a.z) - (b.z - a.z) * (c.x - a.x);
}

bool SpSame3(const Vec3& a, const Vec3& b)
{
    const f32 dy = a.y - b.y;
    return DistanceSquaredXZ(a, b) + dy * dy < 1.0e-8f;
}

bool SpSame(const Vec3& a, const Vec3& b)
{
    return DistanceSquaredXZ(a, b) < 1.0e-8f;
}

Vec3 SpLerp(const Vec3& a, const Vec3& b, f32 t)
{
    return Vec3(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t);
}

f32 SpDistSqSegmentXZ(const Vec3& p, const Vec3& a, const Vec3& b)
{
    const f32 dx = b.x - a.x;
    const f32 dz = b.z - a.z;
    const f32 len2 = dx * dx + dz * dz;
    f32 t = 0.0f;
    if (len2 > 0.0f)
    {
        t = ((p.x - a.x) * dx + (p.z - a.z) * dz) / len2;
        t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    }
    const f32 ex = a.x + dx * t - p.x;
    const f32 ez = a.z + dz * t - p.z;
    return ex * ex + ez * ez;
}

u32 SpVerts(const NavMesh& mesh, PolyRef ref, Vec3* out)
{
    const NavTile* tile = mesh.TileOf(ref);
    const NavPoly& poly = tile->polys[ref.Poly()];
    for (u32 i = 0; i < poly.count; ++i)
    {
        out[i] = tile->verts[poly.verts[i]];
    }
    return poly.count;
}

bool SpUsable(const NavPoly& p, const Filter& filter)
{
    return (p.flags & kFlagDisabled) == 0 && filter.Passes(p.flags);
}

// A way out of a polygon: across a stretch of one of its edges to `next`, or a wall (`next` null).
struct SpOpening
{
    PolyRef next;
    Vec3 a;
    Vec3 b;
    u32 edge = 0;
};

// Calls fn for every opening of a polygon in edge order: the edges to a neighbour of the tile, the stretches of the
// links of a border edge, and every other edge as a wall.
template <class Fn> void SpForEachOpening(const NavMesh& mesh, PolyRef ref, Fn&& fn)
{
    const NavTile* tile = mesh.TileOf(ref);
    const NavPoly& poly = tile->polys[ref.Poly()];
    const TileRef tile_ref = ref.ToTileRef();
    for (u32 e = 0; e < poly.count; ++e)
    {
        SpOpening o;
        o.edge = e;
        const Vec3& a = tile->verts[poly.verts[e]];
        const Vec3& b = tile->verts[poly.verts[(e + 1) % poly.count]];
        const u32 nb = poly.neighbors[e];
        if (nb != kNoNeighbor && (nb & kPortalFlag) == 0)
        {
            o.next = mesh.MakePolyRef(tile_ref, nb);
            o.a = a;
            o.b = b;
            fn(o);
            continue;
        }
        bool linked = false;
        if (nb != kNoNeighbor)
        {
            for (u32 k = 0; k < poly.link_count; ++k)
            {
                const NavLink& link = tile->links[poly.first_link + k];
                if (link.edge != e)
                {
                    continue;
                }
                linked = true;
                o.next = link.ref;
                o.a = SpLerp(a, b, link.t_min);
                o.b = SpLerp(a, b, link.t_max);
                fn(o);
            }
        }
        if (!linked)
        {
            o.next = PolyRef();
            o.a = a;
            o.b = b;
            fn(o);
        }
    }
}

// The orientation of a polygon on the ground plane: 1 when it is wound counter-clockwise, else -1.
f32 SpOrientation(const Vec3* v, u32 n)
{
    return PolygonArea2XZ(v, n) >= 0.0f ? 1.0f : -1.0f;
}

struct SpClip
{
    f32 tmin = 0.0f;
    f32 tmax = 1.0f;
    u32 seg_max = kSpNone;  // the edge the segment leaves by, or none when it ends inside
    u32 seg_alt = kSpNone;  // another edge it leaves by at the same place (through a corner), or none
};

// Clips the segment p0 to p1 by a convex polygon (Cyrus-Beck); false when it misses the polygon.
bool SpClipSegment(const Vec3* v, u32 n, const Vec3& p0, const Vec3& p1, SpClip* out)
{
    const f32 sign = SpOrientation(v, n);
    const f32 dx = p1.x - p0.x;
    const f32 dz = p1.z - p0.z;
    f32 tmin = 0.0f;
    f32 tmax = 1.0f;
    u32 seg_max = kSpNone;
    u32 seg_alt = kSpNone;
    const f32 seg_len = Sqrt(dx * dx + dz * dz);
    for (u32 e = 0; e < n; ++e)
    {
        const Vec3& a = v[e];
        const Vec3& b = v[(e + 1) % n];
        const f32 ex = b.x - a.x;
        const f32 ez = b.z - a.z;
        const f32 edge_len = Sqrt(ex * ex + ez * ez);
        f32 f0 = sign * SpSide(a, b, p0);
        f32 fd = sign * (ex * dz - ez * dx);
        if (Abs(fd) <= 1.0e-6f * edge_len * seg_len)
        {
            fd = 0.0f;  // along the edge to within rounding
        }
        if (f0 < 0.0f && f0 >= -1.0e-5f * (edge_len > 1.0f ? edge_len : 1.0f))
        {
            f0 = 0.0f;  // on the border to within rounding
        }
        if (fd == 0.0f)
        {
            if (f0 < 0.0f)
            {
                return false;
            }
            continue;
        }
        const f32 t = -f0 / fd;
        if (fd < 0.0f)
        {
            if (t < tmax - 1.0e-6f)
            {
                tmax = t;
                seg_max = e;
                seg_alt = kSpNone;
            }
            else if (seg_max != kSpNone && t <= tmax + 1.0e-6f && seg_alt == kSpNone)
            {
                seg_alt = e;
            }
        }
        else if (t > tmin)
        {
            tmin = t;
        }
        if (tmin > tmax)
        {
            return false;
        }
    }
    out->tmin = tmin;
    out->tmax = tmax;
    out->seg_max = seg_max;
    out->seg_alt = seg_alt;
    return true;
}

Status SpCheckStart(const NavMesh& mesh, PolyRef start, const Filter& filter)
{
    if (filter.Validate() != Status::Ok)
    {
        return Status::InvalidParam;
    }
    const NavPoly* poly = mesh.Poly(start);
    if (poly == nullptr)
    {
        return Status::Stale;
    }
    if (mesh.TileOf(start)->agent != filter.agent_type)
    {
        return Status::InvalidParam;
    }
    return SpUsable(*poly, filter) ? Status::Ok : Status::NotFound;
}

// A point of a convex polygon chosen by two numbers in [0, 1): s picks a triangle of the fan by area and the place
// along it, t the distance from the first corner.
Vec3 SpPointInPoly(const Vec3* v, u32 n, f32 s, f32 t)
{
    f32 areas[kMaxPolyVerts] = {};
    f32 total = 0.0f;
    for (u32 i = 2; i < n; ++i)
    {
        areas[i] = Abs(TriangleArea2XZ(v[0], v[i - 1], v[i]));
        total += areas[i];
    }
    if (n < 3 || total <= 0.0f)
    {
        return v[0];
    }
    const f32 target = s * total;
    f32 before = 0.0f;
    u32 pick = n - 1;
    for (u32 i = 2; i < n; ++i)
    {
        if (areas[i] > 0.0f && before + areas[i] > target)
        {
            pick = i;
            break;
        }
        before += areas[i];
    }
    const f32 along = areas[pick] > 0.0f ? (target - before) / areas[pick] : 0.0f;
    const f32 mix = along < 0.0f ? 0.0f : (along > 1.0f ? 1.0f : along);
    const f32 r = Sqrt(t);
    const f32 wa = 1.0f - r;
    const f32 wb = r * (1.0f - mix);
    const f32 wc = r * mix;
    const Vec3& a = v[0];
    const Vec3& b = v[pick - 1];
    const Vec3& c = v[pick];
    return Vec3(a.x * wa + b.x * wb + c.x * wc, a.y * wa + b.y * wb + c.y * wc, a.z * wa + b.z * wb + c.z * wc);
}

f32 SpPolyArea(const NavMesh& mesh, PolyRef ref)
{
    Vec3 v[kMaxPolyVerts];
    const u32 n = SpVerts(mesh, ref, v);
    return Abs(PolygonArea2XZ(v, n));
}

}  // namespace

Status NavMeshQuery::StraightSegment(const Vec3& start, const Vec3& end, Span<const PolyRef> corridor, u32 options,
                                     u8 start_flag, u8 end_flag, Vector<StraightPoint>* out) const
{
    const u32 n = static_cast<u32>(corridor.Size());
    Vec3 first;
    Vec3 last;
    if (mesh_->ClosestPointOnPoly(corridor[0], start, &first, nullptr) != Status::Ok ||
        mesh_->ClosestPointOnPoly(corridor[n - 1], end, &last, nullptr) != Status::Ok)
    {
        return Status::InvalidParam;
    }
    // The portal between corridor[i - 1] and corridor[i] (1 to n - 1), left and right as seen walking through it.
    const auto portal = [&](u32 i, Vec3* left, Vec3* right)
    {
        bool found = false;
        Vec3 v[kMaxPolyVerts];
        const u32 count = SpVerts(*mesh_, corridor[i - 1], v);
        // Walking out of a counter-clockwise polygon through an edge, the edge's last corner is on the left.
        const f32 sign = SpOrientation(v, count);
        SpForEachOpening(*mesh_, corridor[i - 1],
                         [&](const SpOpening& o)
                         {
                             if (found || o.next != corridor[i])
                             {
                                 return;
                             }
                             found = true;
                             *left = sign > 0.0f ? o.b : o.a;
                             *right = sign > 0.0f ? o.a : o.b;
                         });
        return found;
    };
    bool failed = false;
    u32 last_index = 0;
    Vec3 last_pos = first;
    const auto append = [&](const Vec3& pos, u32 poly_index, u8 flags)
    {
        if (out->Size() > 0 && SpSame3((*out)[out->Size() - 1].pos, pos))
        {
            (*out)[out->Size() - 1].flags = static_cast<u8>((*out)[out->Size() - 1].flags | flags);
            (*out)[out->Size() - 1].poly = corridor[poly_index];
            return;
        }
        StraightPoint p;
        p.pos = pos;
        p.poly = corridor[poly_index];
        p.flags = flags;
        out->Push(p);
    };
    // A corner at portal `index`: first the points where the segment from the previous corner crosses portals between.
    const auto corner = [&](const Vec3& pos, u32 index, u8 flags)
    {
        if (options != 0)
        {
            for (u32 k = last_index + 1; k < index && k < n; ++k)
            {
                const bool wanted = (options & kStraightAllCrossings) != 0 ||
                                    mesh_->Poly(corridor[k - 1])->area != mesh_->Poly(corridor[k])->area;
                if (!wanted)
                {
                    continue;
                }
                Vec3 l;
                Vec3 r;
                if (!portal(k, &l, &r))
                {
                    failed = true;
                    return;
                }
                f32 s = 0.0f;
                f32 t = 0.0f;
                if (IntersectSegmentsXZ(last_pos, pos, l, r, &s, &t))
                {
                    append(SpLerp(l, r, t), k, 0);
                }
            }
        }
        append(pos, index < n ? index : n - 1, flags);
        last_index = index;
        last_pos = pos;
    };
    append(first, 0, start_flag);
    Vec3 apex = first;
    Vec3 pl = first;
    Vec3 pr = first;
    u32 apex_i = 0;
    u32 left_i = 0;
    u32 right_i = 0;
    const u64 cap = 4ull * (n + 1ull) * (n + 1ull) + 64ull;
    u64 steps = 0;
    for (u32 i = 1; i <= n; ++i)
    {
        if (++steps > cap)
        {
            return Status::OutOfNodes;
        }
        Vec3 nl = last;
        Vec3 nr = last;
        if (i < n && !portal(i, &nl, &nr))
        {
            return Status::InvalidParam;
        }
        // The right side moves in.
        if (SpSide(apex, pr, nr) >= 0.0f)
        {
            if (SpSame(apex, pr) || SpSide(apex, pl, nr) < 0.0f)
            {
                pr = nr;
                right_i = i;
            }
            else
            {
                corner(pl, left_i, 0);
                apex = pl;
                apex_i = left_i;
                pl = apex;
                pr = apex;
                left_i = apex_i;
                right_i = apex_i;
                i = apex_i;
                continue;
            }
        }
        // The left side moves in.
        if (SpSide(apex, pl, nl) <= 0.0f)
        {
            if (SpSame(apex, pl) || SpSide(apex, pr, nl) > 0.0f)
            {
                pl = nl;
                left_i = i;
            }
            else
            {
                corner(pr, right_i, 0);
                apex = pr;
                apex_i = right_i;
                pl = apex;
                pr = apex;
                left_i = apex_i;
                right_i = apex_i;
                i = apex_i;
                continue;
            }
        }
    }
    corner(last, n, end_flag);
    return failed ? Status::InvalidParam : Status::Ok;
}

Status NavMeshQuery::FindStraightPath(const Vec3& start, const Vec3& end, Span<const PolyRef> corridor, u32 options,
                                      Vector<StraightPoint>* out, const Filter* filter) const
{
    out->Clear();
    const u32 n = static_cast<u32>(corridor.Size());
    if (n == 0 || !IsFinitePoint(start) || !IsFinitePoint(end) ||
        (options & ~(kStraightAreaCrossings | kStraightAllCrossings)) != 0)
    {
        return Status::InvalidParam;
    }
    for (u32 i = 0; i < n; ++i)
    {
        if (mesh_->Poly(corridor[i]) == nullptr)
        {
            return Status::Stale;
        }
    }
    // The corridor is cut where it crosses an off-mesh link (two neighbours with no edge between them): each piece is
    // pulled tight on its own, and the link's two ends are points of the path.
    u32 begin = 0;
    Vec3 seg_start = start;
    for (u32 i = 0; i < n; ++i)
    {
        if (i + 1 < n)
        {
            bool edge = false;
            SpForEachOpening(*mesh_, corridor[i],
                             [&](const SpOpening& o) { edge = edge || o.next == corridor[i + 1]; });
            if (edge)
            {
                continue;
            }
        }
        const Span<const PolyRef> piece(corridor.Data() + begin, i + 1 - begin);
        const u8 start_flag = begin == 0 ? kStraightStart : 0;
        if (i + 1 == n)
        {
            const Status s = StraightSegment(seg_start, end, piece, options, start_flag, kStraightEnd, out);
            if (s != Status::Ok)
            {
                out->Clear();
                return s;
            }
            break;
        }
        // The cheapest open link from this polygon to the next, by the walk to it and the crossing.
        const NavTile* tile = mesh_->TileOf(corridor[i]);
        const NavPoly& poly = tile->polys[corridor[i].Poly()];
        const NavOffMeshConn* best = nullptr;
        f32 best_cost = 0.0f;
        for (u32 k = 0; k < poly.off_count; ++k)
        {
            const NavOffMeshConn& c = tile->off_conns[poly.off_first + k];
            NavMesh::OffMeshInfo info;
            if (c.to != corridor[i + 1] || mesh_->OffMeshLinkInfo(c.link, &info) != Status::Ok || !info.enabled ||
                (filter != nullptr && !mesh_->OffMeshLinkUsable(c.link, *filter)))
            {
                continue;
            }
            const auto d3 = [](const Vec3& a, const Vec3& b)
            {
                const f32 dx = a.x - b.x;
                const f32 dy = a.y - b.y;
                const f32 dz = a.z - b.z;
                return Sqrt(dx * dx + dy * dy + dz * dz);
            };
            const f32 walk_scale = filter != nullptr ? filter->AreaCost(poly.area) : 1.0f;
            const f32 cross_scale = filter != nullptr ? filter->AreaCost(info.link.area) : 1.0f;
            const f32 cost = d3(seg_start, c.from_pos) * walk_scale + d3(c.from_pos, c.to_pos) * cross_scale;
            if (best == nullptr || cost < best_cost)
            {
                best = &c;
                best_cost = cost;
            }
        }
        if (best == nullptr)
        {
            out->Clear();
            return Status::InvalidParam;  // two polygons that nothing joins
        }
        const Status s = StraightSegment(seg_start, best->from_pos, piece, options, start_flag, 0, out);
        if (s != Status::Ok)
        {
            out->Clear();
            return s;
        }
        NavMesh::OffMeshInfo info;
        StraightPoint& step = (*out)[out->Size() - 1];
        step.flags = static_cast<u8>(step.flags | kStraightOffMesh);
        step.user_id = mesh_->OffMeshLinkInfo(best->link, &info) == Status::Ok ? info.link.user_id : 0u;
        seg_start = best->to_pos;
        begin = i + 1;
    }
    if (out->Size() == 1)
    {
        (*out)[0].flags = static_cast<u8>((*out)[0].flags | kStraightEnd);
    }
    return Status::Ok;
}

Status NavMeshQuery::IsPathValid(Span<const PolyRef> path, const Filter& filter) const
{
    if (path.Size() == 0 || filter.Validate() != Status::Ok)
    {
        return Status::InvalidParam;
    }
    for (u32 i = 0; i < path.Size(); ++i)
    {
        const NavPoly* poly = mesh_->Poly(path[i]);
        if (poly == nullptr)
        {
            return Status::Stale;
        }
        if (mesh_->TileOf(path[i])->agent != filter.agent_type)
        {
            return Status::InvalidParam;
        }
        if (!SpUsable(*poly, filter))
        {
            return Status::NotFound;
        }
    }
    for (u32 i = 0; i + 1 < path.Size(); ++i)
    {
        bool joined = false;
        SpForEachOpening(*mesh_, path[i], [&](const SpOpening& o) { joined = joined || o.next == path[i + 1]; });
        const NavTile* tile = mesh_->TileOf(path[i]);
        const NavPoly& poly = tile->polys[path[i].Poly()];
        for (u32 k = 0; !joined && k < poly.off_count; ++k)
        {
            const NavOffMeshConn& c = tile->off_conns[poly.off_first + k];
            joined = c.to == path[i + 1] && mesh_->OffMeshLinkUsable(c.link, filter);
        }
        if (!joined)
        {
            return Status::NotFound;
        }
    }
    return Status::Ok;
}

Status NavMeshQuery::Raycast(PolyRef start, const Vec3& from, const Vec3& to, const Filter& filter, RaycastHit* hit,
                             Vector<PolyRef>* visited) const
{
    *hit = RaycastHit();
    if (visited != nullptr)
    {
        visited->Clear();
    }
    if (!IsFinitePoint(from) || !IsFinitePoint(to))
    {
        return Status::InvalidParam;
    }
    const Status check = SpCheckStart(*mesh_, start, filter);
    if (check != Status::Ok)
    {
        return check;
    }
    PolyRef cur = start;
    f32 progress = 0.0f;
    for (u32 step = 0; step < kSpMaxWalk; ++step)
    {
        if (visited != nullptr)
        {
            visited->Push(cur);
        }
        Vec3 v[kMaxPolyVerts];
        const u32 n = SpVerts(*mesh_, cur, v);
        SpClip clip;
        if (!SpClipSegment(v, n, from, to, &clip))
        {
            hit->hit = true;  // the segment does not pass through the polygon: it starts off the mesh
            hit->t = progress;
            return Status::Ok;
        }
        progress = clip.tmax > progress ? clip.tmax : progress;
        if (clip.seg_max == kSpNone)
        {
            hit->t = 1.0f;
            return Status::Ok;
        }
        const Vec3 at = SpLerp(from, to, clip.tmax);
        PolyRef next;
        SpForEachOpening(*mesh_, cur,
                         [&](const SpOpening& o)
                         {
                             if ((o.edge != clip.seg_max && o.edge != clip.seg_alt) || !(o.next.IsValid()) ||
                                 next.IsValid())
                             {
                                 return;
                             }
                             const NavPoly* np = mesh_->Poly(o.next);
                             if (np == nullptr || !SpUsable(*np, filter))
                             {
                                 return;
                             }
                             const f32 dx = o.b.x - o.a.x;
                             const f32 dz = o.b.z - o.a.z;
                             const f32 len2 = dx * dx + dz * dz;
                             const f32 u = len2 > 0.0f ? ((at.x - o.a.x) * dx + (at.z - o.a.z) * dz) / len2 : 0.0f;
                             if (u >= -1.0e-4f && u <= 1.0f + 1.0e-4f)
                             {
                                 next = o.next;
                             }
                         });
        if (next.IsValid())
        {
            cur = next;
            continue;
        }
        const Vec3& a = v[clip.seg_max];
        const Vec3& b = v[(clip.seg_max + 1) % n];
        const f32 sign = SpOrientation(v, n);
        f32 nx = sign * (b.z - a.z);  // outward: right of a counter-clockwise edge
        f32 nz = -sign * (b.x - a.x);
        const f32 len = Sqrt(nx * nx + nz * nz);
        if (len > 0.0f)
        {
            nx /= len;
            nz /= len;
        }
        hit->hit = true;
        hit->t = progress > 1.0f ? 1.0f : progress;
        hit->normal = Vec3(nx, 0.0f, nz);
        return Status::Ok;
    }
    return Status::OutOfNodes;
}

Status NavMeshQuery::Flood(PolyRef start, const Vec3& center, f32 radius, const Filter& filter, bool* full)
{
    open_.Clear();          // a search left in the heap would name nodes of the old pool
    slice_.active = false;  // a sliced search in progress is abandoned: its nodes are gone
    pool_.Reset();
    *full = false;
    pool_.FindOrAdd(start, PolyRef());
    const f32 r2 = radius * radius;
    for (u32 i = 0; i < pool_.Count(); ++i)
    {
        const PolyRef ref = pool_.At(i).poly;
        SpForEachOpening(*mesh_, ref,
                         [&](const SpOpening& o)
                         {
                             if (!o.next.IsValid())
                             {
                                 return;
                             }
                             const NavPoly* np = mesh_->Poly(o.next);
                             if (np == nullptr || !SpUsable(*np, filter) || SpDistSqSegmentXZ(center, o.a, o.b) > r2)
                             {
                                 return;
                             }
                             const u32 before = pool_.Count();
                             const u32 m = pool_.FindOrAdd(o.next, PolyRef());
                             if (m == kNoNode)
                             {
                                 *full = true;
                                 return;
                             }
                             if (pool_.Count() != before)
                             {
                                 pool_.At(m).parent = i;
                             }
                         });
    }
    return Status::Ok;
}

Status NavMeshQuery::FindWallSegments(PolyRef start, const Vec3& center, f32 radius, const Filter& filter,
                                      Vector<WallSegment>* out)
{
    out->Clear();
    Vector<PolyRef> polys;
    const Status flood = FindPolysAround(start, center, radius, filter, &polys);
    if (flood != Status::Ok && flood != Status::OutOfNodes)
    {
        return flood;
    }
    const auto emit = [&](const Vec3& a, const Vec3& b)
    {
        WallSegment w;
        w.a = a;
        w.b = b;
        out->Push(w);
    };
    for (const PolyRef ref : polys)
    {
        const NavTile* tile = mesh_->TileOf(ref);
        const NavPoly& poly = tile->polys[ref.Poly()];
        const TileRef tile_ref = ref.ToTileRef();
        for (u32 e = 0; e < poly.count; ++e)
        {
            const Vec3& a = tile->verts[poly.verts[e]];
            const Vec3& b = tile->verts[poly.verts[(e + 1) % poly.count]];
            const u32 nb = poly.neighbors[e];
            if (nb == kNoNeighbor)
            {
                emit(a, b);
                continue;
            }
            if ((nb & kPortalFlag) == 0)
            {
                const NavPoly* next = mesh_->Poly(mesh_->MakePolyRef(tile_ref, nb));
                if (next == nullptr || !SpUsable(*next, filter))
                {
                    emit(a, b);
                }
                continue;
            }
            // A tile border: the stretches covered by a link to a polygon the filter passes are open, every other
            // stretch (no link, or a refused polygon) is a wall.
            struct Range
            {
                f32 lo;
                f32 hi;
                bool open;
            };
            Vector<Range> ranges;
            for (u32 k = 0; k < poly.link_count; ++k)
            {
                const NavLink& link = tile->links[poly.first_link + k];
                if (link.edge != e)
                {
                    continue;
                }
                const NavPoly* next = mesh_->Poly(link.ref);
                Range r;
                r.lo = link.t_min;
                r.hi = link.t_max;
                r.open = next != nullptr && SpUsable(*next, filter);
                usize at = ranges.Size();
                ranges.Push(r);
                while (at > 0 && ranges[at - 1].lo > r.lo)
                {
                    ranges[at] = ranges[at - 1];
                    --at;
                }
                ranges[at] = r;
            }
            f32 cursor = 0.0f;
            for (const Range& r : ranges)
            {
                if (r.lo > cursor + 1.0e-4f)
                {
                    emit(SpLerp(a, b, cursor), SpLerp(a, b, r.lo));
                }
                if (!r.open)
                {
                    emit(SpLerp(a, b, r.lo), SpLerp(a, b, r.hi));
                }
                cursor = r.hi > cursor ? r.hi : cursor;
            }
            if (cursor < 1.0f - 1.0e-4f)
            {
                emit(SpLerp(a, b, cursor), b);
            }
        }
    }
    return flood;
}

Status NavMeshQuery::FindPolysAround(PolyRef start, const Vec3& center, f32 radius, const Filter& filter,
                                     Vector<PolyRef>* out)
{
    out->Clear();
    if (!IsFinitePoint(center) || !(radius >= 0.0f) || radius > 1.0e7f)
    {
        return Status::InvalidParam;
    }
    const Status check = SpCheckStart(*mesh_, start, filter);
    if (check != Status::Ok)
    {
        return check;
    }
    bool full = false;
    Flood(start, center, radius, filter, &full);
    out->Resize(pool_.Count());
    for (u32 i = 0; i < pool_.Count(); ++i)
    {
        (*out)[i] = pool_.At(i).poly;
    }
    return full ? Status::OutOfNodes : Status::Ok;
}

Status NavMeshQuery::MoveAlongSurface(PolyRef start, const Vec3& from, const Vec3& to, const Filter& filter,
                                      Vec3* result, Vector<PolyRef>* visited)
{
    if (visited != nullptr)
    {
        visited->Clear();
    }
    if (!IsFinitePoint(from) || !IsFinitePoint(to))
    {
        return Status::InvalidParam;
    }
    const Status check = SpCheckStart(*mesh_, start, filter);
    if (check != Status::Ok)
    {
        return check;
    }
    open_.Clear();
    slice_.active = false;
    pool_.Reset();
    pool_.FindOrAdd(start, PolyRef());
    const Vec3 mid = SpLerp(from, to, 0.5f);
    const f32 half = Sqrt(DistanceSquaredXZ(from, to)) * 0.5f + 0.001f;
    const f32 r2 = half * half;
    u32 best = 0;
    Vec3 best_pos = from;
    f32 best_d2 = 3.0e38f;
    bool full = false;
    for (u32 i = 0; i < pool_.Count(); ++i)
    {
        const PolyRef ref = pool_.At(i).poly;
        Vec3 v[kMaxPolyVerts];
        const u32 n = SpVerts(*mesh_, ref, v);
        if (PointInConvexPolygonXZ(to, v, n))
        {
            best = i;
            best_pos = to;
            best_d2 = 0.0f;
            break;
        }
        SpForEachOpening(*mesh_, ref,
                         [&](const SpOpening& o)
                         {
                             const NavPoly* np = o.next.IsValid() ? mesh_->Poly(o.next) : nullptr;
                             if (np == nullptr || !SpUsable(*np, filter))
                             {
                                 Vec3 closest;
                                 f32 t = 0.0f;
                                 if (ClosestPointOnSegment(to, o.a, o.b, &closest, &t) == Status::Ok)
                                 {
                                     const f32 d2 = DistanceSquaredXZ(to, closest);
                                     if (d2 < best_d2)
                                     {
                                         best_d2 = d2;
                                         best = i;
                                         best_pos = closest;
                                     }
                                 }
                                 return;
                             }
                             if (SpDistSqSegmentXZ(mid, o.a, o.b) > r2)
                             {
                                 return;
                             }
                             const u32 before = pool_.Count();
                             const u32 m = pool_.FindOrAdd(o.next, PolyRef());
                             if (m == kNoNode)
                             {
                                 full = true;
                                 return;
                             }
                             if (pool_.Count() != before)
                             {
                                 pool_.At(m).parent = i;
                             }
                         });
    }
    Vec3 on_surface = best_pos;
    if (mesh_->ClosestPointOnPoly(pool_.At(best).poly, best_pos, &on_surface, nullptr) != Status::Ok)
    {
        on_surface = best_pos;
    }
    *result = on_surface;
    if (visited != nullptr)
    {
        u32 length = 0;
        for (u32 k = best; k != kNoNode; k = pool_.At(k).parent)
        {
            ++length;
        }
        visited->Resize(length);
        u32 at = length;
        for (u32 k = best; k != kNoNode; k = pool_.At(k).parent)
        {
            (*visited)[--at] = pool_.At(k).poly;
        }
    }
    return full ? Status::OutOfNodes : Status::Ok;
}

Status NavMeshQuery::FindRandomPoint(const Filter& filter, NavRandom* random, PolyRef* ref, Vec3* point) const
{
    if (filter.Validate() != Status::Ok || filter.agent_type >= mesh_->AgentCount())
    {
        return Status::InvalidParam;
    }
    const TileGrid& grid = mesh_->Grid();
    // Walks the polygons the filter passes in tile and polygon order; stops when fn returns true.
    const auto walk = [&](const auto& fn)
    {
        for (u32 i = 0; i < grid.TileCount(); ++i)
        {
            TileRef tile_ref;
            if (mesh_->TileRefAt(filter.agent_type, grid.CoordOf(i), &tile_ref) != Status::Ok)
            {
                continue;
            }
            const NavTile* tile = mesh_->Tile(tile_ref);
            for (u32 k = 0; k < tile->polys.Size(); ++k)
            {
                if (SpUsable(tile->polys[k], filter))
                {
                    const PolyRef pr = mesh_->MakePolyRef(tile_ref, k);
                    if (fn(pr, SpPolyArea(*mesh_, pr)))
                    {
                        return;
                    }
                }
            }
        }
    };
    f32 total = 0.0f;
    walk(
        [&](PolyRef, f32 area)
        {
            total += area;
            return false;
        });
    if (!(total > 0.0f))
    {
        return Status::NotFound;
    }
    const f32 target = random->NextFloat() * total;
    f32 before = 0.0f;
    PolyRef chosen;
    walk(
        [&](PolyRef pr, f32 area)
        {
            if (area <= 0.0f)
            {
                return false;
            }
            chosen = pr;  // the last candidate stands when rounding leaves the target above all of them
            if (before + area > target)
            {
                return true;
            }
            before += area;
            return false;
        });
    Vec3 v[kMaxPolyVerts];
    const u32 n = SpVerts(*mesh_, chosen, v);
    const f32 s = random->NextFloat();
    const f32 t = random->NextFloat();
    const Vec3 p = SpPointInPoly(v, n, s, t);
    Vec3 on_surface = p;
    if (mesh_->ClosestPointOnPoly(chosen, p, &on_surface, nullptr) != Status::Ok)
    {
        on_surface = p;
    }
    *ref = chosen;
    if (point != nullptr)
    {
        *point = on_surface;
    }
    return Status::Ok;
}

Status NavMeshQuery::FindRandomPointAround(PolyRef start, const Vec3& center, f32 radius, const Filter& filter,
                                           NavRandom* random, PolyRef* ref, Vec3* point)
{
    if (!IsFinitePoint(center) || !(radius > 0.0f) || radius > 1.0e7f)
    {
        return Status::InvalidParam;
    }
    const Status check = SpCheckStart(*mesh_, start, filter);
    if (check != Status::Ok)
    {
        return check;
    }
    bool full = false;
    Flood(start, center, radius, filter, &full);
    // A place drawn evenly from the circle (by rejection in its square, no trigonometry), kept when a reached polygon
    // holds it: the places of the mesh in the circle are drawn evenly, whatever the sizes of the polygons.
    for (u32 attempt = 0; attempt < kSpRandomTries; ++attempt)
    {
        const f32 dx = (random->NextFloat() * 2.0f - 1.0f) * radius;
        const f32 dz = (random->NextFloat() * 2.0f - 1.0f) * radius;
        if (dx * dx + dz * dz > radius * radius)
        {
            continue;  // outside the circle: the square is drawn from, so `+ - * /` only
        }
        const Vec3 p(center.x + dx, center.y, center.z + dz);
        for (u32 i = 0; i < pool_.Count(); ++i)
        {
            const PolyRef candidate = pool_.At(i).poly;
            Vec3 v[kMaxPolyVerts];
            const u32 n = SpVerts(*mesh_, candidate, v);
            if (!PointInConvexPolygonXZ(p, v, n))
            {
                continue;
            }
            Vec3 on_surface = p;
            if (mesh_->ClosestPointOnPoly(candidate, p, &on_surface, nullptr) != Status::Ok)
            {
                on_surface = p;
            }
            *ref = candidate;
            if (point != nullptr)
            {
                *point = on_surface;
            }
            return Status::Ok;
        }
    }
    return Status::NotFound;
}

}  // namespace vse::nav
