#include "particles_render/gpu_world_backend.h"

#include "cstr/mem_ops.h"
#include "log/assert.h"

namespace vse::particles_render
{

particles::Status GpuWorldBackend::Init(renderer::DeviceResources* registry, rhi::Device* device)
{
    ENGINE_ASSERT(device != nullptr, "GpuWorldBackend::Init: null device");
    ENGINE_ASSERT(!set_up_, "GpuWorldBackend::Init: set up already");
    set_up_ = true;
    registry_ = registry;
    if (!device->Caps().compute)
    {
        return particles::Status::Ok;
    }
    return sim_.Init(registry, device);
}

GpuWorldBackend::Emitter* GpuWorldBackend::Find(u32 slot) const
{
    return slot < emitters_.Size() ? emitters_[slot].Get() : nullptr;
}

void GpuWorldBackend::NoticeNewRing(Emitter* e)
{
    if (e->generation != e->buffer.Generation())
    {
        e->generation = e->buffer.Generation();
        e->state = rhi::ResourceState::Undefined;
        e->drawn = SpawnRecord();
        e->needs_init = e->child;
        e->list_stamp = 0;
    }
}

particles::SimulatorReason GpuWorldBackend::Supports(const particles::EmitterDesc& desc,
                                                     const particles::AnalyticCollision* planes) const
{
    if (!sim_.Live())
    {
        return particles::SimulatorReason::NoCompute;
    }
    GpuSimParams params;
    const particles::Status made = MakeGpuSimParams(desc, planes, nullptr, &params);
    if (made == particles::Status::Ok)
    {
        return particles::SimulatorReason::None;
    }
    // The surface shape and the physics world are the world's to refuse; what is left is a set with too many solids.
    return particles::SimulatorReason::TooManySolids;
}

bool GpuWorldBackend::Create(u32 slot, const particles::EmitterDesc& desc, const particles::ParticleConfig& config,
                             const particles::AnalyticCollision* planes)
{
    Destroy(slot);
    GpuSimParams params;
    if (!sim_.Live() || MakeGpuSimParams(desc, planes, nullptr, &params) != particles::Status::Ok)
    {
        return false;
    }
    UniquePtr<Emitter> e = MakeUnique<Emitter>();
    if (!e)
    {
        return false;
    }
    GpuParticleBufferConfig c;
    c.capacity = desc.capacity;
    c.seed = desc.seed;
    c.steps_per_second = config.steps_per_second;
    c.lifetime_max = desc.lifetime.max;
    c.max_per_emitter = config.max_per_emitter;
    c.trail = desc.trail;
    c.max_trail_points = config.max_trail_points;
    if (e->buffer.Init(registry_, sim_.Device(), c) != particles::Status::Ok ||
        e->buffer.SetSimulation(&sim_, params) != particles::Status::Ok)
    {
        return false;
    }
    e->params = params;
    e->serial = next_serial_++;
    e->steps_per_second = config.steps_per_second;
    e->lifetime_steps = static_cast<u32>(desc.lifetime.max * static_cast<f32>(config.steps_per_second)) + 2;
    e->generation = e->buffer.Generation();
    // A list that is never recorded (no frame is drawn) must not collect steps for ever.
    e->most_pending = static_cast<usize>(config.max_replay_steps) + config.max_steps_per_update;
    while (emitters_.Size() <= slot)
    {
        emitters_.Push(UniquePtr<Emitter>());
    }
    emitters_[slot] = Move(e);
    return true;
}

bool GpuWorldBackend::Update(u32 slot, const particles::EmitterDesc& desc, const particles::AnalyticCollision* planes)
{
    Emitter* e = Find(slot);
    GpuSimParams params;
    if (e == nullptr || MakeGpuSimParams(desc, planes, nullptr, &params) != particles::Status::Ok)
    {
        return false;
    }
    e->buffer.SetSchedule(desc.seed, desc.lifetime.max);
    // The longest life it has had: particles born before a shorter one still live their own.
    const u32 lifetime_steps = static_cast<u32>(desc.lifetime.max * static_cast<f32>(e->steps_per_second)) + 2;
    e->lifetime_steps = lifetime_steps > e->lifetime_steps ? lifetime_steps : e->lifetime_steps;
    // The block has no padding, so equal bytes are equal parameters: nothing is made for a change the shader never sees
    // (the spawn rate, the look).
    if (MemCompare(&params, &e->params, sizeof(params)) == 0)
    {
        return true;
    }
    if (e->buffer.SetSimulation(&sim_, params) != particles::Status::Ok)
    {
        return false;
    }
    e->params = params;
    return true;
}

void GpuWorldBackend::Forget(u32 slot)
{
    usize kept = 0;
    for (usize i = 0; i < queue_.Size(); ++i)
    {
        if (queue_[i].slot != slot)
        {
            queue_[kept++] = queue_[i];
        }
    }
    queue_.Resize(kept);
    Emitter* e = Find(slot);
    if (e != nullptr)
    {
        e->pending = 0;
    }
}

void GpuWorldBackend::Destroy(u32 slot)
{
    Forget(slot);
    if (slot < emitters_.Size())
    {
        emitters_[slot].Reset();
    }
}

void GpuWorldBackend::Restart(u32 slot, u32 next_index)
{
    Emitter* e = Find(slot);
    if (e == nullptr)
    {
        return;
    }
    e->buffer.Restart(next_index);
    Forget(slot);
    e->needs_init = e->child;
    e->idle_steps = 0xFFFFFFFFu;
    e->drawn = SpawnRecord();
    e->lost = false;
    NoticeNewRing(e);
}

u32 GpuWorldBackend::Step(u32 slot, const particles::GpuStepRequest& request)
{
    Emitter* e = Find(slot);
    if (e == nullptr)
    {
        return 0;
    }
    // A child's particles come from its parent's events; a replay has none to give it.
    if (e->child && request.replay)
    {
        return 0;
    }
    // A child whose parent went keeps its particles: it is stepped as a whole ring until they are dead.
    if (e->orphan && e->idle_steps > e->lifetime_steps)
    {
        e->orphan = false;
        e->child = false;
        e->buffer.SetLinks(e->link_count > 0, false);
    }
    Planned p;
    p.throttled = request.throttled;
    p.slot = slot;
    p.serial = e->serial;
    const u32 accepted = e->buffer.PlanStep(request.spawn, &p.record, request.replay);
    const u32 born_first = p.record.first_index;
    const u32 born_count = p.record.count;
    // The window is counted in the steps this ring has run (a particle ages only in those, as on the CPU); the time the
    // forces see is the schedule's.
    if (e->child)
    {
        // The whole ring is stepped: which slots live is the GPU's knowledge.
        p.record.first_index = 0;
        p.record.count = 0;
        p.record.window_first_index = 0;
        p.record.window_count = p.record.capacity;
        // One that lost its parent can be told to burst: the ring is then gone round from the first of those, which
        // are born in it while the others are stepped.
        if (e->orphan && accepted > 0)
        {
            p.record.first_index = born_first;
            p.record.count = born_count;
            p.record.window_first_index = born_first;
            e->idle_steps = 0;  // the ring holds particles again, for the longest life from now
        }
        p.offset[0] = request.trigger_offset.x;
        p.offset[1] = request.trigger_offset.y;
        p.offset[2] = request.trigger_offset.z;
        bool parent_lives = false;
        for (u32 i = 0; i < emitters_.Size(); ++i)
        {
            const Emitter* other = emitters_[i].Get();
            for (u32 k = 0; other != nullptr && k < other->link_count; ++k)
            {
                parent_lives = parent_lives || (other->links[k].child_slot == slot &&
                                                (other->child ? other->idle_steps <= other->lifetime_steps
                                                              : other->buffer.WindowCount() > 0));
            }
        }
        if (parent_lives)
        {
            e->idle_steps = 0;
        }
        else if (e->idle_steps != 0xFFFFFFFFu)
        {
            ++e->idle_steps;
        }
    }
    p.record.step = static_cast<u32>(request.step);
    p.record.start_time = static_cast<f32>(request.step) * p.record.dt;
    p.inputs.gravity[0] = request.gravity.x;
    p.inputs.gravity[1] = request.gravity.y;
    p.inputs.gravity[2] = request.gravity.z;
    p.inputs.emitter_position[0] = request.position.x;
    p.inputs.emitter_position[1] = request.position.y;
    p.inputs.emitter_position[2] = request.position.z;
    p.inputs.emitter_velocity[0] = request.velocity.x;
    p.inputs.emitter_velocity[1] = request.velocity.y;
    p.inputs.emitter_velocity[2] = request.velocity.z;
    if (e->pending >= e->most_pending)
    {
        // Nothing has recorded for a long time: a step cannot be left out, so the queue goes and the world replays.
        Forget(slot);
        e->lost = true;
    }
    queue_.Push(p);
    ++e->pending;
    return accepted;
}

bool GpuWorldBackend::SetLinks(u32 slot, Span<const particles::GpuSubEmitter> links, bool child)
{
    Emitter* e = Find(slot);
    if (e == nullptr || links.Size() > particles::kMaxSubEmitterLinks ||
        ((links.Size() > 0 || child) && (sim_.Device() == nullptr || !sim_.Device()->Caps().indirect_dispatch)))
    {
        return links.Size() == 0 && !child;
    }
    e->link_count = static_cast<u32>(links.Size());
    for (u32 i = 0; i < e->link_count; ++i)
    {
        e->links[i] = links[i];
    }
    if (child && !e->child)
    {
        e->needs_init = true;
        e->idle_steps = 0xFFFFFFFFu;
    }
    e->orphan = !child && e->child;
    e->child = child || e->orphan;
    return e->buffer.SetLinks(e->link_count > 0, e->child);
}

u32 GpuWorldBackend::Record(rhi::CommandList* list)
{
    ENGINE_ASSERT(list != nullptr, "GpuWorldBackend::Record: null list");
    u32 recorded = 0;
    for (u32 i = 0; i < emitters_.Size(); ++i)
    {
        Emitter* e = emitters_[i].Get();
        if (e != nullptr && e->buffer.Live())
        {
            NoticeNewRing(e);
        }
    }
    // In the world's order: a child's step follows the parent's step whose events it spawns from.
    usize kept = 0;
    for (usize n = 0; n < queue_.Size(); ++n)
    {
        const Planned p = queue_[n];
        Emitter* e = Find(p.slot);
        if (e == nullptr || e->serial != p.serial)
        {
            continue;
        }
        // A ring that waits for its replay holds nothing the queued steps could go on from; one that cannot be
        // recorded yet keeps them.
        if (e->lost || e->buffer.NeedsReplay() || !e->buffer.Live() || !e->buffer.SimGroup().IsValid())
        {
            queue_[kept++] = p;
            continue;
        }
        if (p.record.window_count == 0 && !e->buffer.Events().IsValid())
        {
            e->drawn = p.record;
            --e->pending;
            continue;  // nothing lives: there is nothing to step
        }
        if (e->child && e->needs_init)
        {
            sim_.RecordInit(list, e->buffer, e->state);
            e->state = rhi::ResourceState::ShaderWrite;
            e->needs_init = false;
        }
        if (!sim_.Record(list, e->buffer, p.record, p.inputs, e->state))
        {
            queue_[kept++] = p;
            continue;
        }
        e->state = rhi::ResourceState::ShaderWrite;
        e->list_stamp = ++stamps_;
        ++recorded;
        --e->pending;
        e->drawn = p.record;
        if (e->child && !p.throttled)
        {
            SpawnInto(list, p, e);
        }
    }
    queue_.Resize(kept);
    for (u32 i = 0; i < emitters_.Size(); ++i)
    {
        Emitter* e = emitters_[i].Get();
        if (e != nullptr && e->state == rhi::ResourceState::ShaderWrite)
        {
            list->Barrier(e->buffer.Storage(), e->state, rhi::ResourceState::ShaderRead);
            e->state = rhi::ResourceState::ShaderRead;
        }
    }
    return recorded;
}

// The particles the parent's events of its last recorded step ask of the child.
void GpuWorldBackend::SpawnInto(rhi::CommandList* list, const Planned& step, Emitter* child)
{
    for (u32 i = 0; i < emitters_.Size(); ++i)
    {
        Emitter* parent = emitters_[i].Get();
        for (u32 k = 0; parent != nullptr && k < parent->link_count; ++k)
        {
            // Only a list made since the child last read it: a step the parent could not record gives nothing.
            if (parent->links[k].child_slot != step.slot || !parent->buffer.Live() || parent->list_stamp == 0 ||
                parent->list_stamp == child->read_stamp)
            {
                continue;
            }
            const particles::SubEmitterLink& link = parent->links[k].link;
            GpuSpawnLink spawn;
            spawn.collision = link.kind == particles::ParticleEventKind::Collision;
            spawn.count = link.count;
            spawn.probability = link.probability;
            spawn.inherit = link.inherit;
            spawn.inherit_colour = link.inherit_colour;
            MemCopy(spawn.offset, step.offset, sizeof(spawn.offset));
            sim_.RecordSpawn(list, parent->buffer, child->buffer, step.record, spawn, child->state);
            child->read_stamp = parent->list_stamp;
        }
    }
}

const GpuParticleBuffer* GpuWorldBackend::Buffer(u32 slot) const
{
    const Emitter* e = Find(slot);
    return e != nullptr ? &e->buffer : nullptr;
}

SpawnRecord GpuWorldBackend::Drawn(u32 slot) const
{
    const Emitter* e = Find(slot);
    return e != nullptr ? e->drawn : SpawnRecord();
}

rhi::ResourceState* GpuWorldBackend::RingState(u32 slot)
{
    Emitter* e = Find(slot);
    return e != nullptr ? &e->state : nullptr;
}

u32 GpuWorldBackend::PendingSteps() const
{
    return static_cast<u32>(queue_.Size());
}

u32 GpuWorldBackend::WindowCount(u32 slot) const
{
    const Emitter* e = Find(slot);
    if (e == nullptr)
    {
        return 0;
    }
    if (e->child)
    {
        // An upper bound: the ring, until the parent has been empty for a child's longest life.
        return e->idle_steps <= e->lifetime_steps ? e->buffer.Layout().capacity : 0;
    }
    return e->buffer.WindowCount();
}

bool GpuWorldBackend::Alive(u32 slot) const
{
    const Emitter* e = Find(slot);
    return e != nullptr && e->buffer.Live() && e->buffer.SimGroup().IsValid();
}

bool GpuWorldBackend::TakeReplayRequest(u32 slot)
{
    Emitter* e = Find(slot);
    if (e == nullptr || (!e->buffer.NeedsReplay() && !e->lost))
    {
        return false;
    }
    e->buffer.ClearReplay();
    e->lost = false;
    NoticeNewRing(e);
    return true;
}

}  // namespace vse::particles_render
