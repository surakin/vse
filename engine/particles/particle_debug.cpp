#include "particles/particle_debug.h"

#include "algorithm.h"

#include "cstr/format.h"
#include "lang/scalar.h"
#include "math/geometry.h"

namespace vse::particles
{

namespace
{

constexpr u32 kPdbgSegments = 16;
constexpr f32 kPdbgTurn = 6.2831853f;

// The most a curve over the life reaches, at least 1.
f32 PdbgPeak(const Curve& curve)
{
    f32 peak = 1.0f;
    for (u32 i = 0; i <= 16; ++i)
    {
        const f32 v = Abs(curve.Evaluate(static_cast<f32>(i) / 16.0f));
        peak = v > peak ? v : peak;
    }
    return peak;
}

struct PdbgPen
{
    Vector<spatial::DebugLine>* lines;
    u32 left;
    u32 added = 0;

    void Line(const Vec3& a, const Vec3& b, u32 color)
    {
        if (added < left)
        {
            spatial::DebugLine line;
            line.a = Vec3d(a.x, a.y, a.z);
            line.b = Vec3d(b.x, b.y, b.z);
            line.color = color;
            lines->Push(line);
            ++added;
        }
    }

    void Box(const Vec3& low, const Vec3& high, u32 color)
    {
        for (u32 i = 0; i < 4; ++i)
        {
            const f32 x = (i & 1) != 0 ? high.x : low.x;
            const f32 y = (i & 2) != 0 ? high.y : low.y;
            Line(Vec3(x, y, low.z), Vec3(x, y, high.z), color);
            const f32 z = (i & 2) != 0 ? high.z : low.z;
            Line(Vec3(low.x, (i & 1) != 0 ? high.y : low.y, z), Vec3(high.x, (i & 1) != 0 ? high.y : low.y, z), color);
            Line(Vec3(x, low.y, z), Vec3(x, high.y, z), color);
        }
    }

    // A part of a circle about `centre` in the plane of the two axes, from the first one.
    void Arc(const Vec3& centre, const Vec3& first, const Vec3& second, f32 radius, f32 sweep, u32 segments, u32 color)
    {
        Vec3 last = centre + first * radius;
        for (u32 i = 1; i <= segments; ++i)
        {
            const f32 a = sweep * static_cast<f32>(i) / static_cast<f32>(segments);
            const Vec3 next = centre + (first * Cos(a) + second * Sin(a)) * radius;
            Line(last, next, color);
            last = next;
        }
    }

