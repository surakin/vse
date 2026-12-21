#include "particles_render/gpu_particle_buffer.h"

#include "cstr/mem_ops.h"
#include "particles_render/gpu_particle_simulator.h"
#include "lang/scalar.h"
#include "log/assert.h"
#include "particles/particle_types.h"

namespace vse::particles_render
{

particles::Status GpuParticleLayout::Make(u32 capacity, u32 alignment, GpuParticleLayout* out, u32 trail_points)
{
    ENGINE_ASSERT(out != nullptr, "GpuParticleLayout::Make: null out");
    *out = GpuParticleLayout();
    if (capacity == 0 || capacity > particles::kMaxEmitterParticles || (alignment & (alignment - 1)) != 0 ||
        trail_points > particles::kMaxTrailPoints)
    {
        return particles::Status::InvalidParam;
    }
    const u64 align = alignment == 0 ? 1 : alignment;
    const u64 raw = static_cast<u64>(capacity) * 4;
    out->capacity = capacity;
    out->alignment = static_cast<u32>(align);
    out->array_bytes = (raw + align - 1) / align * align;
    for (u32 i = 0; i < kGpuParticleArrays; ++i)
    {
        out->offset[i] = out->array_bytes * i;
    }
    out->trail_points = trail_points;
    out->total_bytes = out->array_bytes * (kGpuParticleArrays + (trail_points > 0 ? 1 + 3 * trail_points : 0));
    return particles::Status::Ok;
}

GpuParticleBuffer::~GpuParticleBuffer()
{
    Release();
}

bool GpuParticleBuffer::Allocate(rhi::Device* device)
{
    rhi::BufferDesc bd;
    bd.size = layout_.total_bytes;
    bd.usage = rhi::BufferUsage::Storage | rhi::BufferUsage::CopySrc | rhi::BufferUsage::CopyDst;
    bd.location = rhi::MemoryLocation::GpuOnly;
    bd.debug_name = "particle storage";
    storage_ = device->CreateBuffer(bd);
    if (!storage_.IsValid())
    {
        return false;
    }
    device_ = device;
    ++generation_;
    return sim_ == nullptr || AllocateSim();
}

bool GpuParticleBuffer::AllocateSim()
{
    rhi::BufferDesc bd;
    bd.size = sizeof(GpuSimParams);
    bd.usage = rhi::BufferUsage::Storage | rhi::BufferUsage::CopyDst;
    bd.location = rhi::MemoryLocation::GpuOnly;
    bd.debug_name = "particle parameters";
    params_buffer_ = device_->CreateBuffer(bd);
    if (!params_buffer_.IsValid() || !device_->UploadBuffer(params_buffer_, 0, &sim_params_, sizeof(sim_params_)).ok)
    {
        return false;
    }
    if (emits_ && !events_.IsValid())
    {
        rhi::BufferDesc ed;
        ed.size = (8 + 20ull * config_.capacity) * 4;
        ed.usage = rhi::BufferUsage::Storage | rhi::BufferUsage::CopySrc;
        ed.location = rhi::MemoryLocation::GpuOnly;
        ed.debug_name = "particle events";
        events_ = device_->CreateBuffer(ed);
        if (!events_.IsValid())
        {
            return false;
        }
        events_pending_ = true;
    }
    if (child_ && !args_.IsValid())
    {
        rhi::BufferDesc ad;
        ad.size = 16;
        ad.usage = rhi::BufferUsage::Storage | rhi::BufferUsage::Indirect | rhi::BufferUsage::CopySrc;
        ad.location = rhi::MemoryLocation::GpuOnly;
        ad.debug_name = "particle spawn arguments";
        args_ = device_->CreateBuffer(ad);
        if (!args_.IsValid())
        {
            return false;
        }
        args_pending_ = true;
    }
    rhi::BindGroupEntry entries[6];
    FillSimEntries(entries);
    rhi::BindGroupDesc gd;
    gd.layout = sim_->Layout();
    gd.entries = rhi::Span<rhi::BindGroupEntry>(entries, 6);
    sim_group_ = device_->CreateBindGroup(gd);
    params_pending_ = true;  // the upload left the parameters in CopyDst: the first pass moves them on
    return sim_group_.IsValid();
}

void GpuParticleBuffer::ReleaseSim()
{
    if (device_ != nullptr)
    {
        if (sim_group_.IsValid())
        {
            device_->DestroyBindGroup(sim_group_);
        }
        if (params_buffer_.IsValid())
        {
            device_->DestroyBuffer(params_buffer_);
        }
    }
    sim_group_ = rhi::BindGroupHandle();
    params_buffer_ = rhi::BufferHandle();
}

void GpuParticleBuffer::DropLinkBuffers(bool events, bool args)
{
    if (device_ != nullptr && events && events_.IsValid())
    {
        device_->DestroyBuffer(events_);
    }
    if (device_ != nullptr && args && args_.IsValid())
    {
        device_->DestroyBuffer(args_);
    }
    events_ = events ? rhi::BufferHandle() : events_;
    args_ = args ? rhi::BufferHandle() : args_;
}

void GpuParticleBuffer::FillSimEntries(rhi::BindGroupEntry (&entries)[6]) const
{
    for (u32 i = 0; i < 6; ++i)
    {
        entries[i] = rhi::BindGroupEntry();
        entries[i].binding = i;
    }
    entries[0].buffer = storage_;
    entries[1].buffer = params_buffer_;
    // Read now: a reset may have made the texture again.
    entries[2].texture = terrain_ && terrain_->Valid() ? terrain_->Handle() : sim_->PlaceholderHeight();
    entries[3].buffer = events_.IsValid() ? events_ : sim_->PlaceholderEvents();
    entries[4].buffer = sim_->PlaceholderEvents();
    entries[5].buffer = args_.IsValid() ? args_ : sim_->PlaceholderEvents();
}

void GpuParticleBuffer::PrepareLinks(rhi::CommandList* list)
{
    if (events_pending_ && events_.IsValid())
    {
        list->Barrier(events_, rhi::ResourceState::Undefined, rhi::ResourceState::ShaderWrite);
        events_pending_ = false;
    }
    if (args_pending_ && args_.IsValid())
    {
        list->Barrier(args_, rhi::ResourceState::Undefined, rhi::ResourceState::ShaderWrite);
        args_pending_ = false;
    }
}

bool GpuParticleBuffer::SetLinks(bool emits, bool child)
{
    if (emits == emits_ && child == child_)
    {
        return true;
    }
    emits_ = emits;
    child_ = child;
    if (sim_ == nullptr || !storage_.IsValid())
    {
        return true;  // made with the simulation
    }
    ReleaseSim();
    DropLinkBuffers(!emits, !child);
    if (!AllocateSim())
    {
        ReleaseSim();
        sim_ = nullptr;
        return false;
    }
    return true;
}

particles::Status GpuParticleBuffer::SetSimulation(const GpuParticleSimulator* sim, const GpuSimParams& params,
                                                   const renderer::GpuTexturePtr& terrain)
{
    ENGINE_ASSERT(sim != nullptr, "GpuParticleBuffer::SetSimulation: null simulator");
    ENGINE_ASSERT(made_, "GpuParticleBuffer::SetSimulation: not made with Init");
    if (device_ == nullptr || !storage_.IsValid())
    {
        return particles::Status::Budget;  // released by a reset: set the simulation after the buffer is back
    }
    ENGINE_ASSERT(params.seed == config_.seed, "GpuParticleBuffer::SetSimulation: the seed differs from the config's");
    if (params.terrain != 0 && (!terrain || !terrain->Valid() || terrain->Desc().width != params.terrain_samples_x ||
                                terrain->Desc().height != params.terrain_samples_z))
    {
        return particles::Status::InvalidParam;  // the shader would read outside the texture; nothing is changed
    }
    ReleaseSim();
    sim_ = sim;
    sim_params_ = params;
    terrain_ = terrain;
    if (!AllocateSim())
    {
        ReleaseSim();
        sim_ = nullptr;
        return particles::Status::Budget;
    }
    return particles::Status::Ok;
}

particles::Status GpuParticleBuffer::Init(renderer::DeviceResources* registry, rhi::Device* device,
                                          const GpuParticleBufferConfig& config)
{
    ENGINE_ASSERT(device != nullptr, "GpuParticleBuffer::Init: null device");
    Release();
    registration_.Reset();  // a failed re-Init must not leave the old registration behind
    sim_ = nullptr;
    made_ = false;
    if (config.capacity == 0 || config.capacity > particles::kMaxEmitterParticles || config.steps_per_second < 10 ||
        config.steps_per_second > 240 || !IsFinite(config.lifetime_max) || !(config.lifetime_max > 0.0f) ||
        config.lifetime_max > particles::kMaxSeconds ||
        (config.trail.points != 0 &&
         (config.trail.points < 2 || config.trail.points > particles::kMaxTrailPoints || !IsFinite(config.trail.step) ||
          !(config.trail.step >= particles::kMinSeconds) || config.trail.step > particles::kMaxSeconds)))
    {
        return particles::Status::InvalidParam;
    }
    if (config.capacity > config.max_per_emitter ||
        static_cast<u64>(config.capacity) * config.trail.points > config.max_trail_points)
    {
        return particles::Status::Budget;
    }
    const particles::Status laid = GpuParticleLayout::Make(
        config.capacity, device->Caps().min_storage_buffer_offset_alignment, &layout_, config.trail.points);
    if (laid != particles::Status::Ok)
    {
        return laid;
    }
    config_ = config;
    trail_stride_ = config.trail.points > 0 ? particles::TrailStride(config.trail, config.steps_per_second) : 0;
    // A particle born anywhere in step s lives until (s + 1) * dt + L at the latest, so its group leaves the window
    // after floor(L * sps) + 2 steps (f64, so a product just under an integer does not round down a step).
    lifetime_steps_ = static_cast<u32>(static_cast<f64>(config.lifetime_max) *
                                       static_cast<f64>(config.steps_per_second)) +
                      2;
    groups_.Clear();
    head_ = 0;
    window_count_ = 0;
    next_index_ = 0;
    step_ = 0;
    dropped_ = 0;
    needs_replay_ = false;
    if (!Allocate(device))
    {
        return particles::Status::Budget;
    }
    if (!registration_.Attach(registry, this, renderer::tiers::kMeshes))
    {
        Release();
        return particles::Status::Budget;
    }
    made_ = true;
    return particles::Status::Ok;
}

void GpuParticleBuffer::Release()
{
    ReleaseSim();
    DropLinkBuffers(true, true);
    if (device_ != nullptr && storage_.IsValid())
    {
        device_->DestroyBuffer(storage_);
    }
    storage_ = rhi::BufferHandle();
    device_ = nullptr;
}

bool GpuParticleBuffer::Recreate(rhi::Device* device)
{
    if (!made_ || device == nullptr)
    {
        return false;
    }
    Release();
    // The device may differ: lay the arrays out for its alignment (the schedule is unchanged).
    if (GpuParticleLayout::Make(config_.capacity, device->Caps().min_storage_buffer_offset_alignment, &layout_,
                                config_.trail.points) != particles::Status::Ok ||
        !Allocate(device))
    {
        Release();
        return false;
    }
    needs_replay_ = needs_replay_ || window_count_ > 0;
    return true;
}

u32 GpuParticleBuffer::PlanStep(u32 want, SpawnRecord* out, bool evict)
{
    ENGINE_ASSERT(out != nullptr, "GpuParticleBuffer::PlanStep: null out");
    ENGINE_ASSERT(made_, "GpuParticleBuffer::PlanStep: not made with Init");
    // Spawns older than the longest lifetime are dead.
    while (head_ < groups_.Size() && step_ - groups_[head_].step >= lifetime_steps_)
    {
        window_count_ -= groups_[head_].count;
        ++head_;
    }
    if (head_ > 64 && head_ * 2 > groups_.Size())
    {
        // Compact the queue so it does not grow with the age of the emitter.
        usize n = 0;
        for (usize i = head_; i < groups_.Size(); ++i)
        {
            groups_[n++] = groups_[i];
        }
        groups_.Resize(n);
        head_ = 0;
    }
    if (evict)
    {
        const u32 need = want < config_.capacity ? want : config_.capacity;
        while (head_ < groups_.Size() && config_.capacity - window_count_ < need)
        {
            const u32 short_by = need - (config_.capacity - window_count_);
            const u32 cut = groups_[head_].count < short_by ? groups_[head_].count : short_by;
            groups_[head_].first_index += cut;
            groups_[head_].count -= cut;
            window_count_ -= cut;
            head_ += groups_[head_].count == 0 ? 1 : 0;
        }
    }
    const u32 room = config_.capacity - window_count_;
    // The 32-bit index space is the CPU simulator's too (it keys every random draw): never wrap it.
    const u32 index_room = 0xFFFFFFFFu - next_index_;
    u32 accepted = want < room ? want : room;
    accepted = accepted < index_room ? accepted : index_room;
    dropped_ += want - accepted;
    SpawnRecord r;
    r.first_index = next_index_;
    r.count = accepted;
    r.capacity = config_.capacity;
    r.seed = config_.seed;
    r.dt = 1.0f / static_cast<f32>(config_.steps_per_second);
    r.start_time = static_cast<f32>(step_) * r.dt;
    r.step = static_cast<u32>(step_);
    r.steps_per_second = config_.steps_per_second;
    r.trail_points = config_.trail.points;
    r.trail_stride = trail_stride_;
    if (accepted > 0)
    {
        Group g;
        g.first_index = next_index_;
        g.count = accepted;
        g.step = step_;
        groups_.Push(g);
        next_index_ += accepted;
        window_count_ += accepted;
    }
    r.window_count = window_count_;
    r.window_first_index = head_ < groups_.Size() ? groups_[head_].first_index : next_index_;
    ++step_;
    *out = r;
    return accepted;
}

void GpuParticleBuffer::SetSchedule(u32 seed, f32 lifetime_max)
{
    config_.seed = seed;
    if (lifetime_max > config_.lifetime_max)
    {
        config_.lifetime_max = lifetime_max;
        lifetime_steps_ = static_cast<u32>(static_cast<f64>(lifetime_max) *
                                           static_cast<f64>(config_.steps_per_second)) +
                          2;
    }
}

void GpuParticleBuffer::Restart(u32 next_index)
{
    groups_.Clear();
    head_ = 0;
    window_count_ = 0;
    next_index_ = next_index;
    needs_replay_ = false;
}

bool GpuParticleBuffer::WriteRecord(rhi::UniformRing* ring, const SpawnRecord& record, rhi::UniformAllocation* out)
{
    ENGINE_ASSERT(out != nullptr, "GpuParticleBuffer::WriteRecord: null out");
    *out = rhi::UniformAllocation();
    if (ring == nullptr || !ring->Valid())
    {
        return false;
    }
    const rhi::UniformAllocation a = ring->Allocate(sizeof(SpawnRecord));
    if (!a.Valid())
    {
        return false;
    }
    MemCopy(a.data, &record, sizeof(SpawnRecord));
    *out = a;
    return true;
}

}  // namespace vse::particles_render
