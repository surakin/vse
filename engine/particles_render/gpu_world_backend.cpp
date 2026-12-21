#include "particles_render/gpu_world_backend.h"

#include "cstr/mem_ops.h"
#include "log/assert.h"

namespace vse::particles_render
{

particles::Status GpuWorldBackend::Init(renderer::DeviceResources* registry, rhi::Device* device)
{
    ENGINE_ASSERT(device != nullptr, "GpuWorldBackend::Init: null device");
    ENGINE_ASSERT(device_ == nullptr, "GpuWorldBackend::Init: set up already");
    device_ = device;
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
    if (e->buffer.Init(registry_, device_, c) != particles::Status::Ok ||
        e->buffer.SetSimulation(&sim_, params) != particles::Status::Ok)
    {
        return false;
    }
    e->params = params;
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

void GpuWorldBackend::Destroy(u32 slot)
{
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
    e->pending.Clear();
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
    Planned p;
    const u32 accepted = e->buffer.PlanStep(request.spawn, &p.record, request.replay);
    // The window is counted in the steps this ring has run (a particle ages only in those, as on the CPU); the time the
    // forces see is the schedule's.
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
    if (e->pending.Size() >= e->most_pending)
    {
        // Nothing has recorded for a long time: a step cannot be left out, so the queue goes and the world replays.
        e->pending.Clear();
        e->lost = true;
    }
    e->pending.Push(p);
    return accepted;
}

u32 GpuWorldBackend::Record(rhi::CommandList* list)
{
    ENGINE_ASSERT(list != nullptr, "GpuWorldBackend::Record: null list");
    u32 recorded = 0;
    for (u32 i = 0; i < emitters_.Size(); ++i)
    {
        Emitter* e = emitters_[i].Get();
        if (e == nullptr || !e->buffer.Live() || !e->buffer.SimGroup().IsValid())
        {
            continue;
        }
        NoticeNewRing(e);
        // A ring that waits for its replay holds nothing the queued steps could go on from.
        if (e->pending.Empty() || e->lost || e->buffer.NeedsReplay())
        {
            continue;
        }
        usize done = 0;
        for (; done < e->pending.Size(); ++done)
        {
            const Planned& p = e->pending[done];
            if (p.record.window_count == 0)
            {
                e->drawn = p.record;
                continue;  // nothing lives: there is nothing to step
            }
            if (!sim_.Record(list, e->buffer, p.record, p.inputs, e->state))
            {
                break;
            }
            e->drawn = p.record;
            e->state = rhi::ResourceState::ShaderWrite;
            ++recorded;
        }
        e->pending.RemoveRange(0, done);
        if (e->state == rhi::ResourceState::ShaderWrite)
        {
            list->Barrier(e->buffer.Storage(), e->state, rhi::ResourceState::ShaderRead);
            e->state = rhi::ResourceState::ShaderRead;
        }
    }
    return recorded;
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
    usize total = 0;
    for (u32 i = 0; i < emitters_.Size(); ++i)
    {
        total += emitters_[i] ? emitters_[i]->pending.Size() : 0;
    }
    return static_cast<u32>(total);
}

u32 GpuWorldBackend::WindowCount(u32 slot) const
{
    const Emitter* e = Find(slot);
    return e != nullptr ? e->buffer.WindowCount() : 0;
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
