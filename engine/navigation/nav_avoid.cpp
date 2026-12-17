#include "navigation/nav_avoid.h"

#include "jobs/parallel_for.h"
#include "lang/scalar.h"
#include "navigation/nav_math.h"
#include "spatial/query.h"

namespace vse::nav
{

namespace
{

// The most height two agents may differ by and still see each other (they share a floor).
constexpr f32 kAvWallTouch = 0.05f;  // metres from a border at which an agent counts as standing on it
constexpr f32 kAvHeightRange = 2.0f;

struct AvVec
{
    f32 x = 0.0f;
    f32 z = 0.0f;
};

AvVec AvMake(f32 x, f32 z)
{
    AvVec v;
    v.x = x;
    v.z = z;
    return v;
}

AvVec AvAdd(AvVec a, AvVec b)
{
    return AvMake(a.x + b.x, a.z + b.z);
}

AvVec AvSub(AvVec a, AvVec b)
{
    return AvMake(a.x - b.x, a.z - b.z);
}

AvVec AvScale(AvVec a, f32 s)
{
    return AvMake(a.x * s, a.z * s);
}

f32 AvDot(AvVec a, AvVec b)
{
    return a.x * b.x + a.z * b.z;
}

f32 AvDet(AvVec a, AvVec b)
{
    return a.x * b.z - a.z * b.x;
}

f32 AvLen2(AvVec a)
{
    return AvDot(a, a);
}

AvVec AvNormal(AvVec a)
{
    const f32 l = Sqrt(AvLen2(a));
    return l > 1.0e-12f ? AvScale(a, 1.0f / l) : AvMake(0.0f, 0.0f);
}

// A half-plane of allowed velocities: the left of the directed line through `point`.
struct AvLine
{
    AvVec point;
    AvVec dir;
};

constexpr f32 kAvEps = 1.0e-5f;

// The point of a line nearest `opt` (or farthest along `opt` for a direction objective) inside the speed circle and
// every earlier line.
bool AvProgram1(const Vector<AvLine>& lines, usize line_no, f32 radius, AvVec opt, bool direction_objective,
                AvVec* result)
{
    const AvLine& line = lines[line_no];
    const f32 dot = AvDot(line.point, line.dir);
    const f32 disc = dot * dot + radius * radius - AvLen2(line.point);
    if (disc < 0.0f)
    {
        return false;
    }
    const f32 root = Sqrt(disc);
    f32 left = -dot - root;
    f32 right = -dot + root;
    for (usize i = 0; i < line_no; ++i)
    {
        const f32 denom = AvDet(line.dir, lines[i].dir);
        const f32 numer = AvDet(lines[i].dir, AvSub(line.point, lines[i].point));
        if (Abs(denom) <= kAvEps)
        {
            if (numer < 0.0f)
            {
                return false;
            }
            continue;
        }
        const f32 t = numer / denom;
        if (denom >= 0.0f)
        {
            right = t < right ? t : right;
        }
        else
        {
            left = t > left ? t : left;
        }
        if (left > right)
        {
            return false;
        }
    }
    if (direction_objective)
    {
        *result = AvDot(opt, line.dir) > 0.0f ? AvAdd(line.point, AvScale(line.dir, right))
                                              : AvAdd(line.point, AvScale(line.dir, left));
    }
    else
    {
        f32 t = AvDot(line.dir, AvSub(opt, line.point));
        t = t < left ? left : (t > right ? right : t);
        *result = AvAdd(line.point, AvScale(line.dir, t));
    }
    return true;
}

// The best point for all lines in order; returns the index of the first line that could not be met, or the count.
usize AvProgram2(const Vector<AvLine>& lines, f32 radius, AvVec opt, bool direction_objective, AvVec* result)
{
    if (direction_objective)
    {
        *result = AvScale(opt, radius);
    }
    else if (AvLen2(opt) > radius * radius)
    {
        *result = AvScale(AvNormal(opt), radius);
    }
    else
    {
        *result = opt;
    }
    for (usize i = 0; i < lines.Size(); ++i)
    {
        if (AvDet(lines[i].dir, AvSub(lines[i].point, *result)) > 0.0f)
        {
            const AvVec keep = *result;
            if (!AvProgram1(lines, i, radius, opt, direction_objective, result))
            {
                *result = keep;
                return i;
            }
        }
    }
    return lines.Size();
}

// When the lines cannot all be met: keep the first `wall_lines` as they are and minimise the worst violation of the
// rest.
void AvProgram3(const Vector<AvLine>& lines, usize wall_lines, usize begin, f32 radius, AvVec* result)
{
    f32 distance = 0.0f;
    for (usize i = begin; i < lines.Size(); ++i)
    {
        if (AvDet(lines[i].dir, AvSub(lines[i].point, *result)) > distance)
        {
            Vector<AvLine> projected;
            for (usize k = 0; k < wall_lines; ++k)
            {
                projected.Push(lines[k]);
            }
            for (usize j = wall_lines; j < i; ++j)
            {
                AvLine line;
                const f32 det = AvDet(lines[i].dir, lines[j].dir);
                if (Abs(det) <= kAvEps)
                {
                    if (AvDot(lines[i].dir, lines[j].dir) > 0.0f)
                    {
                        continue;
                    }
                    line.point = AvScale(AvAdd(lines[i].point, lines[j].point), 0.5f);
                }
                else
                {
                    line.point = AvAdd(
                        lines[i].point,
                        AvScale(lines[i].dir, AvDet(lines[j].dir, AvSub(lines[i].point, lines[j].point)) / det));
                }
                line.dir = AvNormal(AvSub(lines[j].dir, lines[i].dir));
                projected.Push(line);
            }
            const AvVec keep = *result;
            if (AvProgram2(projected, radius, AvMake(-lines[i].dir.z, lines[i].dir.x), true, result) < projected.Size())
            {
                *result = keep;
            }
            distance = AvDet(lines[i].dir, AvSub(lines[i].point, *result));
        }
    }
}

Aabbd AvBox(const Vec3& pos, f32 r)
{
    return Aabbd::FromMinMax(Vec3d(pos.x - r, pos.y - 1.0f, pos.z - r), Vec3d(pos.x + r, pos.y + 1.0f, pos.z + r));
}

bool AvFinite(const Vec3& v)
{
    return IsFinite(v.x) && IsFinite(v.y) && IsFinite(v.z);
}

}  // namespace

Status Validate(const AvoidanceParams& p)
{
    const auto in = [](f32 v, f32 lo, f32 hi) { return IsFinite(v) && v >= lo && v <= hi; };
    if (!in(p.radius, 0.05f, 5.0f) || !in(p.max_speed, 1.0e-3f, 100.0f) || !in(p.neighbor_dist, 1.0e-3f, 100.0f) ||
        p.max_neighbors < 1 || p.max_neighbors > kMaxAvoidNeighbors || !in(p.time_horizon, 0.1f, 30.0f) ||
        !in(p.wall_horizon, 0.1f, 30.0f) || !in(p.separation_weight, 0.0f, 1.0f))
    {
        return Status::InvalidParam;
    }
    return Status::Ok;
}

Status ComputeAvoidance(const Vec3& pos, const Vec3& vel, const Vec3& preferred, const AvoidanceParams& params,
                        Span<const AvoidNeighbor> neighbors, Span<const WallSegment> walls, f32 dt, Vec3* out)
{
    *out = Vec3(0.0f, 0.0f, 0.0f);
    if (!AvFinite(pos) || !AvFinite(vel) || !AvFinite(preferred) || Validate(params) != Status::Ok || !(dt > 0.0f) ||
        !(dt <= 1.0f) || neighbors.Size() > 4096)
    {
        return Status::InvalidParam;
    }
    const AvVec p = AvMake(pos.x, pos.z);
    const AvVec v = AvMake(vel.x, vel.z);
    AvVec wanted = AvMake(preferred.x, preferred.z);
    // The nearest neighbours, by distance and then id.
    struct Near
    {
        f32 dist2;
        u32 id;
        usize index;
    };
    Vector<Near> order;
    for (usize i = 0; i < neighbors.Size(); ++i)
    {
        const AvoidNeighbor& n = neighbors[i];
        if (!AvFinite(n.pos) || !AvFinite(n.vel) || !IsFinite(n.radius) || n.radius < 0.0f)
        {
            return Status::InvalidParam;
        }
        Near item;
        item.dist2 = AvLen2(AvSub(AvMake(n.pos.x, n.pos.z), p));
        item.id = n.id;
        item.index = i;
        usize at = order.Size();
        order.Push(item);
        while (at > 0 &&
               (order[at - 1].dist2 > item.dist2 || (order[at - 1].dist2 == item.dist2 && order[at - 1].id > item.id)))
        {
            order[at] = order[at - 1];
            --at;
        }
        order[at] = item;
    }
    const usize count = order.Size() < params.max_neighbors ? order.Size() : static_cast<usize>(params.max_neighbors);
    // A push away from agents that are nearly touching.
    if (params.separation_weight > 0.0f)
    {
        for (usize k = 0; k < count; ++k)
        {
            const AvoidNeighbor& n = neighbors[order[k].index];
            const f32 reach = params.radius + n.radius + 0.5f * params.radius;
            const f32 d2 = order[k].dist2;
            if (d2 < reach * reach && d2 > 1.0e-12f)
            {
                const f32 d = Sqrt(d2);
                const AvVec away = AvScale(AvSub(p, AvMake(n.pos.x, n.pos.z)), 1.0f / d);
                wanted = AvAdd(wanted, AvScale(away, params.separation_weight * params.max_speed * (1.0f - d / reach)));
            }
        }
    }
    Vector<AvLine> lines;
    // Walls: the velocity may not carry the body through a border within the wall horizon.
    const f32 wall_range = params.wall_horizon * params.max_speed + params.radius + 0.01f;
    for (const WallSegment& w : walls)
    {
        const AvVec a = AvMake(w.a.x, w.a.z);
        const AvVec ab = AvSub(AvMake(w.b.x, w.b.z), a);
        const f32 len2 = AvLen2(ab);
        f32 t = len2 > 1.0e-12f ? AvDot(AvSub(p, a), ab) / len2 : 0.0f;
        const bool across = t >= 0.0f && t <= 1.0f;  // the agent is level with the segment, not past its end
        t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
        const AvVec q = AvAdd(a, AvScale(ab, t));
        const AvVec away = AvSub(p, q);
        const f32 d2 = AvLen2(away);
        if (d2 > wall_range * wall_range)
        {
            continue;
        }
        AvLine line;
        // The walkable side is the right of a to b, toward (b.z - a.z, a.x - b.x).
        const f32 seg_len = len2 > 1.0e-12f ? Sqrt(len2) : 0.0f;
        const AvVec side = seg_len > 0.0f ? AvMake(ab.z / seg_len, -ab.x / seg_len) : AvMake(0.0f, 0.0f);
        const f32 s = AvDot(AvSub(p, a), side);  // negative when the agent is beyond the border
        if (seg_len > 0.0f && across && (s < 0.0f || d2 < kAvWallTouch * kAvWallTouch))
        {
            // On the border (a path's corner lies on it) the direction away from the closest point is noise, and an
            // agent beyond it (an obstacle appeared on it) must be let back: the segment's own side decides.
            line.point = AvScale(side, -s / params.wall_horizon);
            line.dir = AvMake(side.z, -side.x);
        }
        else if (d2 >= kAvWallTouch * kAvWallTouch)
        {
            const f32 d = Sqrt(d2);
            const AvVec n = AvScale(away, 1.0f / d);
            // The mesh border is already the walkable space moved in by the agent's radius: the centre may stand on it.
            line.point = AvScale(n, -d / params.wall_horizon);
            line.dir = AvMake(n.z, -n.x);
        }
        else
        {
            continue;
        }
        lines.Push(line);
    }
    const usize wall_lines = lines.Size();
    // Other agents.
    const f32 inv_horizon = 1.0f / params.time_horizon;
    const f32 inv_dt = 1.0f / dt;
    for (usize k = 0; k < count; ++k)
    {
        const AvoidNeighbor& n = neighbors[order[k].index];
        const AvVec rel_pos = AvSub(AvMake(n.pos.x, n.pos.z), p);
        const AvVec rel_vel = AvSub(v, AvMake(n.vel.x, n.vel.z));
        const f32 dist2 = AvLen2(rel_pos);
        const f32 combined = params.radius + n.radius;
        const f32 combined2 = combined * combined;
        AvLine line;
        AvVec u;
        if (dist2 > combined2)
        {
            const AvVec w = AvSub(rel_vel, AvScale(rel_pos, inv_horizon));
            const f32 w2 = AvLen2(w);
            const f32 dot1 = AvDot(w, rel_pos);
            if (dot1 < 0.0f && dot1 * dot1 > combined2 * w2)
            {
                const f32 w_len = Sqrt(w2);
                const AvVec unit = AvScale(w, 1.0f / w_len);
                line.dir = AvMake(unit.z, -unit.x);
                u = AvScale(unit, combined * inv_horizon - w_len);
            }
            else
            {
                const f32 leg = Sqrt(dist2 - combined2);
                if (AvDet(rel_pos, w) > 0.0f)
                {
                    line.dir = AvScale(
                        AvMake(rel_pos.x * leg - rel_pos.z * combined, rel_pos.x * combined + rel_pos.z * leg),
                        1.0f / dist2);
                }
                else
                {
                    line.dir = AvScale(
                        AvMake(rel_pos.x * leg + rel_pos.z * combined, -rel_pos.x * combined + rel_pos.z * leg),
                        -1.0f / dist2);
                }
                u = AvSub(AvScale(line.dir, AvDot(rel_vel, line.dir)), rel_vel);
            }
        }
        else
        {
            // Already overlapping: get apart within one step.
            const AvVec w = AvSub(rel_vel, AvScale(rel_pos, inv_dt));
            const f32 w_len = Sqrt(AvLen2(w));
            const AvVec unit = w_len > 1.0e-9f ? AvScale(w, 1.0f / w_len) : AvMake(1.0f, 0.0f);
            line.dir = AvMake(unit.z, -unit.x);
            u = AvScale(unit, combined * inv_dt - w_len);
        }
        line.point = AvAdd(v, AvScale(u, 0.5f));
        lines.Push(line);
    }
    AvVec result;
    const usize failed = AvProgram2(lines, params.max_speed, wanted, false, &result);
    if (failed < lines.Size())
    {
        AvProgram3(lines, wall_lines, failed, params.max_speed, &result);
    }
    *out = Vec3(result.x, 0.0f, result.z);
    return Status::Ok;
}

AvoidanceWorld::AvoidanceWorld(jobs::Scheduler* scheduler) : scheduler_(scheduler) {}

Status AvoidanceWorld::Add(const AvoidanceParams& params, const Vec3& pos, u32* id)
{
    if (Validate(params) != Status::Ok || !AvFinite(pos))
    {
        return Status::InvalidParam;
    }
    // The lowest freed slot is used again, so a crowd that adds and removes agents does not run out of ids.
    usize slot = agents_.Size();
    for (usize i = 0; i < agents_.Size(); ++i)
    {
        if (!agents_[i].alive)
        {
            slot = i;
            break;
        }
    }
    if (slot >= kMaxAvoidAgents)
    {
        return Status::Budget;
    }
    Agent a;
    a.alive = true;
    a.params = params;
    a.pos = pos;
    const f32 r = params.radius;
    a.proxy = tree_.Insert(AvBox(pos, r), static_cast<spatial::SpatialKey>(slot), 0);
    if (a.proxy == spatial::kInvalidProxy)
    {
        return Status::Budget;
    }
    if (slot == agents_.Size())
    {
        agents_.Push(Move(a));
    }
    else
    {
        agents_[slot] = Move(a);
    }
    ++live_;
    widest_ = r > widest_ ? r : widest_;
    *id = static_cast<u32>(slot + 1);
    return Status::Ok;
}

Status AvoidanceWorld::Remove(u32 id)
{
    if (id == 0 || id > agents_.Size() || !agents_[id - 1].alive)
    {
        return Status::NotFound;
    }
    Agent& a = agents_[id - 1];
    tree_.Remove(a.proxy);
    a.alive = false;
    a.walls.Clear();
    --live_;
    return Status::Ok;
}

Status AvoidanceWorld::SetState(u32 id, const Vec3& pos, const Vec3& vel, const Vec3& preferred)
{
    if (id == 0 || id > agents_.Size() || !agents_[id - 1].alive)
    {
        return Status::NotFound;
    }
    if (!AvFinite(pos) || !AvFinite(vel) || !AvFinite(preferred))
    {
        return Status::InvalidParam;
    }
    Agent& a = agents_[id - 1];
    a.pos = pos;
    a.vel = vel;
    a.preferred = preferred;
    const f32 r = a.params.radius;
    tree_.Move(a.proxy, AvBox(pos, r));
    return Status::Ok;
}

Status AvoidanceWorld::SetParams(u32 id, const AvoidanceParams& params)
{
    if (id == 0 || id > agents_.Size() || !agents_[id - 1].alive)
    {
        return Status::NotFound;
    }
    if (Validate(params) != Status::Ok)
    {
        return Status::InvalidParam;
    }
    Agent& a = agents_[id - 1];
    a.params = params;
    widest_ = params.radius > widest_ ? params.radius : widest_;
    const Vec3 pos = a.pos;
    const f32 r = params.radius;
    tree_.Move(a.proxy, AvBox(pos, r));
    return Status::Ok;
}

Status AvoidanceWorld::RefreshWalls(u32 id, NavMeshQuery& query, const Filter& filter)
{
    if (id == 0 || id > agents_.Size() || !agents_[id - 1].alive)
    {
        return Status::NotFound;
    }
    Agent& a = agents_[id - 1];
    PolyRef poly;
    Vec3 on;
    const Status found = query.FindNearestPoly(a.pos, Vec3(1.0f, 2.0f, 1.0f), filter, &poly, &on);
    if (found != Status::Ok)
    {
        return found;
    }
    const f32 range = a.params.wall_horizon * a.params.max_speed + a.params.radius + 1.0f;
    Vector<WallSegment> fresh;
    const Status st = query.FindWallSegments(poly, on, range, filter, &fresh);
    if (st == Status::Ok || st == Status::OutOfNodes)
    {
        a.walls.Clear();
        for (const WallSegment& w : fresh)
        {
            a.walls.Push(w);
        }
    }
    return st;
}

void AvoidanceWorld::SolveOne(u32 index, f32 dt)
{
    Agent& a = agents_[index];
    Vector<AvoidNeighbor> found;
    Vector<f32> found_d2;
    Sphered sphere;
    sphere.center = Vec3d(a.pos.x, a.pos.y, a.pos.z);
    sphere.radius = a.params.neighbor_dist + widest_;
    Vector<spatial::SpatialKey> keys;
    spatial::OverlapKeys(tree_, sphere, spatial::QueryFilter(), spatial::Order::Ordered, &keys);
    for (const spatial::SpatialKey key : keys)
    {
        if (key == index)
        {
            continue;
        }
        const Agent& o = agents_[static_cast<usize>(key)];
        const f32 dy = o.pos.y - a.pos.y;
        const f32 limit = a.params.neighbor_dist + o.params.radius;
        if (Abs(dy) > kAvHeightRange || DistanceSquaredXZ(a.pos, o.pos) > limit * limit)
        {
            continue;
        }
        AvoidNeighbor n;
        n.id = static_cast<u32>(key) + 1;
        n.pos = o.pos;
        n.vel = o.vel;
        n.radius = o.params.radius;
        // Keep the nearest `max_neighbors`, sorted by distance and then id.
        const f32 d2 = DistanceSquaredXZ(a.pos, o.pos);
        const auto before = [&](const AvoidNeighbor& x, f32 xd2) { return xd2 < d2 || (xd2 == d2 && x.id < n.id); };
        usize at = found.Size();
        if (at >= a.params.max_neighbors)
        {
            if (before(found[at - 1], found_d2[at - 1]) || !(d2 < found_d2[at - 1] || found[at - 1].id > n.id))
            {
                continue;
            }
            --at;
            found.Pop();
            found_d2.Pop();
        }
        found.Push(n);
        found_d2.Push(d2);
        while (at > 0 && !before(found[at - 1], found_d2[at - 1]))
        {
            found[at] = found[at - 1];
            found_d2[at] = found_d2[at - 1];
            --at;
        }
        found[at] = n;
        found_d2[at] = d2;
    }
    // A deterministic nudge sideways by the agent's id (at most 3% of its top speed): agents that meet exactly head on,
    // the same distance from each other, would otherwise choose the same side and stop.
    const u32 mix = (index + 1u) * 2654435761u;
    const f32 sway = (static_cast<f32>((mix >> 16) & 0xFFu) / 255.0f - 0.5f) * 0.06f * a.params.max_speed;
    const f32 turn = found.Size() > 0 ? sway / a.params.max_speed : 0.0f;  // only with company
    const Vec3 wanted(a.preferred.x - a.preferred.z * turn, 0.0f, a.preferred.z + a.preferred.x * turn);
    Vec3 out;
    const Status st = ComputeAvoidance(a.pos, a.vel, wanted, a.params,
                                       Span<const AvoidNeighbor>(found.Data(), found.Size()),
                                       Span<const WallSegment>(a.walls.Data(), a.walls.Size()), dt, &out);
    a.result = st == Status::Ok ? out : Vec3(0.0f, 0.0f, 0.0f);  // only this agent's result is written
}

struct AvoidanceWorld::SolveJob
{
    AvoidanceWorld* world;
    const u32* indices;
    f32 dt;
};

void AvoidanceWorld::SolveRange(void* user, usize begin, usize end)
{
    const SolveJob* job = static_cast<const SolveJob*>(user);
    for (usize i = begin; i < end; ++i)
    {
        job->world->SolveOne(job->indices[i], job->dt);
    }
}

Status AvoidanceWorld::Solve(f32 dt)
{
    if (!(dt > 0.0f) || !(dt <= 1.0f))
    {
        return Status::InvalidParam;
    }
    Vector<u32> alive;
    for (u32 i = 0; i < agents_.Size(); ++i)
    {
        if (agents_[i].alive)
        {
            alive.Push(i);
        }
    }
    SolveJob job;
    job.world = this;
    job.indices = alive.Data();
    job.dt = dt;
    if (scheduler_ != nullptr && alive.Size() > 1)
    {
        jobs::ParallelForBlocking(*scheduler_, alive.Size(), 16, &SolveRange, &job);
    }
    else
    {
        SolveRange(&job, 0, alive.Size());
    }
    return Status::Ok;
}

Vec3 AvoidanceWorld::Velocity(u32 id) const
{
    if (id == 0 || id > agents_.Size() || !agents_[id - 1].alive)
    {
        return Vec3(0.0f, 0.0f, 0.0f);
    }
    return agents_[id - 1].result;
}

}  // namespace vse::nav
