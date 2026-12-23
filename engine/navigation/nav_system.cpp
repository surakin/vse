#include "containers/hash.h"
#include "navigation/nav_system.h"

#include "algorithm.h"
#include "cstr/mem_ops.h"
#include "ecs/query.h"
#include "ecs/transform.h"
#include "lang/scalar.h"
#include "lang/utility.h"
#include "spatial/components.h"
#include "spatial/spatial_world.h"

namespace vse::nav
{

namespace
{

bool NsBefore(const ecs::Entity& a, const ecs::Entity& b)
{
    return a.index != b.index ? a.index < b.index : a.generation < b.generation;
}

Vec3 NsNarrow(const Vec3d& p)
{
    return Vec3(static_cast<f32>(p.x), static_cast<f32>(p.y), static_cast<f32>(p.z));
}

f32 NsDist(const Vec3& a, const Vec3& b)
{
    const f32 dx = b.x - a.x;
    const f32 dy = b.y - a.y;
    const f32 dz = b.z - a.z;
    return Sqrt(dx * dx + dy * dy + dz * dz);
}

bool NsSame(const NavAgent& a, const NavAgent& b)
{
    return a.agent_type == b.agent_type && a.include_flags == b.include_flags && a.exclude_flags == b.exclude_flags &&
           a.radius == b.radius && a.max_speed == b.max_speed && a.max_accel == b.max_accel &&
           a.neighbor_dist == b.neighbor_dist && a.max_neighbors == b.max_neighbors &&
           a.time_horizon == b.time_horizon && a.settle_radius == b.settle_radius && a.settle_time == b.settle_time &&
           a.drive == b.drive;
}

bool NsSame(const NavObstacle& a, const NavObstacle& b)
{
    return a.shape == b.shape && a.radius == b.radius && a.height == b.height && a.half_extents.x == b.half_extents.x &&
           a.half_extents.y == b.half_extents.y && a.half_extents.z == b.half_extents.z;
}

bool NsSameShape(const NavLinkPoints& a, const NavLinkPoints& b)
{
    return a.start.x == b.start.x && a.start.y == b.start.y && a.start.z == b.start.z && a.end.x == b.end.x &&
           a.end.y == b.end.y && a.end.z == b.end.z && a.radius == b.radius && a.agent_type == b.agent_type &&
           a.area == b.area && a.two_way == b.two_way && a.user_id == b.user_id;
}

u64 NsMix(u64 h, u64 v)
{
    return Fnv1a64Builder(h).AddWord(v).Value();
}

u64 NsBits(f32 v)
{
    u32 bits = 0;
    MemCopy(&bits, &v, sizeof(bits));
    return bits;
}

template <class T> const T* NsFind(const Vector<T>& sorted, ecs::Entity e)
{
    u32 lo = 0;
    u32 hi = static_cast<u32>(sorted.Size());
    while (lo < hi)
    {
        const u32 mid = lo + (hi - lo) / 2;
        if (NsBefore(sorted[mid].entity, e))
        {
            lo = mid + 1;
        }
        else
        {
            hi = mid;
        }
    }
    return (lo < sorted.Size() && sorted[lo].entity == e) ? &sorted[lo] : nullptr;
}

template <class T, class Fn> Vector<ecs::Entity> NsEntitiesWith(ecs::World& world, Fn&& keep)
{
    Vector<ecs::Entity> list;
    world.Query<ecs::Read<T>>().ForEach(
        [&](ecs::Entity e, const T& value)
        {
            if (keep(value))
            {
                list.Push(e);
            }
        });
    Sort(Span<ecs::Entity>(list.Data(), list.Size()), NsBefore);
    return list;
}

}  // namespace

NavSystem::NavSystem(NavMesh* mesh, jobs::Scheduler* scheduler, const NavSystemConfig& config)
    : mesh_(mesh), config_(config), crowd_(mesh, scheduler, config.crowd)
{
    config_.fixed_step = !IsFinite(config_.fixed_step) ? 1.0f / 60.0f
                         : config_.fixed_step < 0.001f ? 0.001f
                                                       : (config_.fixed_step > 0.25f ? 0.25f : config_.fixed_step);
    if (config_.max_steps < 1)
    {
        config_.max_steps = 1;
    }
}

u32 NavSystem::AgentOf(ecs::Entity entity) const
{
    const Tracked* t = NsFind(agents_, entity);
    return t != nullptr ? t->id : 0;
}

bool NavSystem::GoalPoint(ecs::World& world, const NavGoal& goal, const Vec3& from, Vec3* out, Vec3* place) const
{
    if (goal.kind == NavGoalKind::Point)
    {
        *out = goal.point;
        *place = goal.point;
        return true;
    }
    if (goal.kind != NavGoalKind::Entity || keys_ == nullptr || goal.target.key.IsNull())
    {
        return false;
    }
    const ecs::Entity target = keys_->Find(goal.target.key);
    const ecs::LocalTransform* lt = target.IsValid() ? world.Get<ecs::LocalTransform>(target) : nullptr;
    if (lt == nullptr)
    {
        return false;
    }
    Vec3 at = NsNarrow(lt->position);
    *place = at;
    if (goal.stop_distance > 0.0f)
    {
        const f32 dx = from.x - at.x;
        const f32 dz = from.z - at.z;
        const f32 len = Sqrt(dx * dx + dz * dz);
        if (len > 1.0e-4f)
        {
            const f32 shift = goal.stop_distance < len ? goal.stop_distance : len;
            at = Vec3(at.x + dx / len * shift, at.y, at.z + dz / len * shift);
        }
    }
    *out = at;
    return true;
}

void NavSystem::SyncAgents(ecs::World& world)
{
    Vector<ecs::Entity> list = NsEntitiesWith<NavAgent>(world, [](const NavAgent&) { return true; });
    // Components the system keeps on the entities: structural, so before anything is read.
    for (u32 i = 0; i < list.Size(); ++i)
    {
        const ecs::Entity e = list[i];
        if (!world.Has<NavAgentState>(e))
        {
            world.Add<NavAgentState>(e, NavAgentState());
        }
        if (config_.spatial && !world.Has<spatial::SpatialBounds>(e))
        {
            const f32 r = world.Get<NavAgent>(e)->radius;
            spatial::SpatialBounds bounds;
            bounds.local = Aabb::FromMinMax(Vec3(-r, 0.0f, -r), Vec3(r, 1.8f, r));
            world.Add<spatial::SpatialBounds>(e, bounds);
            spatial::SpatialMembership member;
            member.sets = static_cast<u8>(1u << spatial::kGameplaySet);
            world.Add<spatial::SpatialMembership>(e, member);
        }
    }
    // Agents whose entity or component is gone leave first (both lists are in entity order), so a freed id can be
    // given again below without confusion.
    {
        u32 k = 0;
        for (u32 i = 0; i < agents_.Size(); ++i)
        {
            while (k < list.Size() && NsBefore(list[k], agents_[i].entity))
            {
                ++k;
            }
            if (!(k < list.Size() && list[k] == agents_[i].entity))
            {
                crowd_.RemoveAgent(agents_[i].id);
                agents_[i].id = 0;
            }
        }
    }
    Vector<Tracked> next;
    for (u32 i = 0; i < list.Size(); ++i)
    {
        const ecs::Entity e = list[i];
        const NavAgent params = *world.Get<NavAgent>(e);
        const ecs::LocalTransform* lt = world.Get<ecs::LocalTransform>(e);
        if (lt == nullptr || Validate(params) != Status::Ok)
        {
            const Tracked* gone = NsFind(agents_, e);
            if (gone != nullptr && gone->id != 0)
            {
                crowd_.RemoveAgent(gone->id);
            }
            ++rejected_;
            continue;
        }
        const Vec3 pos = NsNarrow(lt->position);
        Tracked t;
        const Tracked* old = NsFind(agents_, e);
        Vec3 at = pos;
        if (old != nullptr)
        {
            t = *old;
            CrowdAgentView view;
            bool replace = !NsSame(t.params, params);
            if (crowd_.Get(t.id, &view) == Status::Ok)
            {
                // An entity moved away from where the agent is (a teleport, a body that was pushed) takes it along.
                replace = replace || NsDist(view.position, pos) > config_.resync_distance;
            }
            else
            {
                replace = true;
            }
            if (replace)
            {
                crowd_.RemoveAgent(t.id);
                t.id = 0;
                t.has_goal = false;
                t.goal_failed = false;
                t.arrived = false;
                t.last = CrowdState::Idle;
            }
        }
        if (t.id == 0)
        {
            if (crowd_.AddAgent(ToCrowdParams(params), at, &t.id) != Status::Ok)
            {
                ++rejected_;
                continue;
            }
        }
        t.entity = e;
        t.params = params;
        // The goal.
        const NavGoal* g = world.Get<NavGoal>(e);
        Vec3 want;
        Vec3 target;
        const bool has = g != nullptr && g->kind != NavGoalKind::None && Validate(*g) == Status::Ok &&
                         GoalPoint(world, *g, pos, &want, &target);
        if (has)
        {
            t.stop = g->stop_distance;
            const f32 slack = g->kind == NavGoalKind::Entity ? config_.goal_move_distance : 0.0f;
            t.target = target;
            const bool known = t.has_goal || t.goal_failed;
            if (!known || NsDist(want, t.goal) > slack)
            {
                t.goal = want;
                if (crowd_.SetGoal(t.id, want) == Status::Ok)
                {
                    t.has_goal = true;
                    t.goal_failed = false;
                    t.arrived = false;
                    t.last = CrowdState::Waiting;
                }
                else
                {
                    // Tried once for this goal: the agent stands, and the next try waits for a different goal.
                    crowd_.ClearGoal(t.id);
                    t.has_goal = false;
                    t.goal_failed = true;
                    t.last = CrowdState::Idle;
                    NavEvent ev;
                    ev.kind = NavEventKind::PathFailed;
                    ev.entity = e;
                    events_.Push(ev);
                }
            }
        }
        else if (t.has_goal || t.goal_failed)
        {
            crowd_.ClearGoal(t.id);
            t.has_goal = false;
            t.goal_failed = false;
            t.arrived = false;
            t.last = CrowdState::Idle;
        }
        next.Push(t);
    }
    agents_ = Move(next);
}

void NavSystem::SyncObstacles(ecs::World& world)
{
    if (cache_ == nullptr)
    {
        return;
    }
    Vector<ecs::Entity> list = NsEntitiesWith<NavObstacle>(world, [](const NavObstacle&) { return true; });
    for (u32 i = 0; i < list.Size(); ++i)
    {
        const ecs::Entity e = list[i];
        if (config_.spatial && !world.Has<spatial::SpatialBounds>(e))
        {
            const NavObstacle& o = *world.Get<NavObstacle>(e);
            const bool cyl = o.shape == NavObstacleShape::Cylinder;
            const f32 rx = cyl ? o.radius : o.half_extents.x;
            const f32 rz = cyl ? o.radius : o.half_extents.z;
            const f32 h = cyl ? o.height : 2.0f * o.half_extents.y;
            spatial::SpatialBounds bounds;
            bounds.local = Aabb::FromMinMax(Vec3(-rx, cyl ? 0.0f : -0.5f * h, -rz), Vec3(rx, cyl ? h : 0.5f * h, rz));
            world.Add<spatial::SpatialBounds>(e, bounds);
            spatial::SpatialMembership member;
            member.sets = static_cast<u8>(1u << spatial::kGameplaySet);
            world.Add<spatial::SpatialMembership>(e, member);
        }
    }
    Vector<TrackedObstacle> next;
    for (u32 i = 0; i < list.Size(); ++i)
    {
        const ecs::Entity e = list[i];
        const NavObstacle shape = *world.Get<NavObstacle>(e);
        const ecs::LocalTransform* lt = world.Get<ecs::LocalTransform>(e);
        if (lt == nullptr || Validate(shape) != Status::Ok)
        {
            ++rejected_;
            continue;
        }
        // Where the box's own x axis points: its `half_extents.x` lies along it.
        Vec3 forward = lt->rotation.RotateVector(Vec3(1.0f, 0.0f, 0.0f));
        forward = Vec3(forward.x, 0.0f, forward.z);
        const f32 len = Sqrt(forward.x * forward.x + forward.z * forward.z);
        forward = len > 1.0e-4f ? Vec3(forward.x / len, 0.0f, forward.z / len) : Vec3(1.0f, 0.0f, 0.0f);
        TrackedObstacle t;
        const TrackedObstacle* old = NsFind(obstacles_, e);
        if (old != nullptr)
        {
            t = *old;
        }
        t.entity = e;
        const bool moved = old == nullptr || old->at.x != lt->position.x || old->at.y != lt->position.y ||
                           old->at.z != lt->position.z || old->forward.x != forward.x || old->forward.z != forward.z ||
                           !NsSame(old->shape, shape);
        const bool was_on = old != nullptr && old->id != 0;
        if (was_on && (moved || !shape.enabled))
        {
            cache_->RemoveObstacle(t.id);
            t.id = 0;
        }
        if (shape.enabled && t.id == 0 && (moved || !was_on))
        {
            const Vec3 c = NsNarrow(lt->position);
            Status st = Status::Ok;
            if (shape.shape == NavObstacleShape::Cylinder)
            {
                st = cache_->AddCylinder(c, shape.radius, c.y, c.y + shape.height, &t.id);
            }
            else
            {
                st = cache_->AddOrientedBox(c, shape.half_extents, forward, &t.id);
            }
            if (st != Status::Ok)
            {
                t.id = 0;
                ++rejected_;
            }
        }
        t.shape = shape;
        t.at = lt->position;
        t.forward = forward;
        next.Push(t);
    }
    for (u32 i = 0; i < obstacles_.Size(); ++i)
    {
        if (obstacles_[i].id != 0 && NsFind(next, obstacles_[i].entity) == nullptr)
        {
            cache_->RemoveObstacle(obstacles_[i].id);
        }
    }
    obstacles_ = Move(next);
}

void NavSystem::SyncLinks(ecs::World& world)
{
    Vector<ecs::Entity> list = NsEntitiesWith<NavLinkPoints>(world, [](const NavLinkPoints&) { return true; });
    Vector<TrackedLink> next;
    for (u32 i = 0; i < list.Size(); ++i)
    {
        const ecs::Entity e = list[i];
        const NavLinkPoints def = *world.Get<NavLinkPoints>(e);
        if (Validate(def) != Status::Ok || def.agent_type >= mesh_->AgentCount())
        {
            ++rejected_;
            continue;
        }
        TrackedLink t;
        const TrackedLink* old = NsFind(links_, e);
        if (old != nullptr)
        {
            t = *old;
            if (!NsSameShape(old->def, def))
            {
                mesh_->RemoveOffMeshLink(t.id);
                t.id = 0;
            }
        }
        t.entity = e;
        if (t.id == 0)
        {
            OffMeshLink l;
            l.start = def.start;
            l.end = def.end;
            l.radius = def.radius;
            l.two_way = def.two_way;
            l.area = def.area;
            l.flags = kFlagJump;
            l.user_id = def.user_id;
            const Status st = mesh_->AddOffMeshLink(def.agent_type, l, &t.id);
            if (st != Status::Ok)
            {
                t.id = 0;
                if (st != Status::NotFound)
                {
                    ++rejected_;
                }
                continue;  // an end not on the mesh yet is tried again next update
            }
            if (!def.enabled)
            {
                mesh_->SetOffMeshLinkEnabled(t.id, false);
            }
        }
        else if (old != nullptr && old->def.enabled != def.enabled)
        {
            mesh_->SetOffMeshLinkEnabled(t.id, def.enabled);
        }
        t.def = def;
        next.Push(t);
    }
    for (u32 i = 0; i < links_.Size(); ++i)
    {
        if (links_[i].id != 0 && NsFind(next, links_[i].entity) == nullptr)
        {
            mesh_->RemoveOffMeshLink(links_[i].id);
        }
    }
    links_ = Move(next);
}

void NavSystem::WriteBack(ecs::World& world)
{
    for (u32 i = 0; i < agents_.Size(); ++i)
    {
        Tracked& t = agents_[i];
        CrowdAgentView view;
        if (crowd_.Get(t.id, &view) != Status::Ok)
        {
            continue;
        }
        CrowdState s = view.state;
        if (t.has_goal && t.stop > 0.0f && !t.arrived && s == CrowdState::Moving &&
            NsDist(view.position, t.target) <= t.stop)
        {
            crowd_.ClearGoal(t.id);
            t.arrived = true;
            s = CrowdState::Arrived;
            t.last = CrowdState::Arrived;
            NavEvent ev;
            ev.kind = NavEventKind::Arrived;
            ev.entity = t.entity;
            events_.Push(ev);
        }
        else if (s != t.last && !t.arrived)
        {
            NavEvent ev;
            ev.entity = t.entity;
            bool tell = true;
            switch (s)
            {
            case CrowdState::Arrived: ev.kind = NavEventKind::Arrived; break;
            case CrowdState::Blocked: ev.kind = NavEventKind::Blocked; break;
            case CrowdState::Failed: ev.kind = NavEventKind::PathFailed; break;
            default: tell = false; break;
            }
            if (tell)
            {
                events_.Push(ev);
            }
            t.last = s;
        }
        else if (t.arrived)
        {
            s = CrowdState::Arrived;
        }
        if (NavAgentState* st = world.Get<NavAgentState>(t.entity))
        {
            st->state = s;
            st->velocity = view.velocity;
            st->desired_velocity = view.desired_velocity;
        }
        if (t.params.drive == NavDrive::Kinematic)
        {
            ecs::LocalTransform* lt = world.Get<ecs::LocalTransform>(t.entity);
            if (lt != nullptr && (lt->position.x != view.position.x || lt->position.y != view.position.y ||
                                  lt->position.z != view.position.z))
            {
                lt->position = Vec3d(view.position.x, view.position.y, view.position.z);
            }
        }
    }
}

u32 NavSystem::Update(ecs::World& world, f32 dt)
{
    events_.Clear();
    rejected_ = 0;
    if (!IsFinite(dt) || dt < 0.0f)
    {
        dt = 0.0f;
    }
    SyncAgents(world);
    SyncObstacles(world);
    SyncLinks(world);
    if (cache_ != nullptr)
    {
        cache_->Update();
    }
    accumulated_ += dt;
    u32 steps = 0;
    while (accumulated_ >= config_.fixed_step && steps < config_.max_steps)
    {
        crowd_.Update(config_.fixed_step);
        accumulated_ -= config_.fixed_step;
        ++steps;
    }
    if (accumulated_ >= config_.fixed_step)
    {
        accumulated_ = 0.0f;  // time beyond the step limit is dropped, not saved up
    }
    if (steps > 0)
    {
        WriteBack(world);
    }
    return steps;
}

u64 NavSystem::StateHash() const
{
    u64 h = 1469598103934665603ull;
    for (u32 i = 0; i < agents_.Size(); ++i)
    {
        CrowdAgentView view;
        if (crowd_.Get(agents_[i].id, &view) != Status::Ok)
        {
            continue;
        }
        h = NsMix(h, agents_[i].entity.ToU64());
        h = NsMix(h, static_cast<u64>(view.state));
        h = NsMix(h, NsBits(view.position.x));
        h = NsMix(h, NsBits(view.position.y));
        h = NsMix(h, NsBits(view.position.z));
        h = NsMix(h, NsBits(view.velocity.x));
        h = NsMix(h, NsBits(view.velocity.z));
    }
    return h;
}

}  // namespace vse::nav
