#include "navigation/path_follow.h"

#include "lang/scalar.h"
#include "navigation/nav_math.h"

namespace vse::nav
{

namespace
{

f32 PfDistXZ(const Vec3& a, const Vec3& b)
{
    return Sqrt(DistanceSquaredXZ(a, b));
}

f32 PfDist3(const Vec3& a, const Vec3& b)
{
    const Vec3 d = a - b;
    return Sqrt(d.Dot(d));
}

// The index of `ref` in `v` from the end, or -1.
i32 PfLastIndex(const Vector<PolyRef>& v, PolyRef ref)
{
    for (usize i = v.Size(); i > 0; --i)
    {
        if (v[i - 1] == ref)
        {
            return static_cast<i32>(i - 1);
        }
    }
    return -1;
}

bool PfFinite(f32 v)
{
    return IsFinite(v);
}

}  // namespace

PathCorridor::PathCorridor(u32 max_polys)
    : max_polys_(max_polys < 2 ? 2u : max_polys), pos_(0.0f, 0.0f, 0.0f), target_(0.0f, 0.0f, 0.0f)
{
}

void PathCorridor::Truncate()
{
    while (path_.Size() > max_polys_)
    {
        path_.Pop();
        truncated_ = true;
    }
}

Status PathCorridor::Reset(PolyRef poly, const Vec3& pos)
{
    if (!poly.IsValid() || !IsFinitePoint(pos))
    {
        return Status::InvalidParam;
    }
    path_.Clear();
    path_.Push(poly);
    pos_ = pos;
    target_ = pos;
    truncated_ = false;
    return Status::Ok;
}

Status PathCorridor::SetPath(const Vec3& target, Span<const PolyRef> path)
{
    if (path.Size() == 0 || path_.Size() == 0 || path[0] != path_[0] || !IsFinitePoint(target))
    {
        return Status::InvalidParam;
    }
    path_.Clear();
    truncated_ = false;
    for (usize i = 0; i < path.Size(); ++i)
    {
        path_.Push(path[i]);
    }
    Truncate();
    target_ = target;
    return Status::Ok;
}

Status PathCorridor::MovePosition(NavMeshQuery& query, const Vec3& to, const Filter& filter)
{
    if (path_.Size() == 0 || !IsFinitePoint(to))
    {
        return Status::InvalidParam;
    }
    if (!query.Mesh().IsValidPolyRef(path_[0]))
    {
        return Status::Stale;
    }
    Vec3 result;
    scratch_.Clear();
    const Status st = query.MoveAlongSurface(path_[0], pos_, to, filter, &result, &scratch_);
    if (st != Status::Ok && st != Status::OutOfNodes)
    {
        return st;
    }
    // The furthest polygon of the corridor the walk went through; the agent's polygon is where the walk ended, and the
    // way back to the shared one comes before the rest of the corridor.
    i32 shared_path = -1;
    i32 shared_walk = -1;
    for (usize j = path_.Size(); j > 0 && shared_path < 0; --j)
    {
        const i32 at = PfLastIndex(scratch_, path_[j - 1]);
        if (at >= 0)
        {
            shared_path = static_cast<i32>(j - 1);
            shared_walk = at;
        }
    }
    if (shared_path < 0 || scratch_.Size() == 0)
    {
        return Status::InvalidParam;
    }
    scratch2_.Clear();
    for (usize k = scratch_.Size(); k > static_cast<usize>(shared_walk); --k)
    {
        scratch2_.Push(scratch_[k - 1]);
    }
    for (usize k = static_cast<usize>(shared_path) + 1; k < path_.Size(); ++k)
    {
        scratch2_.Push(path_[k]);
    }
    path_.Clear();
    for (usize k = 0; k < scratch2_.Size(); ++k)
    {
        path_.Push(scratch2_[k]);
    }
    Truncate();
    f32 y = 0.0f;
    if (query.PolyHeight(path_[0], result, &y) == Status::Ok)
    {
        result.y = y;
    }
    pos_ = result;
    return Status::Ok;
}

Status PathCorridor::MoveTarget(NavMeshQuery& query, const Vec3& target)
{
    if (path_.Size() == 0 || !IsFinitePoint(target))
    {
        return Status::InvalidParam;
    }
    Vec3 closest;
    const Status st = query.ClosestPointOnPoly(LastPoly(), target, &closest, nullptr);
    if (st != Status::Ok)
    {
        return st == Status::Stale ? Status::Stale : Status::InvalidParam;
    }
    target_ = closest;
    return Status::Ok;
}

Status PathCorridor::Relocate(PolyRef poly, const Vec3& pos)
{
    if (!IsFinitePoint(pos))
    {
        return Status::InvalidParam;
    }
    const i32 at = PfLastIndex(path_, poly);
    if (at < 0)
    {
        return Status::InvalidParam;
    }
    scratch2_.Clear();
    for (usize k = static_cast<usize>(at); k < path_.Size(); ++k)
    {
        scratch2_.Push(path_[k]);
    }
    path_.Clear();
    for (usize k = 0; k < scratch2_.Size(); ++k)
    {
        path_.Push(scratch2_[k]);
    }
    pos_ = pos;
    return Status::Ok;
}

Status PathCorridor::OptimizePathVisibility(NavMeshQuery& query, const Vec3& next, f32 range, const Filter& filter)
{
    if (path_.Size() == 0 || !IsFinitePoint(next) || !(range > 0.0f) || !PfFinite(range))
    {
        return Status::InvalidParam;
    }
    if (path_.Size() < 2)
    {
        return Status::Ok;
    }
    const f32 d = PfDistXZ(pos_, next);
    if (!(d > 1.0e-4f))
    {
        return Status::Ok;
    }
    const f32 f = range < d ? range / d : 1.0f;
    const Vec3 goal = pos_ + (next - pos_) * f;
    RaycastHit hit;
    scratch_.Clear();
    const Status st = query.Raycast(path_[0], pos_, goal, filter, &hit, &scratch_);
    if (st == Status::OutOfNodes)
    {
        return Status::Ok;
    }
    if (st != Status::Ok)
    {
        return st;
    }
    i32 j = -1;
    i32 at = -1;
    for (usize k = path_.Size(); k > 1 && j < 0; --k)
    {
        const i32 found = PfLastIndex(scratch_, path_[k - 1]);
        if (found >= 0)
        {
            j = static_cast<i32>(k - 1);
            at = found;
        }
    }
    if (j < 1 || at < 1)
    {
        return Status::Ok;
    }
    scratch2_.Clear();
    for (i32 k = 0; k < at; ++k)
    {
        scratch2_.Push(scratch_[static_cast<usize>(k)]);
    }
    for (usize k = static_cast<usize>(j); k < path_.Size(); ++k)
    {
        scratch2_.Push(path_[k]);
    }
    path_.Clear();
    for (usize k = 0; k < scratch2_.Size(); ++k)
    {
        path_.Push(scratch2_[k]);
    }
    Truncate();
    return Status::Ok;
}

Status PathCorridor::OptimizePathTopology(NavMeshQuery& query, const Filter& filter, u32 expansions)
{
    if (path_.Size() == 0 || expansions < 1)
    {
        return Status::InvalidParam;
    }
    if (path_.Size() < 3)
    {
        return Status::Ok;
    }
    const u32 saved = query.Budget();
    query.SetBudget(expansions);
    const Status st = query.FindPath(path_[0], LastPoly(), pos_, target_, filter, &scratch_, nullptr);
    query.SetBudget(saved);
    if (st == Status::Stale || st == Status::InvalidParam)
    {
        return st;
    }
    if (st == Status::Ok && scratch_.Size() > 0 && scratch_[0] == path_[0])
    {
        path_.Clear();
        for (usize k = 0; k < scratch_.Size(); ++k)
        {
            path_.Push(scratch_[k]);
        }
        Truncate();
    }
    return Status::Ok;
}

Status PathCorridor::IsValid(const NavMeshQuery& query, const Filter& filter, u32 ahead) const
{
    if (path_.Size() == 0 || ahead < 1)
    {
        return Status::InvalidParam;
    }
    const usize n = static_cast<usize>(ahead) < path_.Size() ? static_cast<usize>(ahead) : path_.Size();
    return query.IsPathValid(Span<const PolyRef>(path_.Data(), n), filter);
}

Status PathCorridor::FindCorners(const NavMeshQuery& query, const Filter& filter, u32 max_corners,
                                 Vector<StraightPoint>* out) const
{
    out->Clear();
    if (path_.Size() == 0 || max_corners < 1)
    {
        return Status::InvalidParam;
    }
    const Status st = query.FindStraightPath(pos_, target_, Path(), 0, out, &filter);
    if (st == Status::Ok && out->Size() > max_corners)
    {
        out->Resize(max_corners);
    }
    return st;
}

Status Validate(const FollowerConfig& c)
{
    const auto positive = [](f32 v) { return IsFinite(v) && v > 0.0f; };
    const auto not_negative = [](f32 v) { return IsFinite(v) && v >= 0.0f; };
    if (!positive(c.max_speed) || !positive(c.max_accel) || !positive(c.turn_rate) || !positive(c.look_ahead) ||
        !positive(c.stuck_time) || !positive(c.traverse_speed) || !positive(c.stuck_ratio) || c.stuck_ratio > 1.0f ||
        !not_negative(c.arrive_radius) || !not_negative(c.replan_distance) || !not_negative(c.optimize_range) ||
        !not_negative(c.snap_extents.x) || !not_negative(c.snap_extents.y) || !not_negative(c.snap_extents.z) ||
        c.check_ahead < 1 || c.topology_budget < 1)
    {
        return Status::InvalidParam;
    }
    return Status::Ok;
}

PathFollower::PathFollower(const FollowerConfig& config)
    : config_(Validate(config) == Status::Ok ? config : FollowerConfig()), corridor_(config_.corridor_polys),
      target_(0.0f, 0.0f, 0.0f), planned_target_(0.0f, 0.0f, 0.0f), trav_pos_(0.0f, 0.0f, 0.0f)
{
}

Status PathFollower::SetConfig(const FollowerConfig& config)
{
    if (Validate(config) != Status::Ok)
    {
        return Status::InvalidParam;
    }
    config_ = config;
    return Status::Ok;
}

Status PathFollower::Place(NavMeshQuery& query, const Filter& filter, const Vec3& pos)
{
    if (!IsFinitePoint(pos))
    {
        return Status::InvalidParam;
    }
    PolyRef poly;
    Vec3 on;
    const Status st = query.FindNearestPoly(pos, config_.snap_extents, filter, &poly, &on);
    if (st != Status::Ok)
    {
        return st == Status::NotFound ? Status::NotFound : Status::InvalidParam;
    }
    if (corridor_.Reset(poly, on) != Status::Ok)
    {
        return Status::InvalidParam;
    }
    state_ = FollowState::Idle;
    placed_ = true;
    speed_ = 0.0f;
    heading_ = Vec3(0.0f, 0.0f, 0.0f);
    stuck_ = 0.0f;
    return Status::Ok;
}

Status PathFollower::Plan(NavMeshQuery& query, const Filter& filter)
{
    Vec3 pos = corridor_.Position();
    if (!query.Mesh().IsValidPolyRef(corridor_.FirstPoly()))
    {
        PolyRef poly;
        Vec3 on;
        if (query.FindNearestPoly(pos, config_.snap_extents, filter, &poly, &on) != Status::Ok ||
            corridor_.Reset(poly, on) != Status::Ok)
        {
            return Status::NotFound;
        }
        pos = on;
    }
    if (!query.Mesh().IsValidPolyRef(target_poly_))
    {
        PolyRef poly;
        Vec3 on;
        if (query.FindNearestPoly(target_, config_.snap_extents, filter, &poly, &on) != Status::Ok)
        {
            return Status::NotFound;
        }
        target_poly_ = poly;
        target_ = on;
    }
    Vector<PolyRef> path;
    const Status st = query.FindPath(corridor_.FirstPoly(), target_poly_, pos, target_, filter, &path, nullptr);
    if (st != Status::Ok && st != Status::PartialPath && st != Status::OutOfNodes)
    {
        return st;
    }
    if (corridor_.SetPath(target_, Span<const PolyRef>(path.Data(), path.Size())) != Status::Ok)
    {
        return Status::InvalidParam;
    }
    partial_ = st != Status::Ok;
    planned_target_ = target_;
    return st;
}

Status PathFollower::SetTarget(NavMeshQuery& query, const Filter& filter, const Vec3& target)
{
    if (!placed_ || !IsFinitePoint(target))
    {
        return Status::InvalidParam;
    }
    PolyRef poly;
    Vec3 on;
    state_ = FollowState::Idle;
    Status st = query.FindNearestPoly(target, config_.snap_extents, filter, &poly, &on);
    if (st != Status::Ok)
    {
        return st == Status::NotFound ? Status::NotFound : Status::InvalidParam;
    }
    target_ = on;
    target_poly_ = poly;
    blocked_replans_ = 0;
    stuck_ = 0.0f;
    cut_replanned_ = false;
    st = Plan(query, filter);
    if (st != Status::Ok && st != Status::PartialPath && st != Status::OutOfNodes)
    {
        return st;
    }
    state_ = FollowState::Following;
    return st;
}

Status PathFollower::MoveTarget(NavMeshQuery& query, const Filter& filter, const Vec3& target)
{
    if (!placed_ || !IsFinitePoint(target))
    {
        return Status::InvalidParam;
    }
    if (state_ == FollowState::Idle || state_ == FollowState::Failed)
    {
        return SetTarget(query, filter, target);
    }
    PolyRef poly;
    Vec3 on;
    const Status found = query.FindNearestPoly(target, config_.snap_extents, filter, &poly, &on);
    if (found != Status::Ok)
    {
        return found == Status::NotFound ? Status::NotFound : Status::InvalidParam;
    }
    const bool far = PfDistXZ(on, planned_target_) > config_.replan_distance;
    if (far && (config_.replan_flags & kReplanTargetMoved) != 0 && state_ != FollowState::Traversing)
    {
        return SetTarget(query, filter, target);
    }
    const Status st = corridor_.MoveTarget(query, on);
    if (st != Status::Ok)
    {
        return st;
    }
    target_ = on;
    target_poly_ = poly;
    partial_ = partial_ && poly != corridor_.LastPoly();
    if (state_ == FollowState::Arrived || state_ == FollowState::Blocked)
    {
        state_ = FollowState::Following;
        stuck_ = 0.0f;
    }
    return Status::Ok;
}

Status PathFollower::AdoptPath(const NavMeshQuery& query, const Vec3& target, PolyRef target_poly,
                               Span<const PolyRef> path, Status status)
{
    if (!placed_ || !IsFinitePoint(target) || path.Size() == 0 ||
        (status != Status::Ok && status != Status::PartialPath && status != Status::OutOfNodes))
    {
        return Status::InvalidParam;
    }
    const PolyRef here = corridor_.FirstPoly();
    usize from = path.Size();
    for (usize i = 0; i < path.Size(); ++i)
    {
        if (path[i] == here)
        {
            from = i;
            break;
        }
    }
    if (from == path.Size() || !query.Mesh().IsValidPolyRef(here))
    {
        return Status::InvalidParam;
    }
    if (corridor_.SetPath(target, Span<const PolyRef>(path.Data() + from, path.Size() - from)) != Status::Ok)
    {
        state_ = FollowState::Idle;
        return Status::InvalidParam;
    }
    target_ = target;
    target_poly_ = target_poly;
    planned_target_ = target;
    partial_ = status != Status::Ok;
    blocked_replans_ = 0;
    stuck_ = 0.0f;
    cut_replanned_ = false;
    state_ = FollowState::Following;
    return Status::Ok;
}

Status PathFollower::Slide(NavMeshQuery& query, const Filter& filter, const Vec3& to)
{
    if (!placed_ || !IsFinitePoint(to))
    {
        return Status::InvalidParam;
    }
    const Status st = corridor_.MovePosition(query, to, filter);
    return st == Status::OutOfNodes ? Status::Ok : st;
}

Status PathFollower::CompleteTraversal(const NavMeshQuery& query)
{
    if (state_ != FollowState::Traversing || !config_.manual_traverse)
    {
        return Status::InvalidParam;
    }
    if (!query.Mesh().IsValidPolyRef(trav_end_poly_))
    {
        return Status::Stale;
    }
    if (corridor_.Relocate(trav_end_poly_, traversal_.end) != Status::Ok)
    {
        state_ = FollowState::Failed;
        return Status::InvalidParam;
    }
    state_ = FollowState::Following;
    heading_ = Vec3(0.0f, 0.0f, 0.0f);
    speed_ = 0.0f;
    return Status::Ok;
}

FollowState PathFollower::Update(NavMeshQuery& query, const Filter& filter, f32 dt)
{
    Prepare(query, filter, dt);
    return Advance(query, filter, dt, nullptr);
}

FollowState PathFollower::Prepare(NavMeshQuery& query, const Filter& filter, f32 dt)
{
    ready_ = false;
    if (!(dt > 0.0f) || !(dt <= 0.25f))
    {
        return state_;
    }
    if (state_ == FollowState::Traversing)
    {
        if (config_.manual_traverse)
        {
            return state_;
        }
        trav_elapsed_ += dt;
        const f32 t = trav_elapsed_ >= trav_duration_ ? 1.0f : trav_elapsed_ / trav_duration_;
        traversal_.progress = t;
        trav_pos_ = traversal_.start + (traversal_.end - traversal_.start) * t;
        if (t >= 1.0f)
        {
            if (!query.Mesh().IsValidPolyRef(trav_end_poly_) ||
                corridor_.Relocate(trav_end_poly_, traversal_.end) != Status::Ok)
            {
                state_ = FollowState::Failed;
                return state_;
            }
            state_ = FollowState::Following;
            heading_ = Vec3(0.0f, 0.0f, 0.0f);
            speed_ = 0.0f;
        }
        return state_;
    }
    if (state_ != FollowState::Following)
    {
        return state_;
    }
    ++updates_;
    // A bounded search may shorten the corridor; a stale polygon shows in the check below.
    const bool optimise = config_.topology_interval > 0 && updates_ % config_.topology_interval == 0;
    const Status topology = optimise ? corridor_.OptimizePathTopology(query, filter, config_.topology_budget)
                                     : Status::Ok;
    // The corridor must still be walkable.
    if (topology != Status::Ok || corridor_.IsValid(query, filter, config_.check_ahead) != Status::Ok)
    {
        const Status st = (config_.replan_flags & kReplanInvalid) != 0 ? Plan(query, filter) : Status::InvalidParam;
        if (st != Status::Ok && st != Status::PartialPath && st != Status::OutOfNodes)
        {
            state_ = FollowState::Failed;
            speed_ = 0.0f;
            return state_;
        }
    }
    if (corridor_.FindCorners(query, filter, 4, &corners_) != Status::Ok || corners_.Size() == 0)
    {
        state_ = FollowState::Failed;
        speed_ = 0.0f;
        return state_;
    }
    if (config_.optimize_range > 0.0f && corners_.Size() > 1 && (corners_[1].flags & kStraightOffMesh) == 0)
    {
        if (corridor_.OptimizePathVisibility(query, corners_[1].pos, config_.optimize_range, filter) == Status::Stale)
        {
            state_ = FollowState::Failed;  // a polygon went away between the check and the look
            speed_ = 0.0f;
            return state_;
        }
    }
    const Vec3 pos = corridor_.Position();
    const bool at_end = (corners_[corners_.Size() - 1].flags & kStraightEnd) != 0;
    f32 remaining = 0.0f;
    for (usize i = 0; i + 1 < corners_.Size(); ++i)
    {
        remaining += PfDist3(corners_[i].pos, corners_[i + 1].pos);
    }
    if (at_end && remaining <= config_.arrive_radius && corridor_.Truncated())
    {
        // The corridor was cut short of the target: this is the end of the part that fits, not of the route. A second
        // cut at the same place means the corridor is too short to make headway (polygons that meet at one point).
        if (cut_replanned_ && PfDist3(cut_pos_, pos) < 1.0e-3f)
        {
            state_ = FollowState::Blocked;
            speed_ = 0.0f;
            return state_;
        }
        cut_replanned_ = true;
        cut_pos_ = pos;
        const Status st = Plan(query, filter);
        if (st != Status::Ok && st != Status::PartialPath && st != Status::OutOfNodes)
        {
            state_ = FollowState::Failed;
            speed_ = 0.0f;
        }
        return state_;
    }
    if (corners_.Size() < 2 || (at_end && remaining <= config_.arrive_radius))
    {
        state_ = partial_ ? FollowState::Blocked : FollowState::Arrived;
        speed_ = 0.0f;
        return state_;
    }
    const StraightPoint& t0 = corners_[1];
    // An off-mesh link: walk up to its start, then cross. Standing on its start, the link is the first corner.
    const bool at_link = (corners_[0].flags & kStraightOffMesh) != 0;
    if (at_link || (t0.flags & kStraightOffMesh) != 0)
    {
        const StraightPoint& link = at_link ? corners_[0] : t0;
        const usize land_at = at_link ? 1 : 2;
        const f32 reach = config_.arrive_radius > 0.2f ? config_.arrive_radius : 0.2f;
        if (PfDist3(pos, link.pos) <= reach)
        {
            if (corners_.Size() <= land_at)
            {
                state_ = FollowState::Failed;
                return state_;
            }
            // The landing is the corridor's next polygon: the link joins the first one to it.
            if (corridor_.Path().Size() < 2)
            {
                state_ = FollowState::Failed;
                return state_;
            }
            const PolyRef land = corridor_.Path()[1];
            traversal_.user_id = link.user_id;
            traversal_.start = pos;
            traversal_.end = corners_[land_at].pos;
            traversal_.progress = 0.0f;
            trav_end_poly_ = land;
            trav_pos_ = pos;
            trav_elapsed_ = 0.0f;
            const f32 length = PfDist3(traversal_.start, traversal_.end);
            trav_duration_ = length / config_.traverse_speed;
            if (!(trav_duration_ > 1.0e-3f))
            {
                trav_duration_ = 1.0e-3f;
            }
            speed_ = 0.0f;
            state_ = FollowState::Traversing;
            return state_;
        }
    }
    // Steering: toward the next corner, bending toward the one after it when close.
    Vec3 aim = t0.pos;
    const f32 d0 = PfDistXZ(pos, t0.pos);
    if ((t0.flags & (kStraightOffMesh | kStraightEnd)) == 0 && corners_.Size() > 2 && d0 < config_.look_ahead)
    {
        const f32 f = 0.5f * (1.0f - d0 / config_.look_ahead);
        aim = t0.pos + (corners_[2].pos - t0.pos) * f;
    }
    f32 dx = aim.x - pos.x;
    f32 dz = aim.z - pos.z;
    const f32 dl = Sqrt(dx * dx + dz * dz);
    Vec3 dir = heading_;
    if (dl > 1.0e-6f)
    {
        dir = Vec3(dx / dl, 0.0f, dz / dl);
    }
    // Speed: up to the maximum, braking so it can stop at the end.
    f32 wanted = config_.max_speed;
    if (at_end)
    {
        const f32 brake = Sqrt(2.0f * config_.max_accel * remaining);
        wanted = brake < wanted ? brake : wanted;
    }
    const f32 dv = config_.max_accel * dt;
    const f32 delta = wanted - speed_;
    speed_ += delta > dv ? dv : (delta < -dv ? -dv : delta);
    // Heading: turn toward the aim by a limited chord.
    if (heading_.x == 0.0f && heading_.z == 0.0f)
    {
        heading_ = dir;
    }
    else
    {
        Vec3 diff = dir - heading_;
        const f32 len = Sqrt(diff.x * diff.x + diff.z * diff.z);
        const f32 limit = config_.turn_rate * dt;
        if (len > limit)
        {
            diff = diff * (limit / len);
        }
        Vec3 h = heading_ + diff;
        const f32 hl = Sqrt(h.x * h.x + h.z * h.z);
        heading_ = hl > 1.0e-6f ? Vec3(h.x / hl, 0.0f, h.z / hl) : dir;
    }
    at_end_ = at_end;
    remaining_ = remaining;
    ready_ = true;
    return state_;
}

FollowState PathFollower::Advance(NavMeshQuery& query, const Filter& filter, f32 dt, const Vec3* velocity)
{
    if (!ready_ || state_ != FollowState::Following)
    {
        ready_ = false;
        return state_;
    }
    ready_ = false;
    const Vec3 pos = corridor_.Position();
    const bool at_end = at_end_;
    const f32 remaining = remaining_;
    const StraightPoint& t0 = corners_[1];
    f32 step = speed_ * dt;
    Vec3 to;
    bool last_step = false;
    const f32 to_link = (t0.flags & kStraightOffMesh) != 0 ? PfDist3(pos, t0.pos) : -1.0f;
    if (to_link >= 0.0f && step >= to_link)
    {
        to = t0.pos;  // never step over the start of a link
        step = to_link;
    }
    else if (at_end && step >= remaining)
    {
        to = corners_[corners_.Size() - 1].pos;
        step = remaining;
        last_step = true;
    }
    else
    {
        to = Vec3(pos.x + heading_.x * step, pos.y, pos.z + heading_.z * step);
    }
    if (velocity != nullptr)
    {
        // The host chose the velocity (avoidance): move by it, but still never over the start of a link or the end of
        // the path. `step` stays the intended one, so a crowd that holds the agent back counts as little headway.
        const f32 vx = velocity->x * dt;
        const f32 vz = velocity->z * dt;
        const f32 vlen = Sqrt(vx * vx + vz * vz);
        last_step = false;
        to = Vec3(pos.x + vx, pos.y, pos.z + vz);
        if (to_link >= 0.0f && vlen >= to_link && vlen > 0.0f &&
            (vx * (t0.pos.x - pos.x) + vz * (t0.pos.z - pos.z)) > 0.0f)
        {
            to = t0.pos;
        }
        else if (at_end && vlen >= remaining && vlen > 0.0f)
        {
            const Vec3& end = corners_[corners_.Size() - 1].pos;
            if ((vx * (end.x - pos.x) + vz * (end.z - pos.z)) > 0.0f)
            {
                to = end;
                last_step = true;
            }
        }
    }
    const Status moved_st = corridor_.MovePosition(query, to, filter);
    if (moved_st != Status::Ok && moved_st != Status::OutOfNodes)
    {
        state_ = FollowState::Failed;
        speed_ = 0.0f;
        return state_;
    }
    const f32 moved = PfDistXZ(pos, corridor_.Position());
    if (last_step && PfDistXZ(corridor_.Position(), to) <= config_.arrive_radius + 1.0e-4f)
    {
        state_ = partial_ ? FollowState::Blocked : FollowState::Arrived;
        speed_ = 0.0f;
        return state_;
    }
    if (step > 1.0e-5f && moved < step * config_.stuck_ratio)
    {
        stuck_ += dt;
    }
    else
    {
        stuck_ = 0.0f;
    }
    if (stuck_ >= config_.stuck_time)
    {
        stuck_ = 0.0f;
        if ((config_.replan_flags & kReplanBlocked) != 0 && blocked_replans_ == 0)
        {
            ++blocked_replans_;
            const Status st = Plan(query, filter);
            if (st != Status::Ok && st != Status::PartialPath && st != Status::OutOfNodes)
            {
                state_ = FollowState::Failed;
                speed_ = 0.0f;
            }
        }
        else
        {
            state_ = FollowState::Blocked;
            speed_ = 0.0f;
        }
    }
    return state_;
}

}  // namespace vse::nav
