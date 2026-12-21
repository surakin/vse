#include "particles/particle_cpu.h"

#include "containers/hash.h"
#include "cstr/mem_ops.h"
#include "log/assert.h"
#include "particles/particle_force.h"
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

// Remembers where a particle is as sample `k` of its trail.
void ParticleTrailSample(ParticleBuffer* b, u32 slot, u32 k)
{
    const u32 at = (k % b->trail_points) * b->capacity + slot;
    b->trail_x[at] = b->position_x[slot];
    b->trail_y[at] = b->position_y[slot];
    b->trail_z[at] = b->position_z[slot];
}

void ParticleRaise(const ParticleBuffer& b, const StepParams& params, ParticleEventKind kind, u32 s)
{
    if (params.events == nullptr || (params.event_mask & ParticleEventBit(kind)) == 0)
    {
        return;
    }
    ParticleStepEvent e;
    e.kind = kind;
    e.position = Vec3(b.position_x[s], b.position_y[s], b.position_z[s]);
    e.velocity = Vec3(b.velocity_x[s], b.velocity_y[s], b.velocity_z[s]);
    e.colour = {b.colour_r[s], b.colour_g[s], b.colour_b[s], b.colour_a[s]};
    e.spawn_index = b.spawn_index[s];
    params.events->Push(e);
}

void ParticleSpawn(CpuEmitterState* state, const EmitterDesc& desc, const StepParams& params,
                   const SpawnTrigger* trigger = nullptr)
{
    ParticleBuffer& b = state->buffer;
    const u32 slot = b.Slot(b.count);
    const u32 index = state->next_index;
    const u32 seed = desc.seed;
    const f32 life = Random::Range(seed, index, kStreamLifetime, desc.lifetime.min, desc.lifetime.max);
    const f32 speed = Random::Range(seed, index, kStreamSpeed, desc.speed.min, desc.speed.max);
    const ShapeSample shape = SampleShape(desc, index, &state->surface);
    // A world-space particle starts where the emitter is and takes a share of its velocity; a local one starts in the
    // emitter's frame and moves with it.
    const bool world = desc.space == SimulationSpace::World;
    Vec3 origin = world ? params.emitter_position : Vec3(0.0f, 0.0f, 0.0f);
    Vec3 inherited = world ? params.emitter_velocity * desc.inherit_velocity : Vec3(0.0f, 0.0f, 0.0f);
    if (trigger != nullptr)
    {
        origin = trigger->position;
        inherited = trigger->velocity;
    }
    b.position_x[slot] = origin.x + shape.position.x;
    b.position_y[slot] = origin.y + shape.position.y;
    b.position_z[slot] = origin.z + shape.position.z;
    b.velocity_x[slot] = shape.direction.x * speed + inherited.x;
    b.velocity_y[slot] = shape.direction.y * speed + inherited.y;
    b.velocity_z[slot] = shape.direction.z * speed + inherited.z;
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
    if (trigger != nullptr && trigger->use_colour)
    {
        b.colour_r[slot] = trigger->colour.r;
        b.colour_g[slot] = trigger->colour.g;
        b.colour_b[slot] = trigger->colour.b;
        b.colour_a[slot] = trigger->colour.a;
    }
    b.spawn_index[slot] = index;
    b.flags[slot] = 0;
    if (b.trail_points > 0)
    {
        b.ticks[slot] = 0;
        ParticleTrailSample(&b, slot, 0);
    }
    ++b.count;
    ++state->next_index;
    ++state->stats.spawned;
    ParticleRaise(b, params, ParticleEventKind::Birth, slot);
}

// Notes the segment a particle moved along, for the collision query: from where it was to where it is, lengthened by
// the particle's radius so that its surface, not its centre, touches.
void ParticleAddSegment(CpuEmitterState* state, u32 slot, f32 ox, f32 oy, f32 oz, f32 nx, f32 ny, f32 nz)
{
    const f32 dx = nx - ox;
    const f32 dy = ny - oy;
    const f32 dz = nz - oz;
    const f32 length = Sqrt(dx * dx + dy * dy + dz * dz);
    if (!(length > 1.0e-9f))
    {
        return;  // it did not move (a NaN too): nothing to hit
    }
    const f32 extend = state->collision_radius / length;
    CollisionSegment& seg = state->segments[state->segment_count];
    seg.from = Vec3(ox, oy, oz);
    seg.to = Vec3(nx + dx * extend, ny + dy * extend, nz + dz * extend);
    state->segment_slot[state->segment_count] = slot;
    ++state->segment_count;
}