    void Cross(const Vec3& at, f32 half, u32 color)
    {
        Line(at - Vec3(half, 0.0f, 0.0f), at + Vec3(half, 0.0f, 0.0f), color);
        Line(at - Vec3(0.0f, half, 0.0f), at + Vec3(0.0f, half, 0.0f), color);
        Line(at - Vec3(0.0f, 0.0f, half), at + Vec3(0.0f, 0.0f, half), color);
    }
};

void PdbgShape(PdbgPen* pen, const ShapeDesc& shape, const Vec3& at, u32 color)
{
    const Vec3 x(1.0f, 0.0f, 0.0f);
    const Vec3 y(0.0f, 1.0f, 0.0f);
    const Vec3 z(0.0f, 0.0f, 1.0f);
    switch (shape.kind)
    {
    case ShapeKind::Sphere:
        pen->Arc(at, x, y, shape.radius, kPdbgTurn, kPdbgSegments, color);
        pen->Arc(at, x, z, shape.radius, kPdbgTurn, kPdbgSegments, color);
        pen->Arc(at, z, y, shape.radius, kPdbgTurn, kPdbgSegments, color);
        break;
    case ShapeKind::Hemisphere:
        pen->Arc(at, x, z, shape.radius, kPdbgTurn, kPdbgSegments, color);
        pen->Arc(at, x, y, shape.radius, kPdbgTurn * 0.5f, kPdbgSegments / 2, color);
        pen->Arc(at, z, y, shape.radius, kPdbgTurn * 0.5f, kPdbgSegments / 2, color);
        break;
    case ShapeKind::Box: pen->Box(at - shape.extent, at + shape.extent, color); break;
    case ShapeKind::Disc:
        pen->Arc(at, x, z, shape.radius, shape.arc, kPdbgSegments, color);
        if (shape.arc < kPdbgTurn - 0.001f)
        {
            pen->Line(at, at + x * shape.radius, color);
            pen->Line(at, at + (x * Cos(shape.arc) + z * Sin(shape.arc)) * shape.radius, color);
        }
        break;
    case ShapeKind::Cone:
    {
        const Vec3 top = at + y * (shape.radius * Cos(shape.angle));
        const f32 wide = shape.radius * Sin(shape.angle);
        pen->Arc(top, x, z, wide, kPdbgTurn, kPdbgSegments, color);
        pen->Line(at, top + x * wide, color);
        pen->Line(at, top - x * wide, color);
        pen->Line(at, top + z * wide, color);
        pen->Line(at, top - z * wide, color);
        break;
    }
    case ShapeKind::Edge: pen->Line(at - x * shape.extent.x, at + x * shape.extent.x, color); break;
    case ShapeKind::Point:
    case ShapeKind::Surface: pen->Cross(at, 0.1f, color); break;
    }
}

void PdbgSolids(PdbgPen* pen, const AnalyticCollision& solids, f32 size)
{
    for (u32 i = 0; i < solids.PlaneCount(); ++i)
    {
        Vec3 n;
        f32 offset = 0.0f;
        solids.GetPlane(i, &n, &offset);
        const Vec3 centre = n * offset;
        const Vec3 other = Abs(n.y) < 0.9f ? Vec3(0.0f, 1.0f, 0.0f) : Vec3(1.0f, 0.0f, 0.0f);
        const Vec3 u = n.Cross(other).Normalized() * (size * 0.5f);
        const Vec3 v = n.Cross(u);
        pen->Line(centre - u - v, centre + u - v, kDebugPlaneColor);
        pen->Line(centre + u - v, centre + u + v, kDebugPlaneColor);
        pen->Line(centre + u + v, centre - u + v, kDebugPlaneColor);
        pen->Line(centre - u + v, centre - u - v, kDebugPlaneColor);
        pen->Line(centre, centre + n, kDebugPlaneColor);
    }
    for (u32 i = 0; i < solids.SphereCount(); ++i)
    {
        Vec3 centre;
        f32 radius = 0.0f;
        solids.GetSphere(i, &centre, &radius);
        ShapeDesc ball;
        ball.kind = ShapeKind::Sphere;
        ball.radius = radius;
        PdbgShape(pen, ball, centre, kDebugPlaneColor);
    }
    for (u32 i = 0; i < solids.BoxCount(); ++i)
    {
        Vec3 centre;
        Vec3 half;
        solids.GetBox(i, &centre, &half);
        pen->Box(centre - half, centre + half, kDebugPlaneColor);
    }
}

}  // namespace

f32 EmitterReach(const EmitterDesc& d)
{
    const f32 life = d.lifetime.max;
    f32 speed = Abs(d.speed.max) > Abs(d.speed.min) ? Abs(d.speed.max) : Abs(d.speed.min);
    speed *= PdbgPeak(d.speed_over_life);
    f32 pull = 9.81f;  // the world's gravity
    for (u32 i = 0; i < d.force_count; ++i)
    {
        const ForceDesc& f = d.forces[i];
        if (f.kind == ForceKind::Gravity)
        {
            pull += f.vector.Length() * Abs(f.strength);
        }
        else if (f.kind == ForceKind::Wind)
        {
            speed += f.vector.Length() * (1.0f + Abs(f.rate));
        }
        else if (f.kind != ForceKind::Drag)
        {
            pull += Abs(f.strength);
        }
    }
    const f32 size = d.size.max * PdbgPeak(d.size_over_life) * PdbgPeak(d.size_y_over_life);
    return speed * life + 0.5f * pull * life * life + d.shape.radius + d.shape.extent.Length() + size;
}

u32 DebugDraw(const ParticleWorld& world, const ParticleDebugOptions& options, Vector<spatial::DebugLine>* lines)
{
    PdbgPen pen{lines, options.max_lines};
    Vector<ParticleHandle> handles;
    world.Handles(&handles);
    for (const ParticleHandle handle : handles)
    {
        const EmitterDesc& desc = *world.Description(handle);
        const Vec3 at = world.Position(handle);
        const bool gpu = world.Simulator(handle) == SimulatorKind::Gpu;
        const u32 color = gpu ? kDebugGpuColor : kDebugCpuColor;
        const CpuEmitterState* state = gpu ? nullptr : world.State(handle);
        const Vec3 origin = desc.space == SimulationSpace::Local ? at : Vec3(0.0f, 0.0f, 0.0f);
        if (options.shapes)
        {
            PdbgShape(&pen, desc.shape, at, color);
        }
        if (options.counts)
        {
            const u32 count = state != nullptr ? state->buffer.LiveCount() : world.Count(handle);
            const f32 part = desc.capacity > 0 ? static_cast<f32>(count) / static_cast<f32>(desc.capacity) : 0.0f;
            pen.Line(at, at + Vec3(0.0f, 1.0f, 0.0f), kDebugCapacityColor);
            pen.Line(at + Vec3(0.05f, 0.0f, 0.0f), at + Vec3(0.05f, part > 1.0f ? 1.0f : part, 0.0f), color);
        }
        if (state == nullptr)
        {
            if (options.bounds)
            {
                // What it could reach, with the world's gravity and the particles a moving emitter left behind.
                const f32 life = desc.lifetime.max;
                const f32 reach = EmitterReach(desc) + world.Gravity().Length() * 0.5f * life * life +
                                  world.Velocity(handle).Length() * life * (1.0f + Abs(desc.inherit_velocity));
                const Vec3 half(reach, reach, reach);
                pen.Box(at - half, at + half, color);
            }
            continue;
        }
        const ParticleBuffer& b = state->buffer;
        const u32 live = b.LiveCount();
        const u32 every = options.velocity_samples > 0 && live > options.velocity_samples
                              ? (live + options.velocity_samples - 1) / options.velocity_samples
                              : 1;
        Vec3 low;
        Vec3 high;
        u32 seen = 0;
        for (u32 i = 0; i < b.count; ++i)
        {
            const u32 s = b.Slot(i);
            if ((b.flags[s] & kParticleDead) != 0)
            {
                continue;
            }
            const Vec3 p = origin + Vec3(b.position_x[s], b.position_y[s], b.position_z[s]);
            low = seen == 0 ? p : Vec3(Min(low.x, p.x), Min(low.y, p.y), Min(low.z, p.z));
            high = seen == 0 ? p : Vec3(Max(high.x, p.x), Max(high.y, p.y), Max(high.z, p.z));
            if (options.velocities && options.velocity_samples > 0 && seen % every == 0)
            {
                const Vec3 v(b.velocity_x[s], b.velocity_y[s], b.velocity_z[s]);
                pen.Line(p, p + v * options.velocity_scale, kDebugMotionColor);
            }
            ++seen;
        }
        if (options.bounds && seen > 0)
        {
            pen.Box(low, high, color);
        }
    }
    if (options.planes && world.CollisionSolids() != nullptr)
    {
        PdbgSolids(&pen, *world.CollisionSolids(), options.plane_size);
    }
    return pen.added;
}

ParticleStats GatherStats(const ParticleWorld& world, const WorldStats& before, const ParticleRenderNumbers& render)
{
    const WorldStats now = world.Stats();
    ParticleStats stats;
    stats.emitters = world.EmitterCount();
    stats.gpu_emitters = now.gpu_emitters;
    stats.cpu_emitters = now.cpu_emitters;
    Vector<ParticleHandle> handles;
    world.Handles(&handles);
    for (const ParticleHandle handle : handles)
    {
        const bool gpu = world.Simulator(handle) == SimulatorKind::Gpu;
        stats.live += gpu ? world.Count(handle) : world.State(handle)->buffer.LiveCount();
    }
    // A counter that went down (an emitter replayed on another simulator) counts as nothing new.
    const u64 lost = now.dropped + now.throttled;
    const u64 lost_before = before.dropped + before.throttled;
    stats.spawned = now.spawned > before.spawned ? now.spawned - before.spawned : 0;
    stats.dropped = lost > lost_before ? lost - lost_before : 0;
    stats.render = render;
    return stats;
}

usize StatsText(const ParticleStats& s, char* out, usize size)
{
    const int length = FormatTo(out, size,
                                "particles  %llu live, %llu spawned, %llu dropped\n"
                                "emitters   %u (%u GPU, %u CPU)\n"
                                "renderer   %u draws, %u GPU steps, %llu bytes uploaded\n"
                                "sorting    %u emitters, %llu particles",
                                static_cast<unsigned long long>(s.live), static_cast<unsigned long long>(s.spawned),
                                static_cast<unsigned long long>(s.dropped), s.emitters, s.gpu_emitters, s.cpu_emitters,
                                s.render.draws, s.render.gpu_steps,
                                static_cast<unsigned long long>(s.render.bytes_uploaded), s.render.sorted_draws,
                                static_cast<unsigned long long>(s.render.sorted_particles));
    return length > 0 ? static_cast<usize>(length) : 0;
}

}  // namespace vse::particles
