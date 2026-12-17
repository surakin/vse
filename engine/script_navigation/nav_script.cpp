#include "script_navigation/nav_script.h"

#include "cstr/mem_ops.h"
#include "ecs/world.h"
#include "lang/scalar.h"
#include "navigation/nav_components.h"
#include "navigation/nav_query.h"
#include "navigation/nav_random.h"
#include "script/merge_services.h"
#include "script/partition_context.h"
#include "string/string.h"

namespace vse::script_navigation
{

using script::CommandKind;
using script::CommandKindTable;
using script::MergeContext;
using script::PartitionContext;
using script::ThreadRule;
using script::Value;
using script::ValueKind;

namespace
{

PartitionContext* NsContext()
{
    PartitionContext* context = script::CurrentPartitionContext();
    if (context == nullptr || context->world == nullptr)
    {
        script::RaiseScriptError("no world is available to this script");
        return nullptr;
    }
    return context;
}

const NavScriptServices* NsServices(PartitionContext* context)
{
    const NavScriptServices* services = static_cast<const NavScriptServices*>(
        context->extensions[script::kServiceNavigation]);
    if (services == nullptr || services->mesh == nullptr)
    {
        script::RaiseScriptError("this world has no navigation mesh");
        return nullptr;
    }
    return services;
}

bool NsFinite(const Vec3d& v)
{
    return IsFinite(v.x) && IsFinite(v.y) && IsFinite(v.z);
}

// The limit of 1e7 keeps the narrowing to single precision finite and the mesh arithmetic in range.
bool NsPoint(const Vec3d& v, Vec3* out)
{
    if (!NsFinite(v) || Abs(v.x) > 1.0e7 || Abs(v.y) > 1.0e7 || Abs(v.z) > 1.0e7)
    {
        script::RaiseScriptError("the point must be finite and within 1e7 of the origin");
        return false;
    }
    *out = Vec3(static_cast<f32>(v.x), static_cast<f32>(v.y), static_cast<f32>(v.z));
    return true;
}

// A filter from nil (the defaults) or a table {agent_type=, include_flags=, exclude_flags=}.
bool NsFilter(const Value& table, nav::Filter* filter)
{
    *filter = nav::Filter();
    if (table.IsNil())
    {
        return true;
    }
    if (table.Kind() != ValueKind::Map)
    {
        script::RaiseScriptError("the filter is nil or a table {agent_type=, include_flags=, exclude_flags=}");
        return false;
    }
    const auto number = [&](const char* key, f64 low, f64 high, f64* out) -> bool
    {
        const Value* v = table.Find(key);
        if (v == nullptr || v->IsNil())
        {
            return true;
        }
        const f64 n = v->Kind() == ValueKind::Int ? static_cast<f64>(v->AsInt())
                                                  : (v->Kind() == ValueKind::Float ? v->AsFloat() : -1.0);
        if (!(n >= low && n <= high))
        {
            script::RaiseScriptError("a filter field is out of range");
            return false;
        }
        *out = n;
        return true;
    };
    f64 agent = filter->agent_type;
    f64 include = filter->include_flags;
    f64 exclude = filter->exclude_flags;
    if (!number("agent_type", 0, nav::kMaxAgentTypes - 1, &agent) || !number("include_flags", 0, 65535, &include) ||
        !number("exclude_flags", 0, 65535, &exclude))
    {
        return false;
    }
    filter->agent_type = static_cast<u8>(agent);
    filter->include_flags = static_cast<u16>(include);
    filter->exclude_flags = static_cast<u16>(exclude);
    return true;
}

// Counts a query against the running entity's limit.
bool NsCountQuery(PartitionContext* context, const NavScriptServices* services)
{
    if (context->query_count >= services->max_queries_per_entity)
    {
        script::RaiseScriptError("too many navigation queries this tick");
        return false;
    }
    ++context->query_count;
    return true;
}

// The context, the services and the filter of a query, with the query counted; null services on a script error.
bool NsBegin(const Value& filter_value, PartitionContext** context, const NavScriptServices** services,
             nav::Filter* filter)
{
    *context = NsContext();
    *services = *context != nullptr ? NsServices(*context) : nullptr;
    return *services != nullptr && NsFilter(filter_value, filter);
}

// The polygon nearest a point (a box of 2 metres round it), or false.
bool NsNearest(const nav::NavMesh& mesh, const Vec3& at, const nav::Filter& filter, nav::PolyRef* poly, Vec3* point)
{
    return mesh.FindNearestPoly(at, Vec3(2.0f, 4.0f, 2.0f), filter, poly, point) == nav::Status::Ok;
}

Value NavNearestPoint(Vec3d point, f64 radius, Value filter_value)
{
    PartitionContext* context = nullptr;
    const NavScriptServices* services = nullptr;
    nav::Filter filter;
    if (!NsBegin(filter_value, &context, &services, &filter))
    {
        return Value();
    }
    Vec3 at;
    if (!NsPoint(point, &at))
    {
        return Value();
    }
    if (!(radius >= 0.0 && radius <= 100.0))
    {
        script::RaiseScriptError("the radius is from 0 to 100 metres");
        return Value();
    }
    if (!NsCountQuery(context, services))
    {
        return Value();
    }
    const f32 r = static_cast<f32>(radius);
    nav::PolyRef poly;
    Vec3 found;
    if (services->mesh->FindNearestPoly(at, Vec3(r, r, r), filter, &poly, &found) != nav::Status::Ok)
    {
        return Value();
    }
    return Value::FromVec3(found);
}

Value NavRaycast(Vec3d from, Vec3d to, Value filter_value)
{
    PartitionContext* context = nullptr;
    const NavScriptServices* services = nullptr;
    nav::Filter filter;
    if (!NsBegin(filter_value, &context, &services, &filter))
    {
        return Value();
    }
    Vec3 a;
    Vec3 b;
    if (!NsPoint(from, &a) || !NsPoint(to, &b))
    {
        return Value();
    }
    if (!NsCountQuery(context, services))
    {
        return Value();
    }
    nav::PolyRef poly;
    Vec3 start;
    if (!NsNearest(*services->mesh, a, filter, &poly, &start))
    {
        return Value();
    }
    nav::NavMeshQuery query(services->mesh, 64);
    nav::RaycastHit hit;
    if (query.Raycast(poly, start, b, filter, &hit, nullptr) != nav::Status::Ok)
    {
        return Value();
    }
    Value result = Value::MakeMap();
    result.Set("hit", Value::FromBool(hit.hit));
    result.Set("t", Value::FromFloat(hit.t));
    result.Set("point", Value::FromVec3(Vec3(start.x + (b.x - start.x) * hit.t, start.y + (b.y - start.y) * hit.t,
                                             start.z + (b.z - start.z) * hit.t)));
    result.Set("normal", Value::FromVec3(hit.normal));
    return result;
}

Value NavFindPath(Vec3d from, Vec3d to, Value filter_value)
{
    PartitionContext* context = nullptr;
    const NavScriptServices* services = nullptr;
    nav::Filter filter;
    if (!NsBegin(filter_value, &context, &services, &filter))
    {
        return Value();
    }
    Vec3 a;
    Vec3 b;
    if (!NsPoint(from, &a) || !NsPoint(to, &b))
    {
        return Value();
    }
    if (!NsCountQuery(context, services))
    {
        return Value();
    }
    nav::PolyRef start_poly;
    nav::PolyRef end_poly;
    Vec3 start;
    Vec3 end;
    if (!NsNearest(*services->mesh, a, filter, &start_poly, &start) ||
        !NsNearest(*services->mesh, b, filter, &end_poly, &end))
    {
        return Value();
    }
    nav::NavMeshQuery query(services->mesh, services->max_path_nodes);
    query.SetBudget(services->max_path_nodes);
    Vector<nav::PolyRef> corridor;
    f32 cost = 0.0f;
    const nav::Status st = query.FindPath(start_poly, end_poly, start, end, filter, &corridor, &cost);
    if (corridor.Size() == 0 ||
        (st != nav::Status::Ok && st != nav::Status::PartialPath && st != nav::Status::OutOfNodes))
    {
        return Value();
    }
    Vector<nav::StraightPoint> points;
    if (query.FindStraightPath(start, end, Span<const nav::PolyRef>(corridor.Data(), corridor.Size()), 0, &points,
                               &filter) != nav::Status::Ok)
    {
        return Value();
    }
    Value list = Value::MakeArray();
    for (u32 i = 0; i < points.Size(); ++i)
    {
        list.Push(Value::FromVec3(points[i].pos));
    }
    Value result = Value::MakeMap();
    result.Set("points", Move(list));
    result.Set("partial", Value::FromBool(st != nav::Status::Ok));
    result.Set("cost", Value::FromFloat(cost));
    return result;
}

Value NavRandomPoint(Value filter_value)
{
    PartitionContext* context = nullptr;
    const NavScriptServices* services = nullptr;
    nav::Filter filter;
    if (!NsBegin(filter_value, &context, &services, &filter))
    {
        return Value();
    }
    if (!NsCountQuery(context, services))
    {
        return Value();
    }
    // The entity's own stream: the same numbers at any thread count.
    nav::NavRandom random(script::AdvanceRandom(&context->random_state));
    nav::NavMeshQuery query(services->mesh, 64);
    nav::PolyRef poly;
    Vec3 point;
    if (query.FindRandomPoint(filter, &random, &poly, &point) != nav::Status::Ok)
    {
        return Value();
    }
    return Value::FromVec3(point);
}

const char* NsStateName(nav::CrowdState s)
{
    switch (s)
    {
    case nav::CrowdState::Idle: return "idle";
    case nav::CrowdState::Waiting: return "waiting";
    case nav::CrowdState::Moving: return "moving";
    case nav::CrowdState::Arrived: return "arrived";
    case nav::CrowdState::Blocked: return "blocked";
    default: return "failed";
    }
}

Value NavAgentStateOf(ecs::Entity e)
{
    PartitionContext* context = NsContext();
    if (context == nullptr)
    {
        return Value();
    }
    const nav::NavAgentState* state = e.IsPlaceholder() ? nullptr : context->world->Get<nav::NavAgentState>(e);
    if (state == nullptr)
    {
        return Value();
    }
    Value result = Value::MakeMap();
    result.Set("state", Value::FromText(NsStateName(state->state)));
    result.Set("velocity", Value::FromVec3(state->velocity));
    return result;
}

// ------------------------------------------------------------------ writes

struct GoalPayload
{
    f32 point[3];
    f32 stop;
};

struct FlagPayload
{
    u32 value;
};

bool NsRecord(PartitionContext* context, u16 kind, ecs::Entity target, const void* payload, u32 size)
{
    if (context->commands == nullptr)
    {
        script::RaiseScriptError("this script cannot change the world (no command buffer)");
        return false;
    }
    if (!context->commands->Record(kind, context->current_entity_key, target, payload, size))
    {
        script::RaiseScriptError("the command buffer is full");
        return false;
    }
    return true;
}

bool NsAgent(PartitionContext* context, ecs::Entity e)
{
    if (e.IsPlaceholder() || !context->world->Has<nav::NavAgent>(e))
    {
        script::RaiseScriptError("the entity has no `nav_agent`");
        return false;
    }
    return true;
}

void NsSetGoal(ecs::Entity e, Vec3d point, f64 stop_distance)
{
    PartitionContext* context = NsContext();
    Vec3 at;
    if (context == nullptr || !NsAgent(context, e) || !NsPoint(point, &at))
    {
        return;
    }
    if (!(stop_distance >= 0.0 && stop_distance <= 1.0e4))
    {
        script::RaiseScriptError("the stop distance is from 0 to 10000 metres");
        return;
    }
    const GoalPayload payload{{at.x, at.y, at.z}, static_cast<f32>(stop_distance)};
    NsRecord(context, kCommandNavSetGoal, e, &payload, sizeof(payload));
}

void NavWalkTo(ecs::Entity e, Vec3d point)
{
    NsSetGoal(e, point, 0.0);
}

void NavStop(ecs::Entity e)
{
    PartitionContext* context = NsContext();
    if (context == nullptr || !NsAgent(context, e))
    {
        return;
    }
    NsRecord(context, kCommandNavStop, e, nullptr, 0);
}

void NsSetFlag(u16 kind, ecs::Entity e, bool on, bool obstacle)
{
    PartitionContext* context = NsContext();
    if (context == nullptr)
    {
        return;
    }
    const bool has = e.IsPlaceholder() ? false
                                       : (obstacle ? context->world->Has<nav::NavObstacle>(e)
                                                   : context->world->Has<nav::NavLinkPoints>(e));
    if (!has)
    {
        script::RaiseScriptError(obstacle ? "the entity has no `nav_obstacle`" : "the entity has no `nav_link`");
        return;
    }
    const FlagPayload payload{on ? 1u : 0u};
    NsRecord(context, kind, e, &payload, sizeof(payload));
}

void NavSetObstacleEnabled(ecs::Entity e, bool on)
{
    NsSetFlag(kCommandNavSetObstacle, e, on, true);
}

void NavSetLinkEnabled(ecs::Entity e, bool on)
{
    NsSetFlag(kCommandNavSetLink, e, on, false);
}

// ------------------------------------------------------------------ the merge

template <class T> bool NsRead(Span<const u8> payload, T* out)
{
    if (payload.Size() != sizeof(T))
    {
        return false;
    }
    MemCopy(out, payload.Data(), sizeof(T));
    return true;
}

bool ApplySetGoal(MergeContext& context, ecs::Entity target, Span<const u8> payload)
{
    GoalPayload p;
    if (!NsRead(payload, &p) || !context.World()->Has<nav::NavAgent>(target))
    {
        return false;
    }
    nav::NavGoal goal;
    goal.kind = nav::NavGoalKind::Point;
    goal.point = Vec3(p.point[0], p.point[1], p.point[2]);
    goal.stop_distance = p.stop;
    return context.World()->Set(target, goal) == ecs::Status::Ok ||
           context.World()->Add(target, goal) == ecs::Status::Ok;
}

bool ApplyStop(MergeContext& context, ecs::Entity target, Span<const u8>)
{
    nav::NavGoal* goal = context.World()->Get<nav::NavGoal>(target);
    if (goal == nullptr)
    {
        return false;
    }
    goal->kind = nav::NavGoalKind::None;
    return true;
}

bool ApplySetObstacle(MergeContext& context, ecs::Entity target, Span<const u8> payload)
{
    FlagPayload p;
    nav::NavObstacle* o = NsRead(payload, &p) ? context.World()->Get<nav::NavObstacle>(target) : nullptr;
    if (o == nullptr)
    {
        return false;
    }
    o->enabled = p.value != 0;
    return true;
}

bool ApplySetLink(MergeContext& context, ecs::Entity target, Span<const u8> payload)
{
    FlagPayload p;
    nav::NavLinkPoints* l = NsRead(payload, &p) ? context.World()->Get<nav::NavLinkPoints>(target) : nullptr;
    if (l == nullptr)
    {
        return false;
    }
    l->enabled = p.value != 0;
    return true;
}

const char* CheckAgent(const void* c)
{
    return nav::Validate(*static_cast<const nav::NavAgent*>(c)) == nav::Status::Ok ? nullptr
                                                                                   : "the `nav_agent` has a bad number";
}

const char* CheckGoal(const void* c)
{
    return nav::Validate(*static_cast<const nav::NavGoal*>(c)) == nav::Status::Ok ? nullptr
                                                                                  : "the `nav_goal` has a bad number";
}

const char* CheckObstacle(const void* c)
{
    return nav::Validate(*static_cast<const nav::NavObstacle*>(c)) == nav::Status::Ok
               ? nullptr
               : "the `nav_obstacle` needs sizes above 0";
}

const char* CheckLink(const void* c)
{
    return nav::Validate(*static_cast<const nav::NavLinkPoints*>(c)) == nav::Status::Ok
               ? nullptr
               : "the `nav_link` has a bad number";
}

}  // namespace

void RegisterNavValidators(script::ComponentCatalog* catalog)
{
    catalog->SetValidator(nav::kNavAgentId, &CheckAgent);
    catalog->SetValidator(nav::kNavGoalId, &CheckGoal);
    catalog->SetValidator(nav::kNavObstacleId, &CheckObstacle);
    catalog->SetValidator(nav::kNavLinkId, &CheckLink);
}

bool RegisterNavCommandKinds(CommandKindTable* kinds)
{
    bool ok = true;
    ok &= kinds->Register(kCommandNavSetGoal, CommandKind{"nav.set_goal", &ApplySetGoal, false, true});
    ok &= kinds->Register(kCommandNavStop, CommandKind{"nav.stop", &ApplyStop, false, true});
    ok &= kinds->Register(kCommandNavSetObstacle,
                          CommandKind{"nav.set_obstacle_enabled", &ApplySetObstacle, false, true});
    ok &= kinds->Register(kCommandNavSetLink, CommandKind{"nav.set_link_enabled", &ApplySetLink, false, true});
    return ok;
}

bool RegisterNavBindings(script::BindingRegistry* registry)
{
    bool ok = true;
    ok &= registry->Add<&NsSetGoal>("nav", "set_goal", ThreadRule::WorldWrite, "e, point, stop_distance",
                                    "Sends the agent `e` to a point: its goal changes at the merge and the crowd walks "
                                    "there from the next update. The agent has arrived when it is within "
                                    "`stop_distance` metres (0: the crowd's own rule).");
    ok &= registry->Add<&NavWalkTo>("nav", "walk_to", ThreadRule::WorldWrite, "e, point",
                                    "Sends the agent `e` to a point. To wait for it, follow it with "
                                    "`wait_event('on_nav_arrived')` (the event reaches the agent's own script one tick "
                                    "after it arrives).");
    ok &= registry->Add<&NavStop>("nav", "stop", ThreadRule::WorldWrite, "e", "Takes the agent's goal away; it stops.");
    ok &= registry->Add<&NavSetObstacleEnabled>("nav", "set_obstacle_enabled", ThreadRule::WorldWrite, "e, enabled",
                                                "Switches the navigation obstacle of `e` (its `nav_obstacle` "
                                                "component) on or off.");
    ok &= registry->Add<&NavSetLinkEnabled>(
        "nav", "set_link_enabled", ThreadRule::WorldWrite, "e, enabled",
        "Opens or shuts the off-mesh link of `e` (its `nav_link` component), a door "
        "or a ladder.");
    ok &= registry->Add<&NavNearestPoint>("nav", "nearest_point", ThreadRule::WorldRead, "point, radius, filter",
                                          "Returns the nearest place on the navigation mesh within `radius` metres "
                                          "(0 to 100) of the point as of the tick start, or nil. `filter` is nil or "
                                          "{agent_type=, include_flags=, exclude_flags=}. Counts as a query.");
    ok &= registry->Add<&NavRaycast>("nav", "raycast", ThreadRule::WorldRead, "from, to, filter",
                                     "Walks the mesh from `from` toward `to`; returns nil (no mesh there) or "
                                     "{hit=, t=, point=, normal=}: `hit` says a wall stopped it, `t` is how far it got "
                                     "(0 to 1). Counts as a query.");
    ok &= registry->Add<&NavFindPath>("nav", "find_path", ThreadRule::WorldRead, "from, to, filter",
                                      "Finds a path between two places as of the tick start; returns nil or "
                                      "{points=, partial=, cost=}, `partial` meaning the goal was not reached. The "
                                      "search is bounded by the world's node budget and counts as a query; one entity "
                                      "may make a limited number per tick.");
    ok &= registry->Add<&NavRandomPoint>("nav", "random_point", ThreadRule::WorldRead, "filter",
                                         "Returns a random place on the mesh drawn from the entity's own stream (the "
                                         "same at any thread count), or nil. Counts as a query.");
    ok &= registry->Add<&NavAgentStateOf>("nav", "agent_state", ThreadRule::WorldRead, "e",
                                          "Returns {state=, velocity=} of an agent as of the tick start (`state` is "
                                          "'idle', 'waiting', 'moving', 'arrived', 'blocked' or 'failed'), or nil.");
    return ok;
}

}  // namespace vse::script_navigation