bool ParticleHitValid(const CollisionHit& h)
{
    const f32 n2 = h.normal.x * h.normal.x + h.normal.y * h.normal.y + h.normal.z * h.normal.z;
    return IsFinite(h.fraction) && h.fraction >= 0.0f && h.fraction <= 1.0f && IsFinite(h.point.x) &&
           IsFinite(h.point.y) && IsFinite(h.point.z) && IsFinite(n2) && n2 >= 0.25f && n2 <= 4.0f;
}

// Asks the worlds about the step's segments in one batch each, and answers the hits in particle order.
void ParticleCollide(CpuEmitterState* state, const EmitterDesc& desc, const StepParams& params)
{
    const u32 n = state->segment_count;
    if (n == 0)
    {
        return;
    }
    ParticleBuffer& b = state->buffer;
    const CollisionDesc& c = desc.collision;
    for (u32 i = 0; i < n; ++i)
    {
        state->hits[i] = CollisionHit();
        state->world_hits[i] = CollisionHit();
    }
    if (params.planes != nullptr)
    {
        params.planes->RaycastBatch(state->segments.Data(), n, state->hits.Data());
    }
    if (c.mode == CollisionMode::World && params.world != nullptr)
    {
        params.world->RaycastBatch(state->segments.Data(), n, state->world_hits.Data());
    }
    const f32 skin = c.radius + 1.0e-4f;
    for (u32 i = 0; i < n; ++i)
    {
        const CollisionHit& a = state->hits[i];
        const CollisionHit& w = state->world_hits[i];
        if (!a.hit && !w.hit)
        {
            continue;
        }
        const u32 s = state->segment_slot[i];
        // The nearer answer wins; an answer that is not a number kills the particle.
        const bool a_ok = a.hit && ParticleHitValid(a);
        const bool w_ok = w.hit && ParticleHitValid(w);
        ++state->stats.collisions;
        if ((a.hit && !a_ok) || (w.hit && !w_ok))
        {
            b.flags[s] = static_cast<u8>(b.flags[s] | kParticleDead);
            ++state->stats.bad_hits;
            ++state->stats.collision_kills;
            continue;
        }
        const CollisionHit& h = (a_ok && (!w_ok || a.fraction <= w.fraction)) ? a : w;
        // The event is where it touched, with the velocity it arrived with.
        if (params.events != nullptr && (params.event_mask & ParticleEventBit(ParticleEventKind::Collision)) != 0)
        {
            ParticleRaise(b, params, ParticleEventKind::Collision, s);
            ParticleStepEvent& noted = (*params.events)[params.events->Size() - 1];
            noted.position = h.inside ? noted.position : h.point;
        }
        // A hit uses up some of the lifetime, whatever the response.
        b.age[s] += c.lifetime_loss * b.lifetime[s];
        if (h.inside || c.response == CollisionResponse::Kill || b.age[s] >= b.lifetime[s])
        {
            b.flags[s] = static_cast<u8>(b.flags[s] | kParticleDead);
            ++state->stats.collision_kills;
            ParticleRaise(b, params, ParticleEventKind::Death, s);
            continue;
        }
        const f32 nl = Sqrt(h.normal.x * h.normal.x + h.normal.y * h.normal.y + h.normal.z * h.normal.z);
        const f32 nx = h.normal.x / nl;
        const f32 ny = h.normal.y / nl;
        const f32 nz = h.normal.z / nl;
        b.position_x[s] = h.point.x + nx * skin;
        b.position_y[s] = h.point.y + ny * skin;
        b.position_z[s] = h.point.z + nz * skin;
        if (c.response == CollisionResponse::Stick)
        {
            b.velocity_x[s] = 0.0f;
            b.velocity_y[s] = 0.0f;
            b.velocity_z[s] = 0.0f;
            b.flags[s] = static_cast<u8>(b.flags[s] | kParticleStuck);
            continue;
        }
        // Bounce: the part of the velocity along the normal turns round and keeps the restitution; the rest keeps
        // what the friction leaves. A particle already moving away from the surface is left alone.
        const f32 vn = b.velocity_x[s] * nx + b.velocity_y[s] * ny + b.velocity_z[s] * nz;
        if (vn < 0.0f)
        {
            const f32 keep = 1.0f - c.friction;
            const f32 tx = b.velocity_x[s] - nx * vn;
            const f32 ty = b.velocity_y[s] - ny * vn;
            const f32 tz = b.velocity_z[s] - nz * vn;
            const f32 away = -vn * c.restitution;
            b.velocity_x[s] = tx * keep + nx * away;
            b.velocity_y[s] = ty * keep + ny * away;
            b.velocity_z[s] = tz * keep + nz * away;
        }
    }
}

