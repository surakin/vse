#include "particles/particle_force.h"

#include "lang/scalar.h"
#include "log/assert.h"
#include "particles/particle_random.h"
#include "particles/particle_shape.h"

namespace vse::particles
{

namespace
{

constexpr f32 kParticleEpsilon = 1.0e-6f;
constexpr f32 kParticleCoordLimit = 1.0e6f;

f32 ParticleFade(f32 t)
{
    return t * t * (3.0f - 2.0f * t);
}

f32 ParticleLattice(u32 seed, u32 field, i32 x, i32 y, i32 z)
{
    const u32 point = static_cast<u32>(x) * 73856093u ^ static_cast<u32>(y) * 19349663u ^
                      static_cast<u32>(z) * 83492791u;
    return static_cast<f32>(Random::U32(seed, point, field) >> 8) * (2.0f / 16777216.0f) - 1.0f;
}

f32 ParticleClamp(f32 v)
{
    return (v > -kParticleCoordLimit && v < kParticleCoordLimit) ? v : 0.0f;
}

f32 ParticleMin(f32 a, f32 b)
{
    return a < b ? a : b;
}

f32 ParticleMax(f32 a, f32 b)
{
    return a > b ? a : b;
}

}  // namespace

f32 ValueNoise(u32 seed, u32 field, f32 x, f32 y, f32 z)
{
    x = ParticleClamp(x);
    y = ParticleClamp(y);
    z = ParticleClamp(z);
    const f32 fx = Floor(x);
    const f32 fy = Floor(y);
    const f32 fz = Floor(z);
    const i32 ix = static_cast<i32>(fx);
    const i32 iy = static_cast<i32>(fy);
    const i32 iz = static_cast<i32>(fz);
    const f32 u = ParticleFade(x - fx);
    const f32 v = ParticleFade(y - fy);
    const f32 w = ParticleFade(z - fz);
    const f32 c000 = ParticleLattice(seed, field, ix, iy, iz);
    const f32 c100 = ParticleLattice(seed, field, ix + 1, iy, iz);
    const f32 c010 = ParticleLattice(seed, field, ix, iy + 1, iz);
    const f32 c110 = ParticleLattice(seed, field, ix + 1, iy + 1, iz);
    const f32 c001 = ParticleLattice(seed, field, ix, iy, iz + 1);
    const f32 c101 = ParticleLattice(seed, field, ix + 1, iy, iz + 1);
    const f32 c011 = ParticleLattice(seed, field, ix, iy + 1, iz + 1);
    const f32 c111 = ParticleLattice(seed, field, ix + 1, iy + 1, iz + 1);
    const f32 x00 = c000 + (c100 - c000) * u;
    const f32 x10 = c010 + (c110 - c010) * u;
    const f32 x01 = c001 + (c101 - c001) * u;
    const f32 x11 = c011 + (c111 - c011) * u;
    const f32 y0 = x00 + (x10 - x00) * v;
    const f32 y1 = x01 + (x11 - x01) * v;
    return y0 + (y1 - y0) * w;
}

Vec3 CurlNoise(u32 seed, f32 x, f32 y, f32 z)
{
    constexpr f32 h = 0.125f;
    constexpr f32 inv = 1.0f / (2.0f * h);
    const f32 dz1_dy = (ValueNoise(seed, 2, x, y + h, z) - ValueNoise(seed, 2, x, y - h, z)) * inv;
    const f32 dy1_dz = (ValueNoise(seed, 1, x, y, z + h) - ValueNoise(seed, 1, x, y, z - h)) * inv;
    const f32 dx_dz = (ValueNoise(seed, 0, x, y, z + h) - ValueNoise(seed, 0, x, y, z - h)) * inv;
    const f32 dz_dx = (ValueNoise(seed, 2, x + h, y, z) - ValueNoise(seed, 2, x - h, y, z)) * inv;
    const f32 dy_dx = (ValueNoise(seed, 1, x + h, y, z) - ValueNoise(seed, 1, x - h, y, z)) * inv;
    const f32 dx_dy = (ValueNoise(seed, 0, x, y + h, z) - ValueNoise(seed, 0, x, y - h, z)) * inv;
    return Vec3(dz1_dy - dy1_dz, dx_dz - dz_dx, dy_dx - dx_dy);
}

void ApplyForce(const ForceDesc& force, u32 seed, f32 dt, f32 time, ParticleBuffer* buffer, u32 from, u32 to,
                Vec3 origin_offset)
{
    ENGINE_ASSERT(buffer != nullptr && to <= buffer->capacity, "ApplyForce: bad range");
    f32* const px = buffer->position_x.Data();
    f32* const py = buffer->position_y.Data();
    f32* const pz = buffer->position_z.Data();
    f32* const vx = buffer->velocity_x.Data();
    f32* const vy = buffer->velocity_y.Data();
    f32* const vz = buffer->velocity_z.Data();
    const u8* const flag = buffer->flags.Data();
    const Vec3 centre(force.origin.x + origin_offset.x, force.origin.y + origin_offset.y,
                      force.origin.z + origin_offset.z);
    switch (force.kind)
    {
    case ForceKind::Gravity:
    {
        const f32 gx = force.vector.x * force.strength * dt;
        const f32 gy = force.vector.y * force.strength * dt;
        const f32 gz = force.vector.z * force.strength * dt;
        for (u32 s = from; s < to; ++s)
        {
            if ((flag[s] & (kParticleDead | kParticleStuck)) != 0)
            {
                continue;
            }
            vx[s] += gx;
            vy[s] += gy;
            vz[s] += gz;
        }
        break;
    }
    case ForceKind::Drag:
    {
        // The fraction of the velocity lost is capped at all of it, so a large coefficient stops a particle and never
        // reverses it.
        const f32 linear = force.strength * dt;
        const f32 quadratic = force.quadratic * dt;
        for (u32 s = from; s < to; ++s)
        {
            if ((flag[s] & (kParticleDead | kParticleStuck)) != 0)
            {
                continue;
            }
            f32 k = linear;
            if (quadratic > 0.0f)
            {
                k += quadratic * Sqrt(vx[s] * vx[s] + vy[s] * vy[s] + vz[s] * vz[s]);
            }
            const f32 keep = ParticleMin(1.0f, ParticleMax(0.0f, 1.0f - k));
            vx[s] *= keep;
            vy[s] *= keep;
            vz[s] *= keep;
        }
        break;
    }
    case ForceKind::Wind:
    {
        f32 sine = 0.0f;
        f32 cosine = 0.0f;
        SinCosTurn(time * force.frequency, &sine, &cosine);
        const f32 gust = 1.0f + force.rate * sine;
        const f32 wx = force.vector.x * gust;
        const f32 wy = force.vector.y * gust;
        const f32 wz = force.vector.z * gust;
        const f32 k = ParticleMin(1.0f, ParticleMax(0.0f, force.strength * dt));
        for (u32 s = from; s < to; ++s)
        {
            if ((flag[s] & (kParticleDead | kParticleStuck)) != 0)
            {
                continue;
            }
            vx[s] += (wx - vx[s]) * k;
            vy[s] += (wy - vy[s]) * k;
            vz[s] += (wz - vz[s]) * k;
        }
        break;
    }
    case ForceKind::Attractor:
    {
        const f32 r2 = force.radius * force.radius;
        const f32 gain = force.strength * dt;
        for (u32 s = from; s < to; ++s)
        {
            if ((flag[s] & (kParticleDead | kParticleStuck)) != 0)
            {
                continue;
            }
            const f32 dx = centre.x - px[s];
            const f32 dy = centre.y - py[s];
            const f32 dz = centre.z - pz[s];
            const f32 d2 = dx * dx + dy * dy + dz * dz + kParticleEpsilon;
            const f32 scale = gain * (r2 / (r2 + d2)) / Sqrt(d2);
            vx[s] += dx * scale;
            vy[s] += dy * scale;
            vz[s] += dz * scale;
        }
        break;
    }
    case ForceKind::Radial:
    {
        const f32 gain = force.strength * dt;
        const f32 inv_radius = 1.0f / force.radius;
        for (u32 s = from; s < to; ++s)
        {
            if ((flag[s] & (kParticleDead | kParticleStuck)) != 0)
            {
                continue;
            }
            const f32 dx = px[s] - centre.x;
            const f32 dy = py[s] - centre.y;
            const f32 dz = pz[s] - centre.z;
            const f32 length = Sqrt(dx * dx + dy * dy + dz * dz + kParticleEpsilon);
            const f32 fall = ParticleMax(0.0f, 1.0f - length * inv_radius);
            const f32 scale = gain * fall / length;
            vx[s] += dx * scale;
            vy[s] += dy * scale;
            vz[s] += dz * scale;
        }
        break;
    }
    case ForceKind::Vortex:
    {
        const f32 axis_length = Sqrt(force.vector.x * force.vector.x + force.vector.y * force.vector.y +
                                     force.vector.z * force.vector.z);
        const f32 ax = force.vector.x / axis_length;
        const f32 ay = force.vector.y / axis_length;
        const f32 az = force.vector.z / axis_length;
        const f32 r2 = force.radius * force.radius;
        const f32 k = ParticleMin(1.0f, force.rate * dt);
        for (u32 s = from; s < to; ++s)
        {
            if ((flag[s] & (kParticleDead | kParticleStuck)) != 0)
            {
                continue;
            }
            const f32 rx = px[s] - centre.x;
            const f32 ry = py[s] - centre.y;
            const f32 rz = pz[s] - centre.z;
            const f32 along = rx * ax + ry * ay + rz * az;
            const f32 qx = rx - ax * along;
            const f32 qy = ry - ay * along;
            const f32 qz = rz - az * along;
            const f32 q2 = qx * qx + qy * qy + qz * qz + kParticleEpsilon;
            const f32 inv = 1.0f / Sqrt(q2);
            // The tangent: the axis crossed with the offset from it, as a unit vector.
            const f32 tx = (ay * qz - az * qy) * inv;
            const f32 ty = (az * qx - ax * qz) * inv;
            const f32 tz = (ax * qy - ay * qx) * inv;
            // The velocity across the axis is pulled to the swirl; the velocity along it is left alone.
            const f32 speed_along = vx[s] * ax + vy[s] * ay + vz[s] * az;
            const f32 target = force.strength * (r2 / (r2 + q2));
            vx[s] += (tx * target - (vx[s] - ax * speed_along)) * k;
            vy[s] += (ty * target - (vy[s] - ay * speed_along)) * k;
            vz[s] += (tz * target - (vz[s] - az * speed_along)) * k;
        }
        break;
    }
    case ForceKind::Noise:
    {
        const f32 sx = force.vector.x * time;
        const f32 sy = force.vector.y * time;
        const f32 sz = force.vector.z * time;
        const f32 gain = force.strength * dt;
        for (u32 s = from; s < to; ++s)
        {
            if ((flag[s] & (kParticleDead | kParticleStuck)) != 0)
            {
                continue;
            }
            const Vec3 curl = CurlNoise(seed, px[s] * force.frequency + sx, py[s] * force.frequency + sy,
                                        pz[s] * force.frequency + sz);
            vx[s] += curl.x * gain;
            vy[s] += curl.y * gain;
            vz[s] += curl.z * gain;
        }
        break;
    }
    }
}

}  // namespace vse::particles
