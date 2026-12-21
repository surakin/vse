#include "particles/emitter_desc.h"

#include "lang/scalar.h"
#include "math/math_util.h"

namespace vse::particles
{

namespace
{

bool In(f32 v, f32 lo, f32 hi)
{
    return IsFinite(v) && v >= lo && v <= hi;
}

bool RangeIn(const RangeF& r, f32 lo, f32 hi)
{
    return In(r.min, lo, hi) && In(r.max, lo, hi) && r.min <= r.max;
}

bool ColourOk(const ParticleColour& c)
{
    return In(c.r, 0.0f, kMaxMetres) && In(c.g, 0.0f, kMaxMetres) && In(c.b, 0.0f, kMaxMetres) &&
           In(c.a, 0.0f, kMaxMetres);
}

bool VecIn(const Vec3& v, f32 limit)
{
    return In(v.x, -limit, limit) && In(v.y, -limit, limit) && In(v.z, -limit, limit);
}

bool ForceOk(const ForceDesc& f)
{
    if (static_cast<u32>(f.kind) > static_cast<u32>(ForceKind::Noise) || !VecIn(f.vector, kMaxMetres) ||
        !VecIn(f.origin, kMaxMetres) || !In(f.strength, -kMaxMetres, kMaxMetres) ||
        !In(f.quadratic, 0.0f, kMaxMetres) || !In(f.radius, 0.0f, kMaxMetres) || !In(f.rate, 0.0f, kMaxMetres) ||
        !In(f.frequency, 0.0f, 10000.0f))
    {
        return false;
    }
    // A drag or a wind with a negative strength would add energy each step instead of removing it.
    if ((f.kind == ForceKind::Drag || f.kind == ForceKind::Wind) && !(f.strength >= 0.0f))
    {
        return false;
    }
    const bool needs_radius = f.kind == ForceKind::Attractor || f.kind == ForceKind::Vortex ||
                              f.kind == ForceKind::Radial;
    if (needs_radius && !(f.radius >= 1.0e-4f))
    {
        return false;
    }
    // A vortex needs an axis to turn about.
    return f.kind != ForceKind::Vortex ||
           f.vector.x * f.vector.x + f.vector.y * f.vector.y + f.vector.z * f.vector.z >= 1.0e-8f;
}

}  // namespace

Status EmitterDesc::Validate() const
{
    if (capacity == 0 || capacity > kMaxEmitterParticles)
    {
        return Status::InvalidParam;
    }
    if (!RangeIn(lifetime, 0.0f, kMaxSeconds) || !(lifetime.min >= kMinSeconds))
    {
        return Status::InvalidParam;
    }
    if (!In(spawn.rate, 0.0f, 1000000.0f) || !In(spawn.duration, 0.0f, kMaxSeconds) ||
        !(spawn.duration >= kMinSeconds) || !In(spawn.start_delay, 0.0f, kMaxSeconds) || spawn.burst_count > kMaxBursts)
    {
        return Status::InvalidParam;
    }
    for (u32 i = 0; i < spawn.burst_count; ++i)
    {
        const BurstDesc& b = spawn.bursts[i];
        if (!In(b.time, 0.0f, kMaxSeconds) || !(b.time < spawn.duration) || !In(b.interval, 0.0f, kMaxSeconds) ||
            b.count > kMaxEmitterParticles || b.repeats > 65535 || (b.repeats > 0 && !(b.interval >= kMinSeconds)))
        {
            return Status::InvalidParam;
        }
    }
    const bool shape_kind_known = static_cast<u32>(shape.kind) <= static_cast<u32>(ShapeKind::Surface);
    if (!shape_kind_known || !In(shape.extent.x, 0.0f, kMaxMetres) || !In(shape.extent.y, 0.0f, kMaxMetres) ||
        !In(shape.extent.z, 0.0f, kMaxMetres) || !In(shape.radius, 0.0f, kMaxMetres) ||
        !In(shape.angle, 0.0f, kPi * 0.5f) || !In(shape.arc, 0.0f, kPi * 2.0f) || !(shape.arc > 0.0f))
    {
        return Status::InvalidParam;
    }
    if (!RangeIn(speed, -kMaxMetres, kMaxMetres) || !In(spread, 0.0f, kPi) ||
        !RangeIn(angular_velocity, -kMaxRadians, kMaxRadians) || !RangeIn(size, 0.0f, kMaxMetres) ||
        !RangeIn(start_rotation, -kMaxRadians, kMaxRadians))
    {
        return Status::InvalidParam;
    }
    if (!ColourOk(colour_min) || !ColourOk(colour_max) || static_cast<u32>(space) > 1u ||
        !In(inherit_velocity, 0.0f, 1.0f))
    {
        return Status::InvalidParam;
    }
    if (size_over_life.Validate() != Status::Ok || speed_over_life.Validate() != Status::Ok ||
        alpha_over_life.Validate() != Status::Ok || colour_over_life.Validate() != Status::Ok ||
        size_y_over_life.Validate() != Status::Ok || rotation_over_life.Validate() != Status::Ok)
    {
        return Status::InvalidParam;
    }
    if (static_cast<u32>(collision.mode) > 2u || static_cast<u32>(collision.response) > 2u ||
        !In(collision.restitution, 0.0f, 1.0f) || !In(collision.friction, 0.0f, 1.0f) ||
        !In(collision.radius, 0.0f, kMaxMetres) || !In(collision.lifetime_loss, 0.0f, 1.0f) ||
        (collision.mode != CollisionMode::Off && space != SimulationSpace::World))
    {
        return Status::InvalidParam;
    }
    if ((trail.points != 0 && (trail.points < 2 || trail.points > kMaxTrailPoints)) ||
        !In(trail.step, kMinSeconds, kMaxSeconds))
    {
        return Status::InvalidParam;
    }
    if (force_count > kMaxForces)
    {
        return Status::InvalidParam;
    }
    for (u32 i = 0; i < force_count; ++i)
    {
        if (!ForceOk(forces[i]))
        {
            return Status::InvalidParam;
        }
    }
    return Status::Ok;
}

}  // namespace vse::particles
