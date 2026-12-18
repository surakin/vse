#include "containers/hash.h"
#include "navigation/nav_crowd.h"

#include "containers/array.h"
#include "cstr/mem_ops.h"
#include "jobs/parallel_for.h"
#include "lang/scalar.h"
#include "navigation/nav_math.h"

namespace vse::nav
{

namespace
{

constexpr f32 kCrowdMaxStep = 0.25f;
constexpr u32 kCrowdMaxAdoptFailures = 5;

f32 CrLen(const Vec3& v)
{
    return Sqrt(v.x * v.x + v.z * v.z);
}

u64 CrMix(u64 h, u64 v)
{
    return Fnv1a64Builder(h).AddWord(v).Value();
}

u64 CrBits(f32 v)
{
    u32 bits = 0;
    MemCopy(&bits, &v, sizeof(bits));
    return bits;
}

// The k-th point of a hexagonal pattern around the origin: 0 is the centre, ring n holds 6n points. Only + - * / and
// Sqrt, so every machine gets the same goals.
Vec3 CrHexPoint(u32 k)
{
    if (k == 0)
    {
        return Vec3(0.0f, 0.0f, 0.0f);
    }
    const f32 h = Sqrt(3.0f) * 0.5f;
    const Array<Vec3, 6> c = {Vec3(1.0f, 0.0f, 0.0f),  Vec3(0.5f, 0.0f, h),   Vec3(-0.5f, 0.0f, h),
                              Vec3(-1.0f, 0.0f, 0.0f), Vec3(-0.5f, 0.0f, -h), Vec3(0.5f, 0.0f, -h)};
    u32 ring = 1;
    u32 rest = k - 1;
    while (rest >= 6 * ring)
    {
        rest -= 6 * ring;
        ++ring;
    }
    const u32 side = rest / ring;
    const u32 t = rest % ring;
    const f32 n = static_cast<f32>(ring);
    const Vec3& from = c[side];
    const Vec3& along = c[(side + 2) % 6];
    return Vec3(from.x * n + along.x * static_cast<f32>(t), 0.0f, from.z * n + along.z * static_cast<f32>(t));
}

}  // namespace

Status Validate(const CrowdConfig& config)
{
    if (config.max_agents < 1 || config.max_agents > kMaxCrowdAgents || config.query_nodes < 64 ||
        config.query_nodes > kMaxPoolNodes || config.chunk < 1 || config.lod_period < 1 || config.lod_period > 16 ||
        !(config.lod_range >= 0.0f) || !(config.lod_range < 1.0e9f))
    {
        return Status::InvalidParam;
    }
    return Status::Ok;
}

Status Validate(const CrowdAgentParams& params)
{
    if (Validate(params.follower) != Status::Ok || Validate(params.avoid) != Status::Ok ||
        params.filter.Validate() != Status::Ok || params.follower.manual_traverse || !(params.settle_radius >= 0.0f) ||
        !(params.settle_radius < 1.0e6f) || !(params.settle_time > 0.0f) || !(params.settle_time < 1.0e6f))
    {
        return Status::InvalidParam;
    }
    return Status::Ok;
}

namespace
{

CrowdConfig CrClamp(const CrowdConfig& in)
{
    CrowdConfig c = in;
    c.max_agents = c.max_agents < 1 ? 1 : (c.max_agents > kMaxCrowdAgents ? kMaxCrowdAgents : c.max_agents);
    c.query_nodes = c.query_nodes < 64 ? 64 : (c.query_nodes > kMaxPoolNodes ? kMaxPoolNodes : c.query_nodes);
    c.chunk = c.chunk < 1 ? 1 : c.chunk;
    c.lod_period = c.lod_period < 1 ? 1 : (c.lod_period > 16 ? 16 : c.lod_period);
    if (!(c.lod_range >= 0.0f) || !(c.lod_range < 1.0e9f))
    {
        c.lod_range = 40.0f;
    }
    return c;
}

}  // namespace

Crowd::Crowd(const NavMesh* mesh, jobs::Scheduler* scheduler, const CrowdConfig& config)
    : mesh_(mesh), scheduler_(scheduler), config_(CrClamp(config)), service_(mesh, scheduler, config_.path),
      avoid_(scheduler), main_query_(mesh, config_.query_nodes)
{
}

Crowd::Agent* Crowd::Find(u32 id)
{
    return id == 0 || id > agents_.Size() ? nullptr : agents_[id - 1].Get();
}

const Crowd::Agent* Crowd::Find(u32 id) const
{
    return id == 0 || id > agents_.Size() ? nullptr : agents_[id - 1].Get();
}

Status Crowd::AddAgent(const CrowdAgentParams& params, const Vec3& pos, u32* id)
{
    *id = 0;
    if (Validate(params) != Status::Ok || !IsFinitePoint(pos))
    {
        return Status::InvalidParam;
    }
    // The lowest freed slot is used again, so adding and removing agents never runs out of ids.
    usize slot = agents_.Size();
    for (usize i = 0; i < agents_.Size(); ++i)
    {
        if (agents_[i].Get() == nullptr)
        {
            slot = i;
            break;
        }
    }
    if (live_ >= config_.max_agents || slot >= kMaxAvoidAgents)
    {
        return Status::Budget;
    }
    UniquePtr<Agent> a = MakeUnique<Agent>(params.follower);
    a->params = params;
    const Status placed = a->follower.Place(main_query_, params.filter, pos);
    if (placed != Status::Ok)
    {
        return placed;
    }
    a->pos = a->follower.Position();
    const Status added = avoid_.Add(params.avoid, a->pos, &a->avoid_id);
    if (added != Status::Ok)
    {
        return added == Status::Budget ? Status::Budget : Status::InvalidParam;
    }
    a->alive = true;
    if (slot == agents_.Size())
    {
        agents_.Push(Move(a));
    }
    else
    {
        agents_[slot] = Move(a);
    }
    ++live_;
    *id = static_cast<u32>(slot + 1);
    return Status::Ok;
}

Status Crowd::RemoveAgent(u32 id)
{
    Agent* a = Find(id);
    if (a == nullptr)
    {
        return Status::NotFound;
    }
    if (a->ticket.IsValid())
    {
        service_.Cancel(a->ticket);  // a ticket already collected is simply not held any more
    }
    avoid_.Remove(a->avoid_id);
    agents_[id - 1].Reset();
    --live_;
    return Status::Ok;
}

Status Crowd::SetGoal(u32 id, const Vec3& goal)
{
    Agent* a = Find(id);
    if (a == nullptr)
    {
        return Status::NotFound;
    }
    if (!IsFinitePoint(goal))
    {
        return Status::InvalidParam;
    }
    PolyRef poly;
    Vec3 on;
    const Status st = main_query_.FindNearestPoly(goal, a->params.follower.snap_extents, a->params.filter, &poly, &on);
    if (st != Status::Ok)
    {
        return st == Status::NotFound ? Status::NotFound : Status::InvalidParam;
    }
    if (a->ticket.IsValid())
    {
        service_.Cancel(a->ticket);
        a->ticket = QueryTicket();
    }
    a->goal = on;
    a->goal_poly = poly;
    a->has_goal = true;
    a->direct = false;
    a->state = CrowdState::Waiting;
    a->slow = 0.0f;
    return Status::Ok;
}

Status Crowd::SetGroupGoal(Span<const u32> ids, const Vec3& center, f32 spacing)
{
    if (!IsFinitePoint(center) || !(spacing > 0.0f) || !(spacing < 1.0e6f))
    {
        return Status::InvalidParam;
    }
    Vector<u32> order;
    Vector<u8> seen;
    seen.Resize(agents_.Size());  // zeros
    for (const u32 id : ids)
    {
        if (Find(id) == nullptr)
        {
            return Status::NotFound;
        }
        if (seen[id - 1] != 0)
        {
            return Status::InvalidParam;
        }
        seen[id - 1] = 1;
        order.Push(id);
    }
    // The centre must be on the mesh for every agent (each has its own filter and extents) before any goal changes.
    for (const u32 id : order)
    {
        const Agent* a = Find(id);
        PolyRef poly;
        Vec3 on;
        const Status st = main_query_.FindNearestPoly(center, a->params.follower.snap_extents, a->params.filter, &poly,
                                                      &on);
        if (st != Status::Ok)
        {
            return st == Status::NotFound ? Status::NotFound : Status::InvalidParam;
        }
    }
    // The agent nearest the centre takes the centre: an insertion sort by distance, then id.
    for (usize i = 1; i < order.Size(); ++i)
    {
        const u32 key = order[i];
        const f32 kd = DistanceSquaredXZ(Find(key)->pos, center);
        usize at = i;
        while (at > 0)
        {
            const u32 prev = order[at - 1];
            const f32 pd = DistanceSquaredXZ(Find(prev)->pos, center);
            if (pd < kd || (pd == kd && prev < key))
            {
                break;
            }
            order[at] = prev;
            --at;
        }
        order[at] = key;
    }
    for (usize i = 0; i < order.Size(); ++i)
    {
        const Vec3 off = CrHexPoint(static_cast<u32>(i));
        const Vec3 goal(center.x + off.x * spacing, center.y, center.z + off.z * spacing);
        if (SetGoal(order[i], goal) == Status::NotFound)
        {
            const Status again = SetGoal(order[i], center);
            if (again != Status::Ok)
            {
                return again;
            }
        }
    }
    return Status::Ok;
}

Status Crowd::ClearGoal(u32 id)
{
    Agent* a = Find(id);
    if (a == nullptr)
    {
        return Status::NotFound;
    }
    if (a->ticket.IsValid())
    {
        service_.Cancel(a->ticket);
        a->ticket = QueryTicket();
    }
    a->has_goal = false;
    a->direct = false;
    a->state = CrowdState::Idle;
    a->slow = 0.0f;
    return Status::Ok;
}

Status Crowd::SetVelocityTarget(u32 id, const Vec3& velocity)
{
    Agent* a = Find(id);
    if (a == nullptr)
    {
        return Status::NotFound;
    }
    if (!IsFinitePoint(velocity))
    {
        return Status::InvalidParam;
    }
    if (a->ticket.IsValid())
    {
        service_.Cancel(a->ticket);
        a->ticket = QueryTicket();
    }
    a->has_goal = false;
    Vec3 v(velocity.x, 0.0f, velocity.z);
    const f32 len = CrLen(v);
    if (len <= 1.0e-6f)
    {
        a->direct = false;
        a->state = CrowdState::Idle;
        return Status::Ok;
    }
    const f32 top = a->params.avoid.max_speed < a->params.follower.max_speed ? a->params.avoid.max_speed
                                                                             : a->params.follower.max_speed;
    if (len > top)
    {
        v = v * (top / len);
    }
    a->direct_vel = v;
    a->direct = true;
    a->state = CrowdState::Moving;
    return Status::Ok;
}

void Crowd::SetFocus(const Vec3& focus)
{
    if (IsFinitePoint(focus))
    {
        focus_ = focus;
    }
}

Status Crowd::Get(u32 id, CrowdAgentView* out) const
{
    const Agent* a = Find(id);
    if (a == nullptr)
    {
        return Status::NotFound;
    }
    out->state = a->state;
    out->position = a->pos;
    out->velocity = a->vel;
    out->desired_velocity = a->solved;
    out->goal = a->has_goal ? a->goal : Vec3(0.0f, 0.0f, 0.0f);
    return Status::Ok;
}

u64 Crowd::StateHash() const
{
    u64 h = 1469598103934665603ull;
    for (usize i = 0; i < agents_.Size(); ++i)
    {
        const Agent* a = agents_[i].Get();
        if (a == nullptr)
        {
            continue;
        }
        h = CrMix(h, i + 1);
        h = CrMix(h, static_cast<u64>(a->state));
        h = CrMix(h, CrBits(a->pos.x));
        h = CrMix(h, CrBits(a->pos.y));
        h = CrMix(h, CrBits(a->pos.z));
        h = CrMix(h, CrBits(a->vel.x));
        h = CrMix(h, CrBits(a->vel.z));
        h = CrMix(h, CrBits(a->goal.x));
        h = CrMix(h, CrBits(a->goal.z));
    }
    return h;
}

void Crowd::CollectPaths()
{
    // Requests go out in id order, so the service numbers them the same way on every run.
    for (usize i = 0; i < agents_.Size(); ++i)
    {
        Agent* a = agents_[i].Get();
        if (a == nullptr || a->state != CrowdState::Waiting || a->ticket.IsValid())
        {
            continue;
        }
        if (!mesh_->IsValidPolyRef(a->follower.Corridor().FirstPoly()) &&
            a->follower.Place(main_query_, a->params.filter, a->pos) != Status::Ok)
        {
            a->state = CrowdState::Failed;  // the mesh under it is gone
            continue;
        }
        if (!mesh_->IsValidPolyRef(a->goal_poly))
        {
            // The goal's tile was replaced while the agent waited: snap the goal again, or nowhere to go.
            PolyRef poly;
            Vec3 on;
            if (main_query_.FindNearestPoly(a->goal, a->params.follower.snap_extents, a->params.filter, &poly, &on) !=
                Status::Ok)
            {
                a->state = CrowdState::Blocked;
                continue;
            }
            a->goal = on;
            a->goal_poly = poly;
        }
        const Status st = service_.Request(a->follower.Corridor().FirstPoly(), a->goal_poly, a->follower.Position(),
                                           a->goal, a->params.filter, 0, &a->ticket);
        if (st == Status::InvalidParam)
        {
            a->state = CrowdState::Failed;
        }
    }
    service_.Update(config_.path_budget);
    for (usize i = 0; i < agents_.Size(); ++i)
    {
        Agent* a = agents_[i].Get();
        if (a == nullptr || !a->ticket.IsValid())
        {
            continue;
        }
        PathResult result;
        const Status polled = service_.Poll(a->ticket, &result);
        if (polled == Status::InProgress)
        {
            continue;
        }
        a->ticket = QueryTicket();
        if (polled != Status::Ok)
        {
            continue;  // the ticket was lost: the agent asks again
        }
        if (result.status == Status::Stale)
        {
            continue;  // a tile changed twice under the search: ask again
        }
        if (result.path.Size() == 0)
        {
            // No polygon near an end of the route: nowhere to go (blocked), anything else is a failure.
            a->state = result.status == Status::NotFound ? CrowdState::Blocked : CrowdState::Failed;
            continue;
        }
        const Status adopted = a->follower.AdoptPath(main_query_, a->goal, a->goal_poly,
                                                     Span<const PolyRef>(result.path.Data(), result.path.Size()),
                                                     result.status);
        // An agent pushed out of the route's polygons while it waited asks again.
        a->partial = result.status != Status::Ok;
        if (adopted == Status::Ok)
        {
            a->state = CrowdState::Moving;
            a->adopt_failures = 0;
        }
        else
        {
            // Pushed out of the route's polygons while it waited: ask again, a few times.
            a->state = ++a->adopt_failures > kCrowdMaxAdoptFailures ? CrowdState::Failed : CrowdState::Waiting;
        }
        a->slow = 0.0f;
    }
}

struct Crowd::StageJob
{
    Crowd* self = nullptr;
    Vector<u32>* active = nullptr;
    usize chunk = 1;
};

void Crowd::PrepareOne(Agent* a, NavMeshQuery& query)
{
    a->wanted = Vec3(0.0f, 0.0f, 0.0f);
    if (a->direct)
    {
        a->wanted = a->direct_vel;
        return;
    }
    if (a->state != CrowdState::Moving || a->hold)
    {
        return;
    }
    const FollowState fs = a->follower.Prepare(query, a->params.filter, a->step_dt);
    if (fs == FollowState::Following)
    {
        a->wanted = a->follower.PreferredVelocity();
    }
}

void Crowd::AdvanceOne(Agent* a, NavMeshQuery& query)
{
    const Vec3 moved_by(a->solved.x * a->step_dt, 0.0f, a->solved.z * a->step_dt);
    if (!a->direct && a->state == CrowdState::Moving)
    {
        if (a->follower.State() == FollowState::Following)
        {
            a->follower.Advance(query, a->params.filter, a->step_dt, &a->solved);
        }
        return;
    }
    // Direct control, or an agent that stands (waiting, arrived, blocked) and is pushed by the others.
    if (CrLen(a->solved) > 0.01f || a->direct)
    {
        const Vec3 at = a->follower.Position();
        Status st = a->follower.Slide(query, a->params.filter, Vec3(at.x + moved_by.x, at.y, at.z + moved_by.z));
        if (st == Status::Stale)
        {
            // The tile under it was rebuilt: stand again where it is on the new mesh.
            st = a->follower.Place(query, a->params.filter, at);
        }
        if (st != Status::Ok)
        {
            a->state = CrowdState::Failed;
        }
    }
}

void Crowd::PrepareRange(void* user, usize begin, usize end)
{
    StageJob* job = static_cast<StageJob*>(user);
    NavMeshQuery& query = *job->self->queries_[begin / job->chunk];
    for (usize i = begin; i < end; ++i)
    {
        job->self->PrepareOne(job->self->agents_[(*job->active)[i]].Get(), query);
    }
}

void Crowd::AdvanceRange(void* user, usize begin, usize end)
{
    StageJob* job = static_cast<StageJob*>(user);
    NavMeshQuery& query = *job->self->queries_[begin / job->chunk];
    for (usize i = begin; i < end; ++i)
    {
        job->self->AdvanceOne(job->self->agents_[(*job->active)[i]].Get(), query);
    }
}

void Crowd::RunStage(Vector<u32>& active, jobs::ParallelForFn fn)
{
    StageJob job;
    job.self = this;
    job.active = &active;
    job.chunk = jobs::EffectiveChunkSize(active.Size(), config_.chunk);
    const usize chunks = active.Size() / job.chunk + (active.Size() % job.chunk != 0 ? 1 : 0);
    while (queries_.Size() < chunks)
    {
        queries_.Push(MakeUnique<NavMeshQuery>(mesh_, config_.query_nodes));
    }
    jobs::ParallelForBlocking(scheduler_, active.Size(), config_.chunk, fn, &job);
}

Status Crowd::Update(f32 dt)
{
    const f32 longest = config_.distance_lod ? dt * static_cast<f32>(config_.lod_period) : dt;
    if (!(dt > 0.0f) || !(longest <= kCrowdMaxStep))
    {
        return Status::InvalidParam;
    }
    ++tick_;
    CollectPaths();

    // Who moves in this update, and by how long a step.
    Vector<u32> active;
    const f32 range2 = config_.lod_range * config_.lod_range;
    for (usize i = 0; i < agents_.Size(); ++i)
    {
        Agent* a = agents_[i].Get();
        if (a == nullptr)
        {
            continue;
        }
        a->elapsed += dt;
        const bool near = !config_.distance_lod || DistanceSquaredXZ(a->pos, focus_) <= range2;
        a->stepping = near || (tick_ + i) % config_.lod_period == 0;
        if (a->stepping)
        {
            a->step_dt = a->elapsed < kCrowdMaxStep ? a->elapsed : kCrowdMaxStep;
            a->elapsed = 0.0f;
            active.Push(static_cast<u32>(i));
        }
    }

    // Agents whose route went stale (a tile under it was rebuilt) search again, a limited number per update, the ones
    // that have waited longest first; the others stand until their turn.
    Vector<u32> stale;
    held_ = 0;
    for (const u32 i : active)
    {
        Agent* a = agents_[i].Get();
        a->hold = false;
        if (a->direct || a->state != CrowdState::Moving)
        {
            a->stale_since = 0;
            continue;
        }
        if (a->follower.Corridor().IsValid(main_query_, a->params.filter, a->params.follower.check_ahead) != Status::Ok)
        {
            a->stale_since = a->stale_since == 0 ? tick_ : a->stale_since;
            stale.Push(i);
        }
        else
        {
            a->stale_since = 0;
        }
    }
    if (config_.replans_per_update > 0 && stale.Size() > config_.replans_per_update)
    {
        for (usize k = 1; k < stale.Size(); ++k)
        {
            const u32 key = stale[k];
            const u64 ks = agents_[key]->stale_since;
            usize at = k;
            while (at > 0 && agents_[stale[at - 1]]->stale_since > ks)
            {
                stale[at] = stale[at - 1];
                --at;
            }
            stale[at] = key;
        }
        for (usize k = config_.replans_per_update; k < stale.Size(); ++k)
        {
            agents_[stale[k]]->hold = true;
            ++held_;
        }
    }

    RunStage(active, &PrepareRange);

    // Every agent is in the avoidance world, the ones that stand as obstacles that give way too.
    for (usize i = 0; i < agents_.Size(); ++i)
    {
        Agent* a = agents_[i].Get();
        if (a == nullptr)
        {
            continue;
        }
        const Vec3 pref = a->stepping ? a->wanted : Vec3(0.0f, 0.0f, 0.0f);
        if (avoid_.SetState(a->avoid_id, a->pos, a->vel, pref) != Status::Ok)
        {
            a->state = CrowdState::Failed;
            continue;
        }
        const bool refresh = config_.wall_interval > 0 && (!a->walls_known || (tick_ + i) % config_.wall_interval == 0);
        if (a->stepping && refresh)
        {
            const Status st = avoid_.RefreshWalls(a->avoid_id, main_query_, a->params.filter);
            a->walls_known = a->walls_known || st == Status::Ok || st == Status::OutOfNodes;
        }
    }
    // The step was checked above, so the solve cannot refuse it; were it to, nobody would move this update.
    const bool solved = avoid_.Solve(dt) == Status::Ok;
    for (const u32 i : active)
    {
        Agent* a = agents_[i].Get();
        a->solved = solved ? avoid_.Velocity(a->avoid_id) : Vec3(0.0f, 0.0f, 0.0f);
    }

    RunStage(active, &AdvanceRange);
    FinishStep();
    return Status::Ok;
}

void Crowd::FinishStep()
{
    for (usize i = 0; i < agents_.Size(); ++i)
    {
        Agent* a = agents_[i].Get();
        if (a == nullptr || !a->stepping)
        {
            continue;
        }
        const Vec3 now = a->follower.Position();
        a->vel = a->step_dt > 0.0f ? Vec3((now.x - a->pos.x) / a->step_dt, 0.0f, (now.z - a->pos.z) / a->step_dt)
                                   : Vec3(0.0f, 0.0f, 0.0f);
        a->pos = now;
        if (!a->direct && a->state == CrowdState::Moving)
        {
            switch (a->follower.State())
            {
            case FollowState::Arrived: a->state = CrowdState::Arrived; break;
            case FollowState::Blocked:
                // Jammed among the agents that arrived before it, close to its goal, is as good as being there.
                a->state = a->has_goal && !a->partial &&
                                   Sqrt(DistanceSquaredXZ(a->pos, a->goal)) < 2.5f * a->params.settle_radius
                               ? CrowdState::Arrived
                               : CrowdState::Blocked;
                break;
            case FollowState::Failed: a->state = CrowdState::Failed; break;
            case FollowState::Idle:
            case FollowState::Following:
            case FollowState::Traversing: break;
            }
        }
        if (!a->has_goal)
        {
            continue;
        }
        const f32 to_goal = Sqrt(DistanceSquaredXZ(a->pos, a->goal));
        if (a->state == CrowdState::Moving)
        {
            // Crowded round its goal, an agent that has stopped close enough has arrived.
            if (to_goal < a->params.settle_radius && CrLen(a->vel) < 0.15f * a->params.follower.max_speed)
            {
                a->slow += a->step_dt;
                if (a->slow >= a->params.settle_time)
                {
                    a->state = CrowdState::Arrived;
                }
            }
            else
            {
                a->slow = 0.0f;
            }
        }
        else if (a->state == CrowdState::Arrived &&
                 to_goal > 2.0f * (a->params.settle_radius > a->params.follower.arrive_radius
                                       ? a->params.settle_radius
                                       : a->params.follower.arrive_radius) +
                               0.5f)
        {
            a->state = CrowdState::Waiting;  // pushed away from its goal: walk back
        }
    }
}

}  // namespace vse::nav
