#include "navigation/nav_types.h"

#include "lang/scalar.h"

namespace vse::nav
{

namespace
{

inline bool InRange(f32 v, f32 lo, f32 hi)
{
    return IsFinite(v) && v >= lo && v <= hi;
}

constexpr f32 kPi = 3.14159265358979323846f;

}  // namespace

Status Validate(const OffMeshLink& l)
{
    const auto finite = [](const Vec3& v) { return IsFinite(v.x) && IsFinite(v.y) && IsFinite(v.z); };
    if (!finite(l.start) || !finite(l.end) || !(l.radius > 0.0f) || !(l.radius <= 100.0f) || l.area >= kMaxAreas ||
        l.area == kAreaNotWalkable || (l.flags & kFlagDisabled) != 0)
    {
        return Status::InvalidParam;
    }
    return Status::Ok;
}

Status Validate(const AgentType& agent)
{
    if (!InRange(agent.radius, kMinAgentRadius, kMaxAgentRadius) ||
        !InRange(agent.height, kMinAgentHeight, kMaxAgentHeight) || !InRange(agent.max_climb, 0.0f, agent.height) ||
        !InRange(agent.max_slope_degrees, 0.0f, 89.9f) || !InRange(agent.max_drop, 0.0f, 1000.0f))
    {
        return Status::InvalidParam;
    }
    return Status::Ok;
}

f32 WalkableCosine(const AgentType& agent)
{
    // The one transcendental of the bake, used once per bake on the agent's own number (libm as is, as in physics; the
    // design's rule 2): a triangle exactly at the slope limit may differ across libm builds, which the guide states.
    if (!InRange(agent.max_slope_degrees, 0.0f, 89.9f))
    {
        return 0.0f;
    }
    return Cos(agent.max_slope_degrees * (kPi / 180.0f));
}

Filter::Filter()
{
    for (u32 i = 0; i < kMaxAreas; ++i)
    {
        area_cost[i] = 1.0f;
    }
}

Status Filter::SetAreaCost(AreaId area, f32 cost)
{
    if (area >= kMaxAreas || !IsFinite(cost) || cost <= 0.0f)
    {
        return Status::InvalidParam;
    }
    area_cost[area] = cost;
    return Status::Ok;
}

f32 Filter::AreaCost(AreaId area) const
{
    return area < kMaxAreas ? area_cost[area] : 1.0f;
}

f32 Filter::MinAreaCost() const
{
    f32 lowest = area_cost[1];  // area 0 is not walkable and is never crossed
    for (u32 i = 2; i < kMaxAreas; ++i)
    {
        if (area_cost[i] < lowest)
        {
            lowest = area_cost[i];
        }
    }
    return lowest;
}

Status Filter::Validate() const
{
    if (agent_type >= kMaxAgentTypes)
    {
        return Status::InvalidParam;
    }
    for (u32 i = 0; i < kMaxAreas; ++i)
    {
        if (!IsFinite(area_cost[i]) || area_cost[i] <= 0.0f)
        {
            return Status::InvalidParam;
        }
    }
    return Status::Ok;
}

}  // namespace vse::nav
