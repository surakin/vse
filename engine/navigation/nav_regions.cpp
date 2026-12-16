#include "navigation/nav_regions.h"

#include "algorithm.h"
#include "lang/utility.h"

namespace vse::nav
{

namespace
{

constexpr u32 kNone = kNoSpan;

bool Contains(const Vector<u16>& v, u16 x)
{
    for (u16 e : v)
    {
        if (e == x)
        {
            return true;
        }
    }
    return false;
}

void SortUnique(Vector<u16>* v)
{
    if (v->Size() > 1)
    {
        Sort(Span<u16>(v->Data(), v->Size()), [](u16 a, u16 b) { return a < b; });
    }
    Vector<u16> out;
    for (u16 e : *v)
    {
        if (out.Size() == 0 || out[out.Size() - 1] != e)
        {
            out.Push(e);
        }
    }
    *v = Move(out);
}

// Replaces `from` by `to` in a sorted set, keeping it a sorted set; a set without `from` is left as it is.
void Replace(Vector<u16>* v, u16 from, u16 to)
{
    if (!Contains(*v, from))
    {
        return;
    }
    Vector<u16> out;
    bool has_to = false;
    for (u16 e : *v)
    {
        if (e == from)
        {
            continue;
        }
        has_to = has_to || e == to;
        out.Push(e);
    }
    if (!has_to)
    {
        out.Push(to);
    }
    SortUnique(&out);
    *v = Move(out);
}

void Remove(Vector<u16>* v, u16 gone)
{
    Vector<u16> out;
    for (u16 e : *v)
    {
        if (e != gone)
        {
            out.Push(e);
        }
    }
    *v = Move(out);
}

struct Info
{
    u32 count = 0;
    u8 area = 0;
    bool null_contact = false;    // some span has no neighbour in a region (a wall, a drop, nothing walkable)
    bool border_contact = false;  // some span touches the border band
    bool alive = false;
    Vector<u16> adj;     // the regions it touches, sorted
    Vector<u16> floors;  // the regions that share a column with it, sorted
    Vector<u32> members;
};

struct Sweep
{
    u16 nei = 0xFFFF;  // 0xFFFF: none yet, 0: not unique
    u16 ns = 0;
    u16 id = 0;
};

}  // namespace

struct RegionBuilder
{
    const CompactHeightField& chf;
    const RegionOptions& opt;
    u32 width = 0;
    u32 depth = 0;
    u32 spans = 0;
    Vector<u16> cx;
    Vector<u16> cz;
    Vector<u16> reg;
    Vector<u16> rdist;  // the distance from the seed of the region, while it grows
    Vector<u8> dist;    // the distance field of the open space
    Vector<u8> mark;

    RegionBuilder(const CompactHeightField& c, const RegionOptions& o) : chf(c), opt(o) {}

    u32 Nb(u32 span, u32 dir) const { return chf.Neighbor(cx[span], cz[span], span, dir); }
    u8 Area(u32 span) const { return chf.At(span).area; }

    void Setup()
    {
        width = chf.Width();
        depth = chf.Depth();
        spans = chf.SpanCount();
        cx.Resize(spans);
        cz.Resize(spans);
        reg.Resize(spans);
        rdist.Resize(spans);
        mark.Resize(spans);
        for (u32 i = 0; i < spans; ++i)
        {
            reg[i] = 0;
            rdist[i] = 0;
            mark[i] = 0;
        }
        for (u32 z = 0; z < depth; ++z)
        {
            for (u32 x = 0; x < width; ++x)
            {
                const u32 first = chf.First(x, z);
                for (u32 k = 0; k < chf.Count(x, z); ++k)
                {
                    cx[first + k] = static_cast<u16>(x);
                    cz[first + k] = static_cast<u16>(z);
                }
            }
        }
    }

    void PaintRect(u32 x0, u32 x1, u32 z0, u32 z1, u16 id)
    {
        for (u32 z = z0; z < z1; ++z)
        {
            for (u32 x = x0; x < x1; ++x)
            {
                const u32 first = chf.First(x, z);
                for (u32 k = 0; k < chf.Count(x, z); ++k)
                {
                    if (Area(first + k) != kAreaNotWalkable)
                    {
                        reg[first + k] = id;
                    }
                }
            }
        }
    }

    void PaintBorder()
    {
        const u32 b = Min(opt.border_cells, Max(width, depth));
        if (b == 0)
        {
            return;
        }
        PaintRect(0, Min(b, width), 0, depth, static_cast<u16>(1 | kBorderRegion));
        PaintRect(width - Min(b, width), width, 0, depth, static_cast<u16>(2 | kBorderRegion));
        PaintRect(0, width, 0, Min(b, depth), static_cast<u16>(3 | kBorderRegion));
        PaintRect(0, width, depth - Min(b, depth), depth, static_cast<u16>(4 | kBorderRegion));
    }