// A time in seconds as a whole number of steps, rounded to the nearest: the schedule runs on steps, so it is exact.
u64 ParticleSteps(f32 seconds, u32 steps_per_second)
{
    return static_cast<u64>(seconds * static_cast<f32>(steps_per_second) + 0.5f);
}

// The particles of the bursts that fire at this step, and whether the emitter is emitting at all.
u64 ParticleBurstCount(const CpuEmitterState& state, const EmitterDesc& desc, u32 steps_per_second, bool* active)
{
    *active = false;
    const SpawnDesc& spawn = desc.spawn;
    const u64 delay = ParticleSteps(spawn.start_delay, steps_per_second);
    const u64 clock = state.step + (state.delay_skipped ? delay : 0);
    if (clock < delay)
    {
        return 0;
    }
    const u64 phase = clock - delay;
    u64 duration = ParticleSteps(spawn.duration, steps_per_second);
    if (duration == 0)
    {
        duration = 1;
    }
    if (!spawn.looping && phase >= duration)
    {
        return 0;
    }
    *active = true;
    const u64 in_loop = phase % duration;
    u64 count = 0;
    for (u32 k = 0; k < spawn.burst_count; ++k)
    {
        const BurstDesc& burst = spawn.bursts[k];
        u64 at = ParticleSteps(burst.time, steps_per_second);
        if (at >= duration)
        {
            at = duration - 1;  // a time that rounds up to the loop's end still fires, on its last step
        }
        if (in_loop < at)
        {
            continue;
        }
        const u64 since = in_loop - at;
        if (since == 0)
        {
            count += burst.count;
        }
        else if (burst.repeats > 0)
        {
            u64 interval = ParticleSteps(burst.interval, steps_per_second);
            if (interval == 0)
            {
                interval = 1;
            }
            if (since % interval == 0 && since / interval <= burst.repeats)
            {
                count += burst.count;
            }
        }
    }
    return count;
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
    const Status made = ParticleBuffer::Create(desc.capacity, &out->buffer, desc.trail.points);
    if (made != Status::Ok || desc.collision.mode == CollisionMode::Off)
    {
        return made;
    }
    // The query's arrays are sized once, so a step never allocates.
    if (!out->segments.TryResize(desc.capacity) || !out->hits.TryResize(desc.capacity) ||
        !out->world_hits.TryResize(desc.capacity) || !out->segment_slot.TryResize(desc.capacity))
    {
        *out = CpuEmitterState();
        return Status::Budget;
    }
    return Status::Ok;
}

