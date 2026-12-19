#include "particles/particle_cpu.h"

#include "containers/hash.h"
#include "cstr/mem_ops.h"
#include "log/assert.h"
#include "particles/particle_random.h"

namespace vse::particles
{

namespace
{

constexpr u64 kParticleNanosPerSecond = 1000000000ull;
constexpr u64 kParticleRateOne = 65536ull;  // the rate is carried in 1/65536 of a particle

u32 ParticleBits(f32 value)
{
    u32 bits = 0;
    MemCopy(&bits, &value, sizeof(bits));
    return bits;
}

void ParticleSpawn(CpuEmitterState* state, const EmitterDesc& desc)
{
    ParticleBuffer& b = state->buffer;
    const u32 slot = b.Slot(b.count);
    const u32 index = state->next_index;
    const u32 seed = desc.seed;
    const f32 life = Random::Range(seed, index, kStreamLifetime, desc.lifetime.min, desc.lifetime.max);
    const f32 speed = Random::Range(seed, index, kStreamSpeed, desc.speed.min, desc.speed.max);
    b.position_x[slot] = 0.0f;
    b.position_y[slot] = 0.0f;
    b.position_z[slot] = 0.0f;
    b.velocity_x[slot] = 0.0f;
    b.velocity_y[slot] = speed;
    b.velocity_z[slot] = 0.0f;
    b.age[slot] = 0.0f;
    b.lifetime[slot] = life;
    b.inv_lifetime[slot] = 1.0f / life;
    b.size[slot] = Random::Range(seed, index, kStreamSize, desc.size.min, desc.size.max);
    b.rotation[slot] = Random::Range(seed, index, kStreamRotation, desc.start_rotation.min, desc.start_rotation.max);
    b.angular_velocity[slot] = Random::Range(seed, index, kStreamAngularVelocity, desc.angular_velocity.min,
                                             desc.angular_velocity.max);
    b.colour_r[slot] = Random::Range(seed, index, kStreamColourR, desc.colour_min.r, desc.colour_max.r);
    b.colour_g[slot] = Random::Range(seed, index, kStreamColourG, desc.colour_min.g, desc.colour_max.g);
    b.colour_b[slot] = Random::Range(seed, index, kStreamColourB, desc.colour_min.b, desc.colour_max.b);
    b.colour_a[slot] = Random::Range(seed, index, kStreamColourA, desc.colour_min.a, desc.colour_max.a);
    b.spawn_index[slot] = index;
    b.flags[slot] = 0;
    ++b.count;
    ++state->next_index;
    ++state->stats.spawned;
}

}  // namespace

Status CpuEmitterState::Create(const EmitterDesc& desc, CpuEmitterState* out)
{
    ENGINE_ASSERT(out != nullptr, "CpuEmitterState::Create: null out");
    *out = CpuEmitterState();
    const Status valid = desc.Validate();
    if (valid != Status::Ok)
    {
        return valid;
    }
    return ParticleBuffer::Create(desc.capacity, &out->buffer);
}

void StepEmitter(CpuEmitterState* state, const EmitterDesc& desc, const StepParams& params)
{
    ENGINE_ASSERT(state != nullptr, "StepEmitter: null state");
    ENGINE_ASSERT(params.steps_per_second >= 10 && params.steps_per_second <= 240,
                  "StepEmitter: steps_per_second out of range");
    ParticleBuffer& b = state->buffer;
    const f32 dt = 1.0f / static_cast<f32>(params.steps_per_second);
    const f32 gx = params.gravity.x * dt;
    const f32 gy = params.gravity.y * dt;
    const f32 gz = params.gravity.z * dt;

    // Age and integrate: semi-implicit Euler, the velocity first, with the speed curve a factor on the base velocity.
    // The window is at most two runs of slots; each run is a plain loop over the arrays.
    f32* const age_a = b.age.Data();
    f32* const px = b.position_x.Data();
    f32* const py = b.position_y.Data();
    f32* const pz = b.position_z.Data();
    f32* const vx_a = b.velocity_x.Data();
    f32* const vy_a = b.velocity_y.Data();
    f32* const vz_a = b.velocity_z.Data();
    f32* const rot = b.rotation.Data();
    const f32* const life = b.lifetime.Data();
    const f32* const inv_life = b.inv_lifetime.Data();
    const f32* const spin = b.angular_velocity.Data();
    u8* const flag = b.flags.Data();
    const bool constant_speed = desc.speed_over_life.count == 0;
    const u32 run1 = b.first + b.count > b.capacity ? b.capacity - b.first : b.count;
    for (u32 run = 0; run < 2; ++run)
    {
        const u32 from = run == 0 ? b.first : 0;
        const u32 to = run == 0 ? b.first + run1 : b.count - run1;
        for (u32 s = from; s < to; ++s)
        {
            if ((flag[s] & kParticleDead) != 0)
            {
                continue;
            }
            const f32 age = age_a[s] + dt;
            age_a[s] = age;
            if (age >= life[s])
            {
                flag[s] = static_cast<u8>(flag[s] | kParticleDead);
                continue;
            }
            const f32 factor = constant_speed ? 1.0f : desc.speed_over_life.Evaluate(age * inv_life[s]);
            const f32 vx = vx_a[s] + gx;
            const f32 vy = vy_a[s] + gy;
            const f32 vz = vz_a[s] + gz;
            vx_a[s] = vx;
            vy_a[s] = vy;
            vz_a[s] = vz;
            px[s] += vx * factor * dt;
            py[s] += vy * factor * dt;
            pz[s] += vz * factor * dt;
            rot[s] += spin[s] * dt;
        }
    }

    // Retire from the front: the ring is in spawn order, so only the oldest can leave.
    while (b.count > 0 && (b.flags[b.first] & kParticleDead) != 0)
    {
        b.first = b.first + 1 == b.capacity ? 0 : b.first + 1;
        --b.count;
        ++state->stats.retired;
    }

    // Spawn: the rate in 1/65536 of a particle per second, carried exactly across steps.
    u64 rate = 0;
    if (desc.spawn.rate > 0.0f)
    {
        rate = static_cast<u64>(desc.spawn.rate * static_cast<f32>(kParticleRateOne) + 0.5f);
    }
    const u64 unit = kParticleRateOne * params.steps_per_second;
    state->spawn_carry += rate;
    const u64 due = state->spawn_carry / unit;
    state->spawn_carry -= due * unit;
    const u64 room = b.capacity - b.count;
    const u64 made = due < room ? due : room;
    for (u64 k = 0; k < made; ++k)
    {
        ParticleSpawn(state, desc);
    }
    state->stats.dropped += due - made;
    ++state->step;
}

u32 AdvanceEmitter(CpuEmitterState* state, const EmitterDesc& desc, const StepParams& params, u64 frame_nanos)
{
    ENGINE_ASSERT(state != nullptr, "AdvanceEmitter: null state");
    ENGINE_ASSERT(params.max_steps_per_update >= 1, "AdvanceEmitter: max_steps_per_update is 0");
    ENGINE_ASSERT(params.steps_per_second >= 10 && params.steps_per_second <= 240,
                  "AdvanceEmitter: steps_per_second out of range");
    const u64 sps = params.steps_per_second;
    const u64 limit = 0xFFFFFFFFFFFFFFFFull - state->clock_nanos;
    state->clock_nanos += frame_nanos < limit ? frame_nanos : limit;
    // Whole steps due by now: split the seconds so the product cannot overflow.
    const u64 whole = state->clock_nanos / kParticleNanosPerSecond;
    const u64 rest = state->clock_nanos % kParticleNanosPerSecond;
    const u64 target = whole * sps + rest * sps / kParticleNanosPerSecond;
    u64 due = target > state->step ? target - state->step : 0;
    if (due > params.max_steps_per_update)
    {
        const u64 skip = due - params.max_steps_per_update;
        state->step += skip;
        state->stats.skipped_steps += skip;
        due = params.max_steps_per_update;
    }
    for (u64 k = 0; k < due; ++k)
    {
        StepEmitter(state, desc, params);
    }
    return static_cast<u32>(due);
}

ParticleLook EvaluateLook(const EmitterDesc& desc, const ParticleBuffer& buffer, u32 slot)
{
    ENGINE_ASSERT(slot < buffer.capacity, "EvaluateLook: slot out of range");
    const f32 t = buffer.age[slot] * buffer.inv_lifetime[slot];
    const ParticleColour g = desc.colour_over_life.Evaluate(t);
    ParticleLook look;
    look.size = buffer.size[slot] * desc.size_over_life.Evaluate(t);
    look.colour.r = buffer.colour_r[slot] * g.r;
    look.colour.g = buffer.colour_g[slot] * g.g;
    look.colour.b = buffer.colour_b[slot] * g.b;
    look.colour.a = buffer.colour_a[slot] * g.a * desc.alpha_over_life.Evaluate(t);
    return look;
}

u64 StateHash(const CpuEmitterState& state)
{
    const ParticleBuffer& b = state.buffer;
    Fnv1a64Builder h;
    u32 alive = 0;
    for (u32 i = 0; i < b.count; ++i)
    {
        const u32 s = b.Slot(i);
        if ((b.flags[s] & kParticleDead) != 0)
        {
            continue;
        }
        ++alive;
        const f32* fields[12] = {b.position_x.Data(), b.position_y.Data(),       b.position_z.Data(),
                                 b.velocity_x.Data(), b.velocity_y.Data(),       b.velocity_z.Data(),
                                 b.age.Data(),        b.lifetime.Data(),         b.size.Data(),
                                 b.rotation.Data(),   b.angular_velocity.Data(), b.colour_r.Data()};
        for (u32 f = 0; f < 12; f += 2)
        {
            h.AddU64Bytes(static_cast<u64>(ParticleBits(fields[f][s])) |
                          (static_cast<u64>(ParticleBits(fields[f + 1][s])) << 32));
        }
        h.AddU64Bytes(static_cast<u64>(ParticleBits(b.colour_g[s])) |
                      (static_cast<u64>(ParticleBits(b.colour_b[s])) << 32));
        h.AddU64Bytes(static_cast<u64>(ParticleBits(b.colour_a[s])) | (static_cast<u64>(b.spawn_index[s]) << 32));
    }
    h.AddU64Bytes(alive);
    return h.Value();
}

}  // namespace vse::particles