    // The distance field, smoothed by a 3 by 3 box where it is more than 2 units from an edge.
    void DistanceField()
    {
        Vector<u8> raw;
        chf.BorderDistances(&raw);
        dist.Resize(spans);
        for (u32 i = 0; i < spans; ++i)
        {
            const u32 cd = raw[i];
            if (cd <= 2)
            {
                dist[i] = static_cast<u8>(cd);
                continue;
            }
            u32 sum = cd;
            for (u32 dir = 0; dir < 4; ++dir)
            {
                const u32 n = Nb(i, dir);
                if (n == kNone)
                {
                    sum += cd * 2;
                    continue;
                }
                sum += raw[n];
                const u32 n2 = chf.Neighbor(cx[n], cz[n], n, (dir + 1) & 3);
                sum += n2 != kNone ? static_cast<u32>(raw[n2]) : cd;
            }
            dist[i] = static_cast<u8>((sum + 5) / 9);
        }
    }

    // Grows the regions into the open spans at `level` or above, one ring at a time. 0 for `max_iter`: until nothing
    // changes. The ring is decided before any span of it is set, so the order of the scan does not matter.
    void Expand(u32 level, u32 max_iter)
    {
        Vector<u32> at;
        Vector<u16> to;
        Vector<u16> to_dist;
        for (u32 iter = 0; max_iter == 0 || iter < max_iter; ++iter)
        {
            at.Clear();
            to.Clear();
            to_dist.Clear();
            for (u32 i = 0; i < spans; ++i)
            {
                if (reg[i] != 0 || Area(i) == kAreaNotWalkable || dist[i] < level)
                {
                    continue;
                }
                u16 r = 0;
                u32 best = 0xFFFF;
                for (u32 dir = 0; dir < 4; ++dir)
                {
                    const u32 n = Nb(i, dir);
                    if (n == kNone || Area(n) != Area(i) || reg[n] == 0 || IsBorderRegion(reg[n]))
                    {
                        continue;
                    }
                    const u32 d = static_cast<u32>(rdist[n]) + 2;
                    if (d < best)
                    {
                        best = d;
                        r = reg[n];
                    }
                }
                if (r != 0)
                {
                    at.Push(i);
                    to.Push(r);
                    to_dist.Push(static_cast<u16>(best));
                }
            }
            if (at.Size() == 0)
            {
                return;
            }
            for (u32 k = 0; k < at.Size(); ++k)
            {
                reg[at[k]] = to[k];
                rdist[at[k]] = to_dist[k];
            }
        }
    }

    // Grows a new region from a seed over the spans at `level` or above; false when nothing was kept.
    bool Flood(u32 seed, u32 level, u16 id)
    {
        const u8 area = Area(seed);
        Vector<u32> stack;
        stack.Push(seed);
        reg[seed] = id;
        rdist[seed] = 0;
        const u32 low = level >= 2 ? level - 2 : 0;
        u32 count = 0;
        while (stack.Size() > 0)
        {
            const u32 c = stack[stack.Size() - 1];
            stack.Resize(stack.Size() - 1);
            // A span that touches another region (also across a corner) is left out, so regions never wrap round.
            u16 other = 0;
            for (u32 dir = 0; dir < 4 && other == 0; ++dir)
            {
                const u32 n = Nb(c, dir);
                if (n == kNone || Area(n) != area)
                {
                    continue;
                }
                const u16 nr = reg[n];
                if (IsBorderRegion(nr))
                {
                    continue;
                }
                if (nr != 0 && nr != id)
                {
                    other = nr;
                    break;
                }
                const u32 n2 = chf.Neighbor(cx[n], cz[n], n, (dir + 1) & 3);
                if (n2 != kNone && Area(n2) == area)
                {
                    const u16 nr2 = reg[n2];
                    if (!IsBorderRegion(nr2) && nr2 != 0 && nr2 != id)
                    {
                        other = nr2;
                    }
                }
            }
            if (other != 0)
            {
                reg[c] = 0;
                continue;
            }
            ++count;
            for (u32 dir = 0; dir < 4; ++dir)
            {
                const u32 n = Nb(c, dir);
                if (n == kNone || Area(n) != area)
                {
                    continue;
                }
                if (dist[n] >= low && reg[n] == 0)
                {
                    reg[n] = id;
                    rdist[n] = 0;
                    stack.Push(n);
                }
            }
        }
        return count > 0;
    }