u64 ScheduleSpawns(CpuEmitterState* state, const EmitterDesc& desc, const StepParams& params)
{
    ENGINE_ASSERT(state != nullptr, "ScheduleSpawns: null state");
    // The schedule says which bursts fire and whether the rate runs; the rate is carried in 1/65536 of a particle per
    // second, exactly across steps.
    bool active = false;
    u64 due = ParticleBurstCount(*state, desc, params.steps_per_second, &active);
    if (!params.spawn_enabled)
    {
        due = 0;
        active = false;
    }
    if (active)
    {
        u64 rate = 0;
        if (desc.spawn.rate > 0.0f)
        {
            rate = static_cast<u64>(desc.spawn.rate * params.spawn_scale * static_cast<f32>(kParticleRateOne) + 0.5f);
        }
        const u64 unit = kParticleRateOne * params.steps_per_second;
        state->spawn_carry += rate;
        const u64 whole = state->spawn_carry / unit;
        state->spawn_carry -= whole * unit;
        due += whole;
    }
    due += state->pending_burst;
    state->pending_burst = 0;
    if (params.throttled)
    {
        state->stats.throttled += due;
        due = 0;
    }
    return due;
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

    // Pass 1: age the particles, flag the dead and apply the stepper's gravity to the velocity. The window is at most
    // two runs of slots; each run is a plain loop over the arrays.
    f32* const age_a = b.age.Data();
    f32* const vx_a = b.velocity_x.Data();
    f32* const vy_a = b.velocity_y.Data();
    f32* const vz_a = b.velocity_z.Data();
    const f32* const life = b.lifetime.Data();
    u8* const flag = b.flags.Data();
    const u32 run1 = b.first + b.count > b.capacity ? b.capacity - b.first : b.count;
    const u32 run_from[2] = {b.first, 0};
    const u32 run_to[2] = {b.first + run1, b.count - run1};
    for (u32 run = 0; run < 2; ++run)
    {
        for (u32 s = run_from[run]; s < run_to[run]; ++s)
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
                ParticleRaise(b, params, ParticleEventKind::Death, s);
                continue;
            }
            if ((flag[s] & kParticleStuck) != 0)
            {
                continue;
            }
            vx_a[s] += gx;
            vy_a[s] += gy;
            vz_a[s] += gz;
        }
    }

    // Pass 2: the forces, in the order they are listed; the kind is decided once per force and run, not per particle.
    const f32 time = static_cast<f32>(state->step) * dt;
    const Vec3 force_origin = desc.space == SimulationSpace::World ? params.emitter_position : Vec3(0.0f, 0.0f, 0.0f);
    for (u32 k = 0; k < desc.force_count; ++k)
    {
        for (u32 run = 0; run < 2; ++run)
        {
            ApplyForce(desc.forces[k], desc.seed, dt, time, &b, run_from[run], run_to[run], force_origin);
        }
    }

    // Pass 3: move. The speed curve is a factor on the velocity, the rotation curve one on the rotation rate.
    f32* const px = b.position_x.Data();
    f32* const py = b.position_y.Data();
    f32* const pz = b.position_z.Data();
    f32* const rot = b.rotation.Data();
    const f32* const inv_life = b.inv_lifetime.Data();
    const f32* const spin = b.angular_velocity.Data();
    const bool constant_speed = desc.speed_over_life.count == 0;
    const bool constant_spin = desc.rotation_over_life.count == 0;
    const bool collide = desc.collision.mode != CollisionMode::Off;
    ENGINE_ASSERT(!collide || state->segments.Size() >= b.capacity,
                  "StepEmitter: the state was made for a description without collision");
    state->segment_count = 0;
    state->collision_radius = desc.collision.radius;
    for (u32 run = 0; run < 2; ++run)
    {
        for (u32 s = run_from[run]; s < run_to[run]; ++s)
        {
            if ((flag[s] & (kParticleDead | kParticleStuck)) != 0)
            {
                continue;
            }
            const f32 t = age_a[s] * inv_life[s];
            const f32 factor = constant_speed ? 1.0f : desc.speed_over_life.Evaluate(t);
            const f32 spin_factor = constant_spin ? 1.0f : desc.rotation_over_life.Evaluate(t);
            const f32 ox = px[s];
            const f32 oy = py[s];
            const f32 oz = pz[s];
            px[s] += vx_a[s] * factor * dt;
            py[s] += vy_a[s] * factor * dt;
            pz[s] += vz_a[s] * factor * dt;
            rot[s] += spin[s] * spin_factor * dt;
            if (collide)
            {
                ParticleAddSegment(state, s, ox, oy, oz, px[s], py[s], pz[s]);
            }
        }
    }

    if (collide)
    {
        ParticleCollide(state, desc, params);
    }

    // The trail: every particle still alive counts the step and, on a multiple of the stride, remembers where it is
    // (after the collision, so the trail follows a bounce). A stuck one goes on, so its tail catches up with it.
    if (b.trail_points > 0)
    {
        b.trail_stride = TrailStride(desc.trail, params.steps_per_second);
        for (u32 i = 0; i < b.count; ++i)
        {
            const u32 s = b.Slot(i);
            if ((flag[s] & kParticleDead) != 0)
            {
                continue;
            }
            const u32 ticks = ++b.ticks[s];
            if (ticks % b.trail_stride == 0)
            {
                ParticleTrailSample(&b, s, ticks / b.trail_stride);
            }
        }
    }

    // Retire from the front: the ring is in spawn order, so only the oldest can leave.
    while (b.count > 0 && (b.flags[b.first] & kParticleDead) != 0)
    {
        b.first = b.first + 1 == b.capacity ? 0 : b.first + 1;
        --b.count;
        ++state->stats.retired;
    }

    // Spawn: what the schedule asks for, or what a replay says.
    const u64 due = params.forced_spawn != kScheduleSpawns ? params.forced_spawn : ScheduleSpawns(state, desc, params);
    const u64 room = b.capacity - b.count;
    const u64 made = due < room ? due : room;
    for (u64 k = 0; k < made; ++k)
    {
        ParticleSpawn(state, desc, params);
    }
    state->stats.dropped += due - made;
    // What a parent's events ask for, in their order.
    for (const SpawnTrigger& trigger : params.triggers)
    {
        for (u32 k = 0; k < trigger.count; ++k)
        {
            if (b.count >= b.capacity)
            {
                ++state->stats.dropped;
                continue;
            }
            if (params.throttled)
            {
                ++state->stats.throttled;
                continue;
            }
            // Each particle asked for has an index of its own, born or not: the draw is keyed on it.
            if (Random::Unit(desc.seed, state->next_index, kStreamSubEmitter) >= trigger.probability)
            {
                ++state->next_index;
                continue;
            }
            ParticleSpawn(state, desc, params, &trigger);
        }
    }
    ++state->step;
}

