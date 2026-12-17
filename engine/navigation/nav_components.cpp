#include "navigation/nav_components.h"

#include "lang/scalar.h"
#include "navigation/nav_avoid.h"
#include "storage/field.h"

namespace vse::nav
{

namespace
{

bool NcFinite3(const Vec3& v)
{
    return IsFinite(v.x) && IsFinite(v.y) && IsFinite(v.z);
}

}  // namespace

CrowdAgentParams ToCrowdParams(const NavAgent& agent)
{
    CrowdAgentParams p;
    p.follower.max_speed = agent.max_speed;
    p.follower.max_accel = agent.max_accel;
    p.avoid.radius = agent.radius;
    p.avoid.max_speed = agent.max_speed;
    p.avoid.neighbor_dist = agent.neighbor_dist;
    p.avoid.max_neighbors = agent.max_neighbors;
    p.avoid.time_horizon = agent.time_horizon;
    p.filter.agent_type = static_cast<u8>(agent.agent_type);
    p.filter.include_flags = agent.include_flags;
    p.filter.exclude_flags = agent.exclude_flags;
    p.settle_radius = agent.settle_radius;
    p.settle_time = agent.settle_time;
    return p;
}

Status Validate(const NavAgent& agent)
{
    if (agent.agent_type >= kMaxAgentTypes || static_cast<u8>(agent.drive) > static_cast<u8>(NavDrive::Controller) ||
        !IsFinite(agent.radius) || !IsFinite(agent.max_speed) || !IsFinite(agent.max_accel) ||
        !IsFinite(agent.neighbor_dist) || !IsFinite(agent.time_horizon) || !IsFinite(agent.settle_radius) ||
        !IsFinite(agent.settle_time))
    {
        return Status::InvalidParam;
    }
    return Validate(ToCrowdParams(agent));
}

Status Validate(const NavGoal& goal)
{
    if (static_cast<u8>(goal.kind) > static_cast<u8>(NavGoalKind::Entity) || !NcFinite3(goal.point) ||
        !IsFinite(goal.stop_distance) || goal.stop_distance < 0.0f)
    {
        return Status::InvalidParam;
    }
    return Status::Ok;
}

Status Validate(const NavObstacle& o)
{
    if (static_cast<u8>(o.shape) > static_cast<u8>(NavObstacleShape::Box) || !IsFinite(o.radius) ||
        !IsFinite(o.height) || !NcFinite3(o.half_extents))
    {
        return Status::InvalidParam;
    }
    const bool ok = o.shape == NavObstacleShape::Cylinder
                        ? (o.radius > 0.0f && o.height > 0.0f)
                        : (o.half_extents.x > 0.0f && o.half_extents.y > 0.0f && o.half_extents.z > 0.0f);
    return ok ? Status::Ok : Status::InvalidParam;
}

Status Validate(const NavLinkPoints& link)
{
    OffMeshLink l;
    l.start = link.start;
    l.end = link.end;
    l.radius = link.radius;
    l.two_way = link.two_way;
    l.area = link.area;
    l.user_id = link.user_id;
    return link.agent_type < kMaxAgentTypes ? Validate(l) : Status::InvalidParam;
}

bool RegisterNavComponents(storage::ComponentRegistry* registry)
{
    using storage::Field;
    using storage::FieldOptions;
    bool ok = true;
    ok &= registry
              ->Register<NavMeshRef>(
                  {.id = kNavMeshRefId, .name = "nav_mesh_ref", .fields = {Field<&NavMeshRef::asset>("asset")}})
              .Ok();
    ok &= registry
              ->Register<NavAgent>(
                  {.id = kNavAgentId,
                   .name = "nav_agent",
                   .fields = {Field<&NavAgent::agent_type>("agent_type"),
                              Field<&NavAgent::include_flags>("include_flags"),
                              Field<&NavAgent::exclude_flags>("exclude_flags"), Field<&NavAgent::radius>("radius"),
                              Field<&NavAgent::max_speed>("max_speed"), Field<&NavAgent::max_accel>("max_accel"),
                              Field<&NavAgent::neighbor_dist>("neighbor_dist"),
                              Field<&NavAgent::max_neighbors>("max_neighbors"),
                              Field<&NavAgent::time_horizon>("time_horizon"),
                              Field<&NavAgent::settle_radius>("settle_radius"),
                              Field<&NavAgent::settle_time>("settle_time"),
                              Field<&NavAgent::drive>("drive", FieldOptions::Enum(0, 1))}})
              .Ok();
    ok &= registry
              ->Register<NavGoal>(
                  {.id = kNavGoalId,
                   .name = "nav_goal",
                   .fields = {Field<&NavGoal::kind>("kind", FieldOptions::Enum(0, 2)), Field<&NavGoal::point>("point"),
                              Field<&NavGoal::target>("target"), Field<&NavGoal::stop_distance>("stop_distance")}})
              .Ok();
    ok &= registry
              ->Register<NavObstacle>(
                  {.id = kNavObstacleId,
                   .name = "nav_obstacle",
                   .fields = {Field<&NavObstacle::shape>("shape", FieldOptions::Enum(0, 1)),
                              Field<&NavObstacle::radius>("radius"), Field<&NavObstacle::height>("height"),
                              Field<&NavObstacle::half_extents>("half_extents"),
                              Field<&NavObstacle::enabled>("enabled")}})
              .Ok();
    ok &= registry
              ->Register<NavLinkPoints>(
                  {.id = kNavLinkId,
                   .name = "nav_link",
                   .fields = {Field<&NavLinkPoints::start>("start"), Field<&NavLinkPoints::end>("end"),
                              Field<&NavLinkPoints::radius>("radius"), Field<&NavLinkPoints::agent_type>("agent_type"),
                              Field<&NavLinkPoints::area>("area"), Field<&NavLinkPoints::two_way>("two_way"),
                              Field<&NavLinkPoints::enabled>("enabled"), Field<&NavLinkPoints::user_id>("user_id")}})
              .Ok();
    ok &= registry
              ->Register<NavAgentState>(
                  {.id = kNavAgentStateId, .name = "nav_agent_state", .flags = storage::kComponentDerived})
              .Ok();
    return ok;
}

}  // namespace vse::nav