    // Returns the number of regions made (ids 1 to it), or 0xFFFFFFFF when there would be too many.
    u32 Watershed()
    {
        DistanceField();
        u32 max_dist = 0;
        for (u32 i = 0; i < spans; ++i)
        {
            max_dist = Max<u32>(max_dist, dist[i]);
        }
        u32 level = (max_dist + 1) & ~1u;
        u32 next = 1;
        do
        {
            level = level >= 2 ? level - 2 : 0;
            Expand(level, 8);
            for (u32 i = 0; i < spans; ++i)
            {
                if (dist[i] >= level && reg[i] == 0 && Area(i) != kAreaNotWalkable)
                {
                    if (next > kMaxRegions)
                    {
                        return 0xFFFFFFFFu;
                    }
                    if (Flood(i, level, static_cast<u16>(next)))
                    {
                        ++next;
                    }
                }
            }
        } while (level > 0);
        Expand(0, 0);
        return next - 1;
    }

    u32 Monotone()
    {
        const u32 b = opt.border_cells;
        if (b * 2 >= width || b * 2 >= depth)
        {
            return 0;
        }
        u32 next = 1;
        Vector<Sweep> sweeps;
        Vector<u16> prev;
        sweeps.Resize(spans + 2);  // a row holds at most this many sweeps
        for (u32 z = b; z < depth - b; ++z)
        {
            prev.Resize(next + 1);
            for (u32 k = 0; k < prev.Size(); ++k)
            {
                prev[k] = 0;
            }
            u32 rid = 1;
            for (u32 x = b; x < width - b; ++x)
            {
                const u32 first = chf.First(x, z);
                for (u32 k = 0; k < chf.Count(x, z); ++k)
                {
                    const u32 i = first + k;
                    if (Area(i) == kAreaNotWalkable)
                    {
                        continue;
                    }
                    u32 sid = 0;
                    const u32 west = Nb(i, 0);
                    if (west != kNone && reg[west] != 0 && !IsBorderRegion(reg[west]) && Area(west) == Area(i))
                    {
                        sid = reg[west];
                    }
                    if (sid == 0)
                    {
                        if (rid > kMaxRegions)
                        {
                            return 0xFFFFFFFFu;
                        }
                        sid = rid++;
                        sweeps[sid] = Sweep();
                    }
                    const u32 south = Nb(i, 3);
                    if (south != kNone)
                    {
                        const u16 nr = reg[south];
                        if (nr != 0 && !IsBorderRegion(nr) && Area(south) == Area(i))
                        {
                            Sweep& sw = sweeps[sid];
                            if (sw.nei == 0xFFFF || sw.nei == nr)
                            {
                                sw.nei = nr;
                                ++sw.ns;
                                ++prev[nr];
                            }
                            else
                            {
                                sw.nei = 0;
                            }
                        }
                    }
                    reg[i] = static_cast<u16>(sid);
                }
            }
            for (u32 s = 1; s < rid; ++s)
            {
                Sweep& sw = sweeps[s];
                if (sw.nei != 0 && sw.nei != 0xFFFF && prev[sw.nei] == sw.ns)
                {
                    sw.id = sw.nei;
                }
                else
                {
                    if (next > kMaxRegions)
                    {
                        return 0xFFFFFFFFu;
                    }
                    sw.id = static_cast<u16>(next++);
                }
            }
            for (u32 x = b; x < width - b; ++x)
            {
                const u32 first = chf.First(x, z);
                for (u32 k = 0; k < chf.Count(x, z); ++k)
                {
                    const u32 i = first + k;
                    if (Area(i) != kAreaNotWalkable)
                    {
                        reg[i] = sweeps[reg[i]].id;
                    }
                }
            }
        }
        return next - 1;
    }