u32 BeginPrewarm(CpuEmitterState* state, const EmitterDesc& desc, const StepParams& params, u32 max_steps)
{
    ENGINE_ASSERT(state != nullptr, "BeginPrewarm: null state");
    ENGINE_ASSERT(params.steps_per_second >= 10 && params.steps_per_second <= 240,
                  "BeginPrewarm: steps_per_second out of range");
    ENGINE_ASSERT(state->step == 0, "BeginPrewarm: the emitter has run already");
    if (!desc.spawn.prewarm || max_steps == 0)
    {
        return 0;
    }
    state->delay_skipped = true;
    const u64 steps = ParticleSteps(desc.lifetime.max, params.steps_per_second) + 1;
    return steps > max_steps ? max_steps : static_cast<u32>(steps);
}

void EndPrewarm(CpuEmitterState* state, u32 steps_per_second)
{
    ENGINE_ASSERT(state != nullptr && steps_per_second > 0, "EndPrewarm: bad arguments");
    const u64 sps = steps_per_second;
    const u64 covered = (state->step * kParticleNanosPerSecond + sps - 1) / sps;
    if (state->clock_nanos < covered)
    {
        state->clock_nanos = covered;
    }
}

u32 PrewarmEmitter(CpuEmitterState* state, const EmitterDesc& desc, const StepParams& params, u32 max_steps)
{
    const u32 steps = BeginPrewarm(state, desc, params, max_steps);
    for (u32 k = 0; k < steps; ++k)
    {
        StepEmitter(state, desc, params);
    }
    if (steps > 0)
    {
        EndPrewarm(state, params.steps_per_second);
    }
    return steps;
}

u32 TakeDueSteps(CpuEmitterState* state, const StepParams& params, u64 frame_nanos)
{
    ENGINE_ASSERT(state != nullptr, "TakeDueSteps: null state");
    ENGINE_ASSERT(params.max_steps_per_update >= 1, "TakeDueSteps: max_steps_per_update is 0");
    ENGINE_ASSERT(params.steps_per_second >= 10 && params.steps_per_second <= 240,
                  "TakeDueSteps: steps_per_second out of range");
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
    return static_cast<u32>(due);
}

u32 AdvanceEmitter(CpuEmitterState* state, const EmitterDesc& desc, const StepParams& params, u64 frame_nanos)
{
    const u32 due = TakeDueSteps(state, params, frame_nanos);
    for (u32 k = 0; k < due; ++k)
    {
        StepEmitter(state, desc, params);
    }
    return due;
}

ParticleLook EvaluateLook(const EmitterDesc& desc, const ParticleBuffer& buffer, u32 slot)
{
    ENGINE_ASSERT(slot < buffer.capacity, "EvaluateLook: slot out of range");
    const f32 t = buffer.age[slot] * buffer.inv_lifetime[slot];
    const ParticleColour g = desc.colour_over_life.Evaluate(t);
    ParticleLook look;
    look.size = buffer.size[slot] * desc.size_over_life.Evaluate(t);
    look.size_y = look.size * desc.size_y_over_life.Evaluate(t);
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
        if ((b.flags[s] & kParticleStuck) != 0)
        {
            h.AddU64Bytes(0x5354554bull);  // a stuck particle evolves differently from a stalled one
        }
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
        if (b.trail_points > 0 && b.trail_stride > 0)
        {
            // The samples that exist: the newest `trail_points` of birth plus one per stride.
            const u32 newest = b.ticks[s] / b.trail_stride;
            const u32 kept = newest < b.trail_points ? newest + 1 : b.trail_points;
            h.AddU64Bytes(b.ticks[s]);
            for (u32 k = newest + 1 - kept; k <= newest; ++k)
            {
                const u32 at = (k % b.trail_points) * b.capacity + s;
                h.AddU64Bytes(static_cast<u64>(ParticleBits(b.trail_x[at])) |
                              (static_cast<u64>(ParticleBits(b.trail_y[at])) << 32));
                h.AddU64Bytes(ParticleBits(b.trail_z[at]));
            }
        }
    }
    h.AddU64Bytes(alive);
    return h.Value();
}

}  // namespace vse::particles
