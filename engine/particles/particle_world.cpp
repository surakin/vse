#include "particles/particle_world.h"

#include "algorithm.h"
#include "containers/hash.h"
#include "lang/scalar.h"
#include "jobs/parallel_for.h"
#include "log/assert.h"

namespace vse::particles
{

namespace
{

bool WorldFinite(const Vec3& v)
{
    return IsFinite(v.x) && IsFinite(v.y) && IsFinite(v.z);
}

}  // namespace

struct ParticleWorld::StepJob
{
    ParticleWorld* world;
    u64 frame_nanos;
    StepParams base;
};

ParticleWorld::ParticleWorld(const ParticleConfig& config, jobs::Scheduler* scheduler)
    : config_(config), scheduler_(scheduler)
{
    // A config that is out of range is made usable, not trusted.
    if (config_.steps_per_second < 10)
    {
        config_.steps_per_second = 10;
    }
    if (config_.steps_per_second > 240)
    {
        config_.steps_per_second = 240;
    }
    if (config_.max_steps_per_update < 1)
    {
        config_.max_steps_per_update = 1;
    }
}

ParticleWorld::Emitter* ParticleWorld::Find(ParticleHandle handle)
{
    if (!handle.IsValid() || handle.index >= slots_.Size())
    {
        return nullptr;
    }
    Slot& slot = slots_[handle.index];
    if (slot.generation != handle.generation || !slot.emitter)
    {
        return nullptr;
    }
    return slot.emitter.Get();
}

const CpuEmitterState* ParticleWorld::State(ParticleHandle handle) const
{
    const Emitter* e = const_cast<ParticleWorld*>(this)->Find(handle);
    return e != nullptr ? &e->state : nullptr;
}

Status ParticleWorld::Create(const EmitterDesc& desc, const EmitterOptions& options, ParticleHandle* out)
{
    ENGINE_ASSERT(out != nullptr, "ParticleWorld::Create: null out");
    *out = ParticleHandle();
    if (desc.Validate() != Status::Ok || !WorldFinite(options.position))
    {
        return Status::InvalidParam;
    }
    const u64 limit = static_cast<u64>(config_.max_particles_cpu) * kCapacityBudgetFactor;
    const u64 samples = static_cast<u64>(desc.capacity) * desc.trail.points;
    if (desc.capacity > config_.max_per_emitter || capacity_total_ + desc.capacity > limit ||
        trail_total_ + samples > config_.max_trail_points || live_ >= kMaxWorldEmitters)
    {
        return Status::Budget;
    }
    UniquePtr<Emitter> emitter = MakeUnique<Emitter>();
    emitter->desc = desc;
    emitter->position = options.position;
    emitter->priority = options.priority;
    emitter->order = next_order_;
    const Status made = CpuEmitterState::Create(desc, &emitter->state);
    if (made != Status::Ok)
    {
        return made;
    }
    // The lowest free slot.
    u32 index = 0;
    while (index < slots_.Size() && slots_[index].emitter)
    {
        ++index;
    }
    if (index == slots_.Size())
    {
        slots_.Push(Slot());
    }
    if (desc.spawn.prewarm)
    {
        StepParams p;
        p.gravity = gravity_;
        p.steps_per_second = config_.steps_per_second;
        p.emitter_position = emitter->position;
        p.planes = planes_;
        p.world = world_;
        p.spawn_scale = config_.quality == ParticleQuality::Low ? 0.5f : 1.0f;
        PrewarmEmitter(&emitter->state, emitter->desc, p, config_.max_replay_steps);
    }
    ++next_order_;
    capacity_total_ += desc.capacity;
    trail_total_ += samples;
    ++live_;
    slots_[index].emitter = Move(emitter);
    out->index = index;
    out->generation = slots_[index].generation;
    return Status::Ok;
}

Status ParticleWorld::Destroy(ParticleHandle handle)
{
    Emitter* e = Find(handle);
    if (e == nullptr)
    {
        return Status::Stale;
    }
    Slot& slot = slots_[handle.index];
    capacity_total_ -= e->desc.capacity;
    trail_total_ -= static_cast<u64>(e->desc.capacity) * e->desc.trail.points;
    slot.emitter.Reset();
    ++slot.generation;
    if (slot.generation == 0)
    {
        slot.generation = 1;  // 0 is never a generation
    }
    --live_;
    return Status::Ok;
}

Status ParticleWorld::Play(ParticleHandle handle)
{
    Emitter* e = Find(handle);
    if (e == nullptr)
    {
        return Status::Stale;
    }
    e->spawning = true;
    return Status::Ok;
}

Status ParticleWorld::Restart(ParticleHandle handle)
{
    Emitter* e = Find(handle);
    if (e == nullptr)
    {
        return Status::Stale;
    }
    CpuEmitterState& s = e->state;
    s.step = 0;
    s.clock_nanos = 0;
    s.spawn_carry = 0;
    s.delay_skipped = false;
    e->spawning = true;
    return Status::Ok;
}

Status ParticleWorld::Stop(ParticleHandle handle)
{
    Emitter* e = Find(handle);
    if (e == nullptr)
    {
        return Status::Stale;
    }
    e->spawning = false;
    return Status::Ok;
}

Status ParticleWorld::Burst(ParticleHandle handle, u32 count)
{
    Emitter* e = Find(handle);
    if (e == nullptr)
    {
        return Status::Stale;
    }
    if (count > kMaxEmitterParticles)
    {
        return Status::InvalidParam;
    }
    const u32 total = e->state.pending_burst + count;
    e->state.pending_burst = total > kMaxEmitterParticles ? kMaxEmitterParticles : total;
    return Status::Ok;
}

Status ParticleWorld::SetTransform(ParticleHandle handle, const Vec3& position, const Vec3& velocity)
{
    Emitter* e = Find(handle);
    if (e == nullptr)
    {
        return Status::Stale;
    }
    if (!WorldFinite(position) || !WorldFinite(velocity))
    {
        return Status::InvalidParam;
    }
    e->position = position;
    e->velocity = velocity;
    return Status::Ok;
}

Status ParticleWorld::SetParameter(ParticleHandle handle, const EmitterDesc& desc)
{
    Emitter* e = Find(handle);
    if (e == nullptr)
    {
        return Status::Stale;
    }
    if (desc.Validate() != Status::Ok || desc.capacity != e->desc.capacity ||
        desc.trail.points != e->desc.trail.points || desc.trail.step != e->desc.trail.step)
    {
        return Status::InvalidParam;
    }
    CpuEmitterState& s = e->state;
    if (desc.collision.mode != CollisionMode::Off &&
        (s.segments.Size() < desc.capacity || s.hits.Size() < desc.capacity || s.world_hits.Size() < desc.capacity ||
         s.segment_slot.Size() < desc.capacity))
    {
        if (!s.segments.TryResize(desc.capacity) || !s.hits.TryResize(desc.capacity) ||
            !s.world_hits.TryResize(desc.capacity) || !s.segment_slot.TryResize(desc.capacity))
        {
            return Status::Budget;
        }
    }
    e->desc = desc;
    return Status::Ok;
}

void ParticleWorld::SetGravity(const Vec3& gravity)
{
    if (WorldFinite(gravity))
    {
        gravity_ = gravity;
    }
}

void ParticleWorld::SetCollision(const CollisionWorld* planes, const CollisionWorld* world)
{
    planes_ = planes;
    world_ = world;
}

void ParticleWorld::StepRange(void* user, usize begin, usize end)
{
    StepJob* job = static_cast<StepJob*>(user);
    ParticleWorld* w = job->world;
    for (usize i = begin; i < end; ++i)
    {
        Emitter& e = *w->slots_[w->live_slots_[static_cast<u32>(i)]].emitter;
        StepParams p = job->base;
        p.emitter_position = e.position;
        p.emitter_velocity = e.velocity;
        p.spawn_enabled = e.spawning;
        p.throttled = e.throttled;
        AdvanceEmitter(&e.state, e.desc, p, job->frame_nanos);
    }
}

void ParticleWorld::Update(u64 frame_nanos)
{
    if (!config_.enabled || live_ == 0)
    {
        return;
    }
    live_slots_.Clear();
    for (u32 i = 0; i < slots_.Size(); ++i)
    {
        if (slots_[i].emitter)
        {
            live_slots_.Push(i);
        }
    }
    // Throttle: rank by priority (higher kept first), then by creation (older first); the emitters past the budget
    // drop their spawns for this update. The ranking is a total order (the creation order is unique), so it does not
    // depend on how the sort breaks ties.
    ranked_.Clear();
    for (u32 i = 0; i < live_slots_.Size(); ++i)
    {
        ranked_.Push(live_slots_[i]);
    }
    const Vector<Slot>& slots = slots_;
    Sort(Span<u32>(ranked_.Data(), ranked_.Size()),
         [&slots](u32 a, u32 b)
         {
             const Emitter& x = *slots[a].emitter;
             const Emitter& y = *slots[b].emitter;
             if (x.priority != y.priority)
             {
                 return x.priority > y.priority;
             }
             return x.order < y.order;
         });
    u64 kept = 0;
    bool over = false;
    for (u32 i = 0; i < ranked_.Size(); ++i)
    {
        Emitter& e = *slots_[ranked_[i]].emitter;
        kept += e.state.buffer.count;
        if (kept > config_.max_particles_cpu)
        {
            over = true;
        }
        e.throttled = over;
    }
    StepJob job;
    job.world = this;
    job.frame_nanos = frame_nanos;
    job.base.gravity = gravity_;
    job.base.steps_per_second = config_.steps_per_second;
    job.base.planes = planes_;
    job.base.world = world_;
    job.base.spawn_scale = config_.quality == ParticleQuality::Low ? 0.5f : 1.0f;
    job.base.max_steps_per_update = config_.max_steps_per_update;
    // One job per emitter: the work of an emitter is its own, so the result is the same at any thread count.
    jobs::ParallelForBlocking(scheduler_, live_slots_.Size(), 1, &ParticleWorld::StepRange, &job);
}

u64 ParticleWorld::LiveParticles() const
{
    u64 total = 0;
    for (u32 i = 0; i < slots_.Size(); ++i)
    {
        if (slots_[i].emitter)
        {
            total += slots_[i].emitter->state.buffer.count;
        }
    }
    return total;
}

u64 ParticleWorld::Hash() const
{
    Fnv1a64Builder h;
    for (u32 i = 0; i < slots_.Size(); ++i)
    {
        if (slots_[i].emitter)
        {
            h.AddU64Bytes(static_cast<u64>(i) | (static_cast<u64>(slots_[i].generation) << 32));
            h.AddU64Bytes(StateHash(slots_[i].emitter->state));
        }
    }
    return h.Value();
}

WorldStats ParticleWorld::Stats() const
{
    WorldStats total;
    for (u32 i = 0; i < slots_.Size(); ++i)
    {
        if (slots_[i].emitter)
        {
            const EmitterStats& s = slots_[i].emitter->state.stats;
            total.spawned += s.spawned;
            total.dropped += s.dropped;
            total.throttled += s.throttled;
            total.skipped_steps += s.skipped_steps;
            total.collisions += s.collisions;
            total.bad_hits += s.bad_hits;
        }
    }
    return total;
}

}  // namespace vse::particles