    Vector<Info> Infos(u32 count)
    {
        Vector<Info> infos;
        infos.Resize(count + 1);
        for (u32 i = 0; i < spans; ++i)
        {
            const u16 r = reg[i];
            if (r == 0 || IsBorderRegion(r))
            {
                continue;
            }
            Info& info = infos[r];
            info.alive = true;
            info.count++;
            info.area = Area(i);
            info.members.Push(i);
            for (u32 dir = 0; dir < 4; ++dir)
            {
                const u32 n = Nb(i, dir);
                if (n == kNone || reg[n] == 0)
                {
                    info.null_contact = true;
                }
                else if (IsBorderRegion(reg[n]))
                {
                    info.border_contact = true;
                }
                else if (reg[n] != r)
                {
                    info.adj.Push(reg[n]);
                }
            }
        }
        for (u32 z = 0; z < depth; ++z)
        {
            for (u32 x = 0; x < width; ++x)
            {
                const u32 first = chf.First(x, z);
                const u32 n = chf.Count(x, z);
                for (u32 a = 0; a < n; ++a)
                {
                    const u16 ra = reg[first + a];
                    if (ra == 0 || IsBorderRegion(ra))
                    {
                        continue;
                    }
                    for (u32 c = a + 1; c < n; ++c)
                    {
                        const u16 rc = reg[first + c];
                        if (rc != 0 && !IsBorderRegion(rc) && rc != ra)
                        {
                            infos[ra].floors.Push(rc);
                            infos[rc].floors.Push(ra);
                        }
                    }
                }
            }
        }
        for (u32 r = 1; r <= count; ++r)
        {
            SortUnique(&infos[r].adj);
            SortUnique(&infos[r].floors);
        }
        return infos;
    }

    // The number of separate stretches along which region `a` touches region `b`.
    u32 ContactSegments(const Info& a, u16 rb)
    {
        Vector<u32> contact;
        for (u32 m : a.members)
        {
            for (u32 dir = 0; dir < 4; ++dir)
            {
                const u32 n = Nb(m, dir);
                if (n != kNone && reg[n] == rb)
                {
                    mark[m] = 1;
                    contact.Push(m);
                    break;
                }
            }
        }
        u32 segments = 0;
        Vector<u32> stack;
        for (u32 m : contact)
        {
            if (mark[m] != 1)
            {
                continue;
            }
            ++segments;
            mark[m] = 2;
            stack.Push(m);
            while (stack.Size() > 0)
            {
                const u32 s = stack[stack.Size() - 1];
                stack.Resize(stack.Size() - 1);
                for (u32 dir = 0; dir < 4; ++dir)
                {
                    const u32 n = Nb(s, dir);
                    if (n != kNone && mark[n] == 1)
                    {
                        mark[n] = 2;
                        stack.Push(n);
                    }
                }
            }
        }
        for (u32 m : contact)
        {
            mark[m] = 0;
        }
        return segments;
    }

    bool CanMerge(const Info& a, u16 ra, const Info& b, u16 rb)
    {
        return a.area == b.area && !Contains(a.floors, rb) && !Contains(b.floors, ra) && ContactSegments(a, rb) == 1 &&
               ContactSegments(b, ra) == 1;
    }

    // Folds region `from` into `into`.
    void Merge(Vector<Info>* infos, u16 into, u16 from)
    {
        Info& a = (*infos)[into];
        Info& b = (*infos)[from];
        for (u32 m : b.members)
        {
            reg[m] = into;
            a.members.Push(m);
        }
        a.count += b.count;
        a.null_contact = a.null_contact || b.null_contact;
        a.border_contact = a.border_contact || b.border_contact;
        Vector<u16> touched;
        for (u16 e : b.adj)
        {
            touched.Push(e);
            a.adj.Push(e);
        }
        for (u16 e : b.floors)
        {
            touched.Push(e);
            a.floors.Push(e);
        }
        SortUnique(&a.adj);
        SortUnique(&a.floors);
        Remove(&a.adj, into);
        Remove(&a.adj, from);
        Remove(&a.floors, into);
        Remove(&a.floors, from);
        SortUnique(&touched);
        for (u16 t : touched)
        {
            if (t == into || t == from)
            {
                continue;
            }
            Replace(&(*infos)[t].adj, from, into);
            Replace(&(*infos)[t].floors, from, into);
            // A region that did not touch `from` through the lists below keeps them as they were.
        }
        b.alive = false;
        b.count = 0;
        b.members.Clear();
        b.adj.Clear();
        b.floors.Clear();
    }

