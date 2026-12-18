#include "engine_c/nav_api.h"

#include "asset/blob.h"
#include "containers/shared_bytes.h"
#include "ecs/transform.h"
#include "engine_c/engine_internal.h"
#include "engine_c/handles.h"
#include "engine_c/runtime.h"
#include "lang/utility.h"
#include "lang/scalar.h"
#include "navigation/nav_blob.h"
#include "navigation/nav_components.h"
#include "navigation/nav_query.h"
#include "sync/mutex.h"

namespace vse::engine_c
{

namespace
{

constexpr usize kMaxBlobBytes = usize{256} << 20;
constexpr f32 kPointLimit = 1.0e6f;
constexpr u32 kMaxPathPoints = 4096;

// Resolves the world, and the entity when `with_entity`, under the world mutex.
template <class Fn> engine_status WithNav(engine_handle world, bool with_entity, u64 key, Fn&& fn)
{
    Runtime* runtime = CurrentRuntime();
    if (runtime == nullptr)
    {
        return Fail(world.value == 0 ? ENGINE_ERROR_INVALID_ARGUMENT : ENGINE_ERROR_STALE_HANDLE, "no engine exists");
    }
    LockGuard<Mutex> lock(runtime->world_mutex);
    engine_status status = ENGINE_OK;
    WorldObject* object = FindWorld(*runtime, world, &status);
    if (object == nullptr)
    {
        return status;
    }
    ecs::Entity entity;
    if (with_entity)
    {
        if (key == 0)
        {
            return Fail(ENGINE_ERROR_INVALID_ARGUMENT, "the entity key is zero");
        }
        entity = ecs::Entity::FromU64(key);
        if (!object->world.Exists(entity))
        {
            return Fail(ENGINE_ERROR_STALE_HANDLE, "the entity was destroyed");
        }
    }
    return fn(*object, entity);
}

bool PointOk(const float* p)
{
    for (u32 i = 0; i < 3; ++i)
    {
        if (!IsFinite(p[i]) || p[i] > kPointLimit || p[i] < -kPointLimit)
        {
            return false;
        }
    }
    return true;
}

engine_status FromNav(nav::Status status, const char* what)
{
    switch (status)
    {
    case nav::Status::Ok: return ENGINE_OK;
    case nav::Status::Unsupported: return Fail(ENGINE_ERROR_UNSUPPORTED, what);
    case nav::Status::Corrupt: return Fail(ENGINE_ERROR_CORRUPT, what);
    case nav::Status::Budget: return Fail(ENGINE_ERROR_LIMIT_EXCEEDED, what);
    case nav::Status::NotFound: return Fail(ENGINE_ERROR_NOT_FOUND, what);
    default: return Fail(ENGINE_ERROR_INVALID_ARGUMENT, what);
    }
}

// Reads a query's filter and its two points; returns the failure, or OK.
engine_status ReadQuery(const nav::NavMesh& mesh, const engine_nav_query* query, nav::Filter* filter,
                        bool needs_end = true)
{
    if (query == nullptr)
    {
        return Fail(ENGINE_ERROR_INVALID_ARGUMENT, "`query` is NULL");
    }
    if (StructSizeOf(query) < sizeof(engine_nav_query))
    {
        return Fail(ENGINE_ERROR_STRUCT_SIZE, "engine_nav_query.struct_size is smaller than the struct");
    }
    if (query->agent_type >= mesh.AgentCount() || query->include_flags > 0xFFFFu || query->exclude_flags > 0xFFFFu ||
        !PointOk(query->start) || (needs_end && !PointOk(query->end)))
    {
        return Fail(ENGINE_ERROR_INVALID_ARGUMENT,
                    "an agent type the mesh lacks, flags above 16 bits, or a point not finite or beyond 1e6 metres");
    }
    filter->agent_type = static_cast<u8>(query->agent_type);
    if (query->include_flags != 0)
    {
        filter->include_flags = static_cast<u16>(query->include_flags);
    }
    filter->exclude_flags = static_cast<u16>(query->exclude_flags);
    return ENGINE_OK;
}

Vec3 ToVec(const float* p)
{
    return Vec3(p[0], p[1], p[2]);
}

bool Nearest(const nav::NavMesh& mesh, const Vec3& at, const Vec3& extents, const nav::Filter& filter,
             nav::PolyRef* poly, Vec3* point)
{
    return mesh.FindNearestPoly(at, extents, filter, poly, point) == nav::Status::Ok;
}

const char* kNoMesh = "no navigation mesh is loaded in the world";

}  // namespace

void NavTickWorld(WorldObject& object, f64 dt)
{
    NavWorld* nav = object.nav.Get();
    if (nav == nullptr || nav->system.Get() == nullptr)
    {
        return;
    }
    nav->system->Update(object.world, static_cast<f32>(dt));
    const Span<const nav::NavEvent> events = nav->system->Events();
    for (usize i = 0; i < events.Size() && nav->events.Size() < kNavMaxEvents; ++i)
    {
        nav->events.Push(events[i]);
    }
    nav->system->ClearEvents();
}

engine_status NavLoadFn(engine_handle world, const void* blob, size_t size)
{
    if (blob == nullptr || size == 0)
    {
        return Fail(ENGINE_ERROR_INVALID_ARGUMENT, "the blob is NULL or empty");
    }
    if (size > kMaxBlobBytes)
    {
        return Fail(ENGINE_ERROR_TOO_LARGE, "the blob is larger than 256 MiB");
    }
    // The copy, the checks and the mesh are made before the world's lock is taken: only the swap is under it.
    const SharedBytesPtr bytes = CopyShared(ByteSpan(static_cast<const byte*>(blob), size));
    asset::TypeRegistry types;
    nav::NavBlobView view;
    nav::Status status = view.Open(bytes, types);
    if (status != nav::Status::Ok)
    {
        return FromNav(status, "the blob is not a navigation blob this engine can read");
    }
    UniquePtr<NavWorld> made = MakeUnique<NavWorld>();
    status = made->mesh.LoadBlob(view);
    if (status != nav::Status::Ok)
    {
        return FromNav(status, "the mesh could not be made from the blob");
    }
    nav::NavSystemConfig config;
    config.spatial = false;  // the C API's agents carry no spatial components
    made->system = MakeUnique<nav::NavSystem>(&made->mesh, nullptr, config);
    return WithNav(world, false, 0,
                   [&](WorldObject& object, ecs::Entity)
                   {
                       object.nav = Move(made);
                       return ENGINE_OK;
                   });
}

engine_status NavUnloadFn(engine_handle world)
{
    return WithNav(world, false, 0,
                   [&](WorldObject& object, ecs::Entity)
                   {
                       if (object.nav.Get() == nullptr)
                       {
                           return Fail(ENGINE_ERROR_NOT_FOUND, kNoMesh);
                       }
                       object.nav = nullptr;
                       return ENGINE_OK;
                   });
}

engine_status NavFindPathFn(engine_handle world, const engine_nav_query* query, float* out_points, u32 capacity,
                            u32* out_count, int* out_partial)
{
    if (out_count == nullptr || (out_points == nullptr && capacity != 0))
    {
        return Fail(ENGINE_ERROR_INVALID_ARGUMENT, "`out_count` is NULL, or `out_points` is NULL with a capacity");
    }
    *out_count = 0;
    if (out_partial != nullptr)
    {
        *out_partial = 0;
    }
    return WithNav(
        world, false, 0,
        [&](WorldObject& object, ecs::Entity)
        {
            const NavWorld* nav = object.nav.Get();
            if (nav == nullptr)
            {
                return Fail(ENGINE_ERROR_NOT_FOUND, kNoMesh);
            }
            nav::Filter filter;
            const engine_status read = ReadQuery(nav->mesh, query, &filter);
            if (read != ENGINE_OK)
            {
                return read;
            }
            nav::PolyRef start_poly;
            nav::PolyRef end_poly;
            Vec3 start;
            Vec3 end;
            const Vec3 reach(2.0f, 4.0f, 2.0f);
            if (!Nearest(nav->mesh, ToVec(query->start), reach, filter, &start_poly, &start) ||
                !Nearest(nav->mesh, ToVec(query->end), reach, filter, &end_poly, &end))
            {
                return Fail(ENGINE_ERROR_NOT_FOUND, "no walkable polygon near an end of the route");
            }
            nav::NavMeshQuery search(&nav->mesh, 2048);
            search.SetBudget(2048);
            Vector<nav::PolyRef> corridor;
            f32 cost = 0.0f;
            const nav::Status st = search.FindPath(start_poly, end_poly, start, end, filter, &corridor, &cost);
            if (corridor.Size() == 0 ||
                (st != nav::Status::Ok && st != nav::Status::PartialPath && st != nav::Status::OutOfNodes))
            {
                return Fail(ENGINE_ERROR_NOT_FOUND, "no route");
            }
            Vector<nav::StraightPoint> points;
            if (search.FindStraightPath(start, end, Span<const nav::PolyRef>(corridor.Data(), corridor.Size()), 0,
                                        &points, &filter) != nav::Status::Ok)
            {
                return Fail(ENGINE_ERROR_NOT_FOUND, "no route");
            }
            const bool cut = points.Size() > kMaxPathPoints;
            *out_count = cut ? kMaxPathPoints : static_cast<u32>(points.Size());
            if (out_partial != nullptr)
            {
                *out_partial = (st != nav::Status::Ok || cut) ? 1 : 0;
            }
            const u32 written = *out_count < capacity ? *out_count : capacity;
            for (u32 i = 0; i < written; ++i)
            {
                out_points[i * 3 + 0] = points[i].pos.x;
                out_points[i * 3 + 1] = points[i].pos.y;
                out_points[i * 3 + 2] = points[i].pos.z;
            }
            if (written < *out_count && out_points != nullptr)
            {
                return Fail(ENGINE_ERROR_TOO_LARGE, "`capacity` is smaller than the number of corners");
            }
            return ENGINE_OK;
        });
}

engine_status NavNearestPointFn(engine_handle world, const engine_nav_query* query, const float* half_extents,
                                float* out_point, int* out_found)
{
    if (half_extents == nullptr || out_point == nullptr || out_found == nullptr)
    {
        return Fail(ENGINE_ERROR_INVALID_ARGUMENT, "an argument is NULL");
    }
    *out_found = 0;
    for (u32 i = 0; i < 3; ++i)
    {
        if (!(IsFinite(half_extents[i]) && half_extents[i] >= 0.0f && half_extents[i] <= 100.0f))
        {
            return Fail(ENGINE_ERROR_INVALID_ARGUMENT, "a half extent is not from 0 to 100 metres");
        }
    }
    return WithNav(world, false, 0,
                   [&](WorldObject& object, ecs::Entity)
                   {
                       const NavWorld* nav = object.nav.Get();
                       if (nav == nullptr)
                       {
                           return Fail(ENGINE_ERROR_NOT_FOUND, kNoMesh);
                       }
                       nav::Filter filter;
                       const engine_status read = ReadQuery(nav->mesh, query, &filter, false);
                       if (read != ENGINE_OK)
                       {
                           return read;
                       }
                       nav::PolyRef poly;
                       Vec3 found;
                       if (Nearest(nav->mesh, ToVec(query->start), ToVec(half_extents), filter, &poly, &found))
                       {
                           out_point[0] = found.x;
                           out_point[1] = found.y;
                           out_point[2] = found.z;
                           *out_found = 1;
                       }
                       return ENGINE_OK;
                   });
}

engine_status NavRaycastFn(engine_handle world, const engine_nav_query* query, float* out_point, float* out_fraction,
                           int* out_hit)
{
    if (out_point == nullptr || out_fraction == nullptr || out_hit == nullptr)
    {
        return Fail(ENGINE_ERROR_INVALID_ARGUMENT, "an argument is NULL");
    }
    *out_hit = 0;
    return WithNav(world, false, 0,
                   [&](WorldObject& object, ecs::Entity)
                   {
                       const NavWorld* nav = object.nav.Get();
                       if (nav == nullptr)
                       {
                           return Fail(ENGINE_ERROR_NOT_FOUND, kNoMesh);
                       }
                       nav::Filter filter;
                       const engine_status read = ReadQuery(nav->mesh, query, &filter);
                       if (read != ENGINE_OK)
                       {
                           return read;
                       }
                       nav::PolyRef poly;
                       Vec3 start;
                       if (!Nearest(nav->mesh, ToVec(query->start), Vec3(2.0f, 4.0f, 2.0f), filter, &poly, &start))
                       {
                           return Fail(ENGINE_ERROR_NOT_FOUND, "no walkable polygon near the start");
                       }
                       const Vec3 end = ToVec(query->end);
                       nav::NavMeshQuery search(&nav->mesh, 64);
                       nav::RaycastHit hit;
                       if (search.Raycast(poly, start, end, filter, &hit, nullptr) != nav::Status::Ok)
                       {
                           return Fail(ENGINE_ERROR_NOT_FOUND, "the ray could not be walked");
                       }
                       const f32 t = hit.hit ? hit.t : 1.0f;
                       out_point[0] = start.x + (end.x - start.x) * t;
                       out_point[1] = start.y + (end.y - start.y) * t;
                       out_point[2] = start.z + (end.z - start.z) * t;
                       *out_fraction = t;
                       *out_hit = hit.hit ? 1 : 0;
                       return ENGINE_OK;
                   });
}

engine_status NavAddAgentFn(engine_handle world, u64 key, const engine_nav_agent* agent)
{
    if (agent == nullptr)
    {
        return Fail(ENGINE_ERROR_INVALID_ARGUMENT, "`agent` is NULL");
    }
    if (StructSizeOf(agent) < sizeof(engine_nav_agent))
    {
        return Fail(ENGINE_ERROR_STRUCT_SIZE, "engine_nav_agent.struct_size is smaller than the struct");
    }
    if (agent->include_flags > 0xFFFFu || agent->exclude_flags > 0xFFFFu || agent->agent_type >= nav::kMaxAgentTypes)
    {
        return Fail(ENGINE_ERROR_INVALID_ARGUMENT, "flags above 16 bits or an agent type beyond the limit");
    }
    nav::NavAgent value;
    value.agent_type = agent->agent_type;
    if (agent->include_flags != 0)
    {
        value.include_flags = static_cast<u16>(agent->include_flags);
    }
    value.exclude_flags = static_cast<u16>(agent->exclude_flags);
    if (agent->radius != 0.0f)
    {
        value.radius = agent->radius;
    }
    if (agent->max_speed != 0.0f)
    {
        value.max_speed = agent->max_speed;
    }
    if (agent->max_accel != 0.0f)
    {
        value.max_accel = agent->max_accel;
    }
    if (agent->neighbor_dist != 0.0f)
    {
        value.neighbor_dist = agent->neighbor_dist;
    }
    if (agent->max_neighbors != 0)
    {
        value.max_neighbors = agent->max_neighbors;
    }
    if (agent->time_horizon != 0.0f)
    {
        value.time_horizon = agent->time_horizon;
    }
    if (agent->settle_radius != 0.0f)
    {
        value.settle_radius = agent->settle_radius;
    }
    if (agent->settle_time != 0.0f)
    {
        value.settle_time = agent->settle_time;
    }
    if (nav::Validate(value) != nav::Status::Ok)
    {
        return Fail(ENGINE_ERROR_INVALID_ARGUMENT, "a value of the agent is not finite or is out of range");
    }
    return WithNav(world, true, key,
                   [&](WorldObject& object, ecs::Entity entity)
                   {
                       if (!object.world.Has<ecs::LocalTransform>(entity))
                       {
                           return Fail(ENGINE_ERROR_INVALID_ARGUMENT, "the entity has no transform to walk with");
                       }
                       if (object.nav.Get() != nullptr && value.agent_type >= object.nav->mesh.AgentCount())
                       {
                           return Fail(ENGINE_ERROR_INVALID_ARGUMENT, "the loaded mesh has no such agent type");
                       }
                       const ecs::Status status = object.world.Has<nav::NavAgent>(entity)
                                                      ? object.world.Set<nav::NavAgent>(entity, value)
                                                      : object.world.Add<nav::NavAgent>(entity, value);
                       return status == ecs::Status::Ok
                                  ? ENGINE_OK
                                  : Fail(ENGINE_ERROR_LIMIT_EXCEEDED, "the world refused the agent component");
                   });
}

engine_status NavRemoveAgentFn(engine_handle world, u64 key)
{
    return WithNav(world, true, key,
                   [&](WorldObject& object, ecs::Entity entity)
                   {
                       if (!object.world.Has<nav::NavAgent>(entity))
                       {
                           return Fail(ENGINE_ERROR_NOT_FOUND, "the entity is not a navigation agent");
                       }
                       object.world.Remove<nav::NavAgent>(entity);
                       if (object.world.Has<nav::NavGoal>(entity))
                       {
                           object.world.Remove<nav::NavGoal>(entity);
                       }
                       if (object.world.Has<nav::NavAgentState>(entity))
                       {
                           object.world.Remove<nav::NavAgentState>(entity);
                       }
                       return ENGINE_OK;
                   });
}

engine_status NavSetGoalFn(engine_handle world, u64 key, const float* point)
{
    if (point == nullptr || !PointOk(point))
    {
        return Fail(ENGINE_ERROR_INVALID_ARGUMENT, "`point` is NULL, not finite or beyond 1e6 metres");
    }
    return WithNav(world, true, key,
                   [&](WorldObject& object, ecs::Entity entity)
                   {
                       if (!object.world.Has<nav::NavAgent>(entity))
                       {
                           return Fail(ENGINE_ERROR_NOT_FOUND, "the entity is not a navigation agent");
                       }
                       nav::NavGoal goal;
                       goal.kind = nav::NavGoalKind::Point;
                       goal.point = ToVec(point);
                       const ecs::Status status = object.world.Has<nav::NavGoal>(entity)
                                                      ? object.world.Set<nav::NavGoal>(entity, goal)
                                                      : object.world.Add<nav::NavGoal>(entity, goal);
                       return status == ecs::Status::Ok
                                  ? ENGINE_OK
                                  : Fail(ENGINE_ERROR_LIMIT_EXCEEDED, "the world refused the goal component");
                   });
}

engine_status NavClearGoalFn(engine_handle world, u64 key)
{
    return WithNav(world, true, key,
                   [&](WorldObject& object, ecs::Entity entity)
                   {
                       if (!object.world.Has<nav::NavAgent>(entity))
                       {
                           return Fail(ENGINE_ERROR_NOT_FOUND, "the entity is not a navigation agent");
                       }
                       if (object.world.Has<nav::NavGoal>(entity))
                       {
                           object.world.Remove<nav::NavGoal>(entity);
                       }
                       return ENGINE_OK;
                   });
}

engine_status NavGetAgentFn(engine_handle world, u64 key, engine_nav_agent_state* out)
{
    if (out == nullptr)
    {
        return Fail(ENGINE_ERROR_INVALID_ARGUMENT, "`out` is NULL");
    }
    if (StructSizeOf(out) < sizeof(engine_nav_agent_state))
    {
        return Fail(ENGINE_ERROR_STRUCT_SIZE, "engine_nav_agent_state.struct_size is smaller than the struct");
    }
    return WithNav(world, true, key,
                   [&](WorldObject& object, ecs::Entity entity)
                   {
                       if (!object.world.Has<nav::NavAgent>(entity))
                       {
                           return Fail(ENGINE_ERROR_NOT_FOUND, "the entity is not a navigation agent");
                       }
                       nav::NavAgentState state;
                       if (const nav::NavAgentState* kept = object.world.Peek<nav::NavAgentState>(entity))
                       {
                           state = *kept;
                       }
                       out->state = static_cast<u32>(state.state);
                       out->has_goal = object.world.Has<nav::NavGoal>(entity) ? 1 : 0;
                       out->position[0] = 0.0;
                       out->position[1] = 0.0;
                       out->position[2] = 0.0;
                       if (const ecs::LocalTransform* at = object.world.Peek<ecs::LocalTransform>(entity))
                       {
                           out->position[0] = at->position.x;
                           out->position[1] = at->position.y;
                           out->position[2] = at->position.z;
                       }
                       out->velocity[0] = state.velocity.x;
                       out->velocity[1] = state.velocity.y;
                       out->velocity[2] = state.velocity.z;
                       out->desired_velocity[0] = state.desired_velocity.x;
                       out->desired_velocity[1] = state.desired_velocity.y;
                       out->desired_velocity[2] = state.desired_velocity.z;
                       return ENGINE_OK;
                   });
}

engine_status NavPollEventsFn(engine_handle world, engine_nav_event* out, u32 capacity, u32* out_count,
                              u32* out_remaining)
{
    if (out_count == nullptr || (out == nullptr && capacity != 0))
    {
        return Fail(ENGINE_ERROR_INVALID_ARGUMENT, "`out_count` is NULL, or `out` is NULL with a capacity");
    }
    *out_count = 0;
    if (out_remaining != nullptr)
    {
        *out_remaining = 0;
    }
    if (capacity != 0 && StructSizeOf(out) < sizeof(engine_nav_event))
    {
        return Fail(ENGINE_ERROR_STRUCT_SIZE, "engine_nav_event.struct_size is smaller than the struct");
    }
    return WithNav(world, false, 0,
                   [&](WorldObject& object, ecs::Entity)
                   {
                       NavWorld* nav = object.nav.Get();
                       if (nav == nullptr)
                       {
                           return ENGINE_OK;  // no mesh: no events
                       }
                       const u32 held = static_cast<u32>(nav->events.Size());
                       const u32 take = held < capacity ? held : capacity;
                       for (u32 i = 0; i < take; ++i)
                       {
                           out[i].struct_size = sizeof(engine_nav_event);
                           out[i].kind = static_cast<u32>(nav->events[i].kind);
                           out[i].entity = nav->events[i].entity.ToU64();
                       }
                       if (take != 0)
                       {
                           Vector<nav::NavEvent> rest;
                           for (u32 i = take; i < held; ++i)
                           {
                               rest.Push(nav->events[i]);
                           }
                           nav->events = Move(rest);
                       }
                       *out_count = take;
                       if (out_remaining != nullptr)
                       {
                           *out_remaining = held - take;
                       }
                       return ENGINE_OK;
                   });
}

engine_status NavStateHashFn(engine_handle world, u64* out_hash)
{
    if (out_hash == nullptr)
    {
        return Fail(ENGINE_ERROR_INVALID_ARGUMENT, "`out_hash` is NULL");
    }
    *out_hash = 0;
    return WithNav(world, false, 0,
                   [&](WorldObject& object, ecs::Entity)
                   {
                       const NavWorld* nav = object.nav.Get();
                       if (nav == nullptr || nav->system.Get() == nullptr)
                       {
                           return Fail(ENGINE_ERROR_NOT_FOUND, kNoMesh);
                       }
                       *out_hash = nav->system->StateHash();
                       return ENGINE_OK;
                   });
}

}  // namespace vse::engine_c
