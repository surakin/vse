#include "particles_render/gpu_sim_params.h"

#include "log/assert.h"

namespace vse::particles_render
{

namespace
{

void SimCopyCurve(const particles::Curve& in, GpuSimCurve* out)
{
    out->count = in.count;
    for (u32 i = 0; i < in.count && i < 16; ++i)
    {
        out->t[i] = in.points[i].t;
        out->value[i] = in.points[i].value;
    }
}

}  // namespace

particles::Status MakeGpuSimParams(const particles::EmitterDesc& desc, const particles::AnalyticCollision* analytic,
                                   GpuSimParams* out)
{
    ENGINE_ASSERT(out != nullptr, "MakeGpuSimParams: null out");
    *out = GpuSimParams();
    const particles::Status valid = desc.Validate();
    if (valid != particles::Status::Ok)
    {
        return valid;
    }
    if (desc.shape.kind == particles::ShapeKind::Surface || desc.collision.mode == particles::CollisionMode::World)
    {
        return particles::Status::Unsupported;
    }
    GpuSimParams p;
    p.seed = desc.seed;
    p.world_space = desc.space == particles::SimulationSpace::World ? 1u : 0u;
    p.shape_kind = static_cast<u32>(desc.shape.kind);
    p.surface_only = desc.shape.surface_only ? 1u : 0u;
    p.life_min = desc.lifetime.min;
    p.life_max = desc.lifetime.max;
    p.speed_min = desc.speed.min;
    p.speed_max = desc.speed.max;
    p.size_min = desc.size.min;
    p.size_max = desc.size.max;
    p.rotation_min = desc.start_rotation.min;
    p.rotation_max = desc.start_rotation.max;
    p.spin_min = desc.angular_velocity.min;
    p.spin_max = desc.angular_velocity.max;
    p.colour_min[0] = desc.colour_min.r;
    p.colour_min[1] = desc.colour_min.g;
    p.colour_min[2] = desc.colour_min.b;
    p.colour_min[3] = desc.colour_min.a;
    p.colour_max[0] = desc.colour_max.r;
    p.colour_max[1] = desc.colour_max.g;
    p.colour_max[2] = desc.colour_max.b;
    p.colour_max[3] = desc.colour_max.a;
    p.extent[0] = desc.shape.extent.x;
    p.extent[1] = desc.shape.extent.y;
    p.extent[2] = desc.shape.extent.z;
    p.radius = desc.shape.radius;
    p.angle = desc.shape.angle;
    p.arc = desc.shape.arc;
    p.spread = desc.spread;
    p.inherit_velocity = desc.inherit_velocity;
    p.force_count = desc.force_count;
    for (u32 i = 0; i < desc.force_count && i < 8; ++i)
    {
        const particles::ForceDesc& f = desc.forces[i];
        GpuSimForce& g = p.forces[i];
        g.kind = static_cast<u32>(f.kind);
        g.vector[0] = f.vector.x;
        g.vector[1] = f.vector.y;
        g.vector[2] = f.vector.z;
        g.origin[0] = f.origin.x;
        g.origin[1] = f.origin.y;
        g.origin[2] = f.origin.z;
        g.strength = f.strength;
        g.quadratic = f.quadratic;
        g.radius = f.radius;
        g.rate = f.rate;
        g.frequency = f.frequency;
    }
    if (desc.collision.mode == particles::CollisionMode::Planes)
    {
        p.collide = 1;
        p.response = static_cast<u32>(desc.collision.response);
        p.restitution = desc.collision.restitution;
        p.friction = desc.collision.friction;
        p.collision_radius = desc.collision.radius;
        p.lifetime_loss = desc.collision.lifetime_loss;
        if (analytic != nullptr)
        {
            if (analytic->PlaneCount() > kGpuMaxSolids || analytic->SphereCount() > kGpuMaxSolids ||
                analytic->BoxCount() > kGpuMaxSolids)
            {
                return particles::Status::Unsupported;
            }
            p.plane_count = analytic->PlaneCount();
            p.sphere_count = analytic->SphereCount();
            p.box_count = analytic->BoxCount();
            for (u32 i = 0; i < p.plane_count; ++i)
            {
                Vec3 n;
                f32 offset = 0.0f;
                analytic->GetPlane(i, &n, &offset);
                p.planes[i * 4 + 0] = n.x;
                p.planes[i * 4 + 1] = n.y;
                p.planes[i * 4 + 2] = n.z;
                p.planes[i * 4 + 3] = offset;
            }
            for (u32 i = 0; i < p.sphere_count; ++i)
            {
                Vec3 centre;
                f32 radius = 0.0f;
                analytic->GetSphere(i, &centre, &radius);
                p.spheres[i * 4 + 0] = centre.x;
                p.spheres[i * 4 + 1] = centre.y;
                p.spheres[i * 4 + 2] = centre.z;
                p.spheres[i * 4 + 3] = radius;
            }
            for (u32 i = 0; i < p.box_count; ++i)
            {
                Vec3 centre;
                Vec3 half;
                analytic->GetBox(i, &centre, &half);
                p.boxes[i * 6 + 0] = centre.x;
                p.boxes[i * 6 + 1] = centre.y;
                p.boxes[i * 6 + 2] = centre.z;
                p.boxes[i * 6 + 3] = half.x;
                p.boxes[i * 6 + 4] = half.y;
                p.boxes[i * 6 + 5] = half.z;
            }
        }
    }
    SimCopyCurve(desc.speed_over_life, &p.speed_curve);
    SimCopyCurve(desc.rotation_over_life, &p.rotation_curve);
    *out = p;
    return particles::Status::Ok;
}

}  // namespace vse::particles_render