    // Removes small islands, merges small regions into their neighbours and numbers what is left from 1; returns the
    // new count.
    u32 MergeAndFilter(u32 count)
    {
        Vector<Info> infos = Infos(count);
        // Islands: connected groups of regions that are small and touch no border.
        Vector<u8> visited;
        visited.Resize(count + 1);
        for (u32 r = 0; r <= count; ++r)
        {
            visited[r] = 0;
        }
        for (u32 r = 1; r <= count; ++r)
        {
            if (!infos[r].alive || visited[r] != 0)
            {
                continue;
            }
            Vector<u16> trace;
            Vector<u16> stack;
            stack.Push(static_cast<u16>(r));
            visited[r] = 1;
            u32 total = 0;
            bool border = false;
            while (stack.Size() > 0)
            {
                const u16 c = stack[stack.Size() - 1];
                stack.Resize(stack.Size() - 1);
                total += infos[c].count;
                border = border || infos[c].border_contact;
                trace.Push(c);
                for (u16 n : infos[c].adj)
                {
                    if (visited[n] == 0 && infos[n].alive)
                    {
                        visited[n] = 1;
                        stack.Push(n);
                    }
                }
            }
            if (total < opt.min_region_cells && !border)
            {
                for (u16 t : trace)
                {
                    for (u32 m : infos[t].members)
                    {
                        reg[m] = 0;
                    }
                    infos[t].alive = false;
                    infos[t].count = 0;
                    infos[t].members.Clear();
                }
            }
        }
        // Merging, until a pass changes nothing.
        for (bool merged = true; merged;)
        {
            merged = false;
            for (u32 r = 1; r <= count; ++r)
            {
                Info& ri = infos[r];
                if (!ri.alive || ri.count == 0)
                {
                    continue;
                }
                if (ri.count > opt.merge_region_cells && ri.null_contact)
                {
                    continue;
                }
                u32 smallest = 0xFFFFFFFFu;
                u16 target = 0;
                for (u16 n : ri.adj)
                {
                    Info& rj = infos[n];
                    if (!rj.alive || rj.count >= smallest)
                    {
                        continue;
                    }
                    if (CanMerge(ri, static_cast<u16>(r), rj, n))
                    {
                        smallest = rj.count;
                        target = n;
                    }
                }
                if (target != 0)
                {
                    Merge(&infos, target, static_cast<u16>(r));
                    merged = true;
                }
            }
        }
        // Numbers.
        Vector<u16> remap;
        remap.Resize(count + 1);
        u32 n = 0;
        for (u32 r = 0; r <= count; ++r)
        {
            remap[r] = 0;
            if (r != 0 && infos[r].alive && infos[r].count != 0)
            {
                remap[r] = static_cast<u16>(++n);
            }
        }
        for (u32 i = 0; i < spans; ++i)
        {
            if (reg[i] != 0 && !IsBorderRegion(reg[i]))
            {
                reg[i] = remap[reg[i]];
            }
        }
        return n;
    }
};

Status RegionField::Build(const CompactHeightField& compact, const RegionOptions& options, RegionField* out)
{
    *out = RegionField();
    RegionBuilder b(compact, options);
    b.Setup();
    if (b.spans == 0)
    {
        return Status::Ok;
    }
    b.PaintBorder();
    const u32 made = options.method == RegionMethod::Monotone ? b.Monotone() : b.Watershed();
    if (made == 0xFFFFFFFFu)
    {
        return Status::Budget;
    }
    const u32 count = b.MergeAndFilter(made);

    RegionField field;
    field.region_count_ = count;
    field.cells_.Resize(count + 1);
    field.area_.Resize(count + 1);
    field.layer_.Resize(count + 1);
    for (u32 r = 0; r <= count; ++r)
    {
        field.cells_[r] = 0;
        field.area_[r] = 0;
        field.layer_[r] = 0;
    }
    for (u32 i = 0; i < b.spans; ++i)
    {
        const u16 r = b.reg[i];
        if (r != 0 && !IsBorderRegion(r))
        {
            field.cells_[r]++;
            field.area_[r] = compact.At(i).area;
        }
    }
    // Layers: each region joins the lowest layer of a neighbour that holds nothing lying over it.
    Vector<Info> infos = b.Infos(count);
    Vector<u8> layer;
    layer.Resize(count + 1);
    for (u32 r = 0; r <= count; ++r)
    {
        layer[r] = 0xFF;
    }
    u32 layers = 0;
    for (u32 r = 1; r <= count; ++r)
    {
        u32 pick = 0xFFFFFFFFu;
        for (u16 n : infos[r].adj)
        {
            const u32 l = layer[n];
            if (l == 0xFF || l >= pick)
            {
                continue;
            }
            bool clash = false;
            for (u16 f : infos[r].floors)
            {
                clash = clash || layer[f] == l;
            }
            if (!clash)
            {
                pick = l;
            }
        }
        if (pick == 0xFFFFFFFFu)
        {
            if (layers >= kMaxRegionLayers)
            {
                return Status::Budget;
            }
            pick = layers++;
        }
        layer[r] = static_cast<u8>(pick);
        field.layer_[r] = static_cast<u8>(pick);
    }
    field.layer_count_ = layers;
    field.regions_ = Move(b.reg);
    *out = Move(field);
    return Status::Ok;
}

}  // namespace vse::nav
