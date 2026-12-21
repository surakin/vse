#include "particles/particle_buffer.h"

#include "lang/utility.h"
#include "log/assert.h"

namespace vse::particles
{

namespace
{

template <typename T> bool ParticleSizeArray(Vector<T>* array, u32 capacity)
{
    return array->TryResize(capacity);
}

}  // namespace

Status ParticleBuffer::Create(u32 capacity, ParticleBuffer* out, u32 trail_points)
{
    ENGINE_ASSERT(out != nullptr, "ParticleBuffer::Create: null out");
    *out = ParticleBuffer();
    if (capacity == 0 || capacity > kMaxEmitterParticles || trail_points > kMaxTrailPoints)
    {
        return Status::InvalidParam;
    }
    ParticleBuffer b;
    const bool ok = ParticleSizeArray(&b.position_x, capacity) && ParticleSizeArray(&b.position_y, capacity) &&
                    ParticleSizeArray(&b.position_z, capacity) && ParticleSizeArray(&b.velocity_x, capacity) &&
                    ParticleSizeArray(&b.velocity_y, capacity) && ParticleSizeArray(&b.velocity_z, capacity) &&
                    ParticleSizeArray(&b.age, capacity) && ParticleSizeArray(&b.lifetime, capacity) &&
                    ParticleSizeArray(&b.inv_lifetime, capacity) && ParticleSizeArray(&b.size, capacity) &&
                    ParticleSizeArray(&b.rotation, capacity) && ParticleSizeArray(&b.angular_velocity, capacity) &&
                    ParticleSizeArray(&b.colour_r, capacity) && ParticleSizeArray(&b.colour_g, capacity) &&
                    ParticleSizeArray(&b.colour_b, capacity) && ParticleSizeArray(&b.colour_a, capacity) &&
                    ParticleSizeArray(&b.spawn_index, capacity) && ParticleSizeArray(&b.flags, capacity);
    const u32 samples = capacity * trail_points;  // at most 2^20 * 32
    if (!ok ||
        (trail_points > 0 && !(ParticleSizeArray(&b.ticks, capacity) && ParticleSizeArray(&b.trail_x, samples) &&
                               ParticleSizeArray(&b.trail_y, samples) && ParticleSizeArray(&b.trail_z, samples))))
    {
        return Status::Budget;
    }
    b.trail_points = trail_points;
    b.capacity = capacity;
    *out = Move(b);
    return Status::Ok;
}

u32 ParticleBuffer::LiveCount() const
{
    u32 live = 0;
    for (u32 i = 0; i < count; ++i)
    {
        if ((flags[Slot(i)] & kParticleDead) == 0)
        {
            ++live;
        }
    }
    return live;
}

}  // namespace vse::particles
