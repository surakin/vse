#include "particles_render/gpu_particle_sort.h"

#include "log/assert.h"
#include "particles_sort.comp.refl.inc"
#include "particles_sort.comp.spv.inc"

namespace vse::particles_render
{

namespace
{

struct SortPush
{
    u32 mode;
    u32 window_first_index;
    u32 window_count;
    u32 capacity;
    u32 padded;
    u32 k;
    u32 j;
    u32 stride;
    f32 eye[3];
    f32 forward[3];
};

static_assert(sizeof(SortPush) == shaders::kParticlesSortCompPushSize, "the push block of particles_sort.comp");

u32 SortPowerOfTwo(u32 n)
{
    u32 p = 2;
    while (p < n)
    {
        p <<= 1;
    }
    return p;
}

}  // namespace

GpuParticleSort::~GpuParticleSort()
{
    Release();
}

bool GpuParticleSort::Build(rhi::Device* device)
{
    rhi::ShaderDesc sd;
    sd.stage = rhi::ShaderStage::Compute;
    sd.SetCode(rhi::SpirvBlob(shaders::kParticlesSortCompSpv, shaders::kParticlesSortCompSpvWordCount));
    sd.debug_name = "particles_sort";
    shader_ = device->CreateShader(sd);
    rhi::BindingDesc entries[3] = {{0, rhi::BindingType::StorageBuffer, rhi::ShaderStage::Compute, 1},
                                   {1, rhi::BindingType::StorageBuffer, rhi::ShaderStage::Compute, 1},
                                   {2, rhi::BindingType::StorageBuffer, rhi::ShaderStage::Compute, 1}};
    rhi::BindGroupLayoutDesc ld;
    ld.entries = rhi::Span<rhi::BindingDesc>(entries, 3);
    layout_ = device->CreateBindGroupLayout(ld);
    device_ = device;
    if (shader_.IsValid() && layout_.IsValid())
    {
        rhi::ComputePipelineDesc cp;
        cp.bind_group_layouts[0] = layout_;
        cp.bind_group_layout_count = 1;
        cp.shader = shader_;
        cp.push_constant_bytes = sizeof(SortPush);
        pipeline_ = device->CreateComputePipeline(cp);
    }
    padded_capacity_ = SortPowerOfTwo(buffer_->Layout().capacity);
    buffer_storage_at_build_ = buffer_->Storage();
    rhi::BufferDesc bd;
    bd.size = static_cast<u64>(padded_capacity_) * 4;
    bd.usage = rhi::BufferUsage::Storage | rhi::BufferUsage::CopySrc | rhi::BufferUsage::CopyDst;
    bd.location = rhi::MemoryLocation::GpuOnly;
    bd.debug_name = "particle sort keys";
    keys_ = device->CreateBuffer(bd);
    bd.debug_name = "particle sort indices";
    indices_ = device->CreateBuffer(bd);
    if (pipeline_.IsValid() && keys_.IsValid() && indices_.IsValid() && buffer_->Storage().IsValid())
    {
        rhi::BindGroupEntry e[3];
        e[0].binding = 0;
        e[0].buffer = buffer_->Storage();
        e[1].binding = 1;
        e[1].buffer = keys_;
        e[2].binding = 2;
        e[2].buffer = indices_;
        rhi::BindGroupDesc gd;
        gd.layout = layout_;
        gd.entries = rhi::Span<rhi::BindGroupEntry>(e, 3);
        group_ = device->CreateBindGroup(gd);
    }
    if (!group_.IsValid())
    {
        Release();
        return false;
    }
    return true;
}

particles::Status GpuParticleSort::Init(renderer::DeviceResources* registry, rhi::Device* device,
                                        const GpuParticleBuffer* buffer)
{
    ENGINE_ASSERT(device != nullptr && buffer != nullptr, "GpuParticleSort::Init: null argument");
    Release();
    registration_.Reset();
    made_ = false;
    if (device->Caps().shader_format != rhi::ShaderFormat::Spirv)
    {
        return particles::Status::Unsupported;
    }
    buffer_ = buffer;
    if (!Build(device))
    {
        return particles::Status::Budget;
    }
    if (!registration_.Attach(registry, this, renderer::tiers::kLayouts))
    {
        Release();
        return particles::Status::Budget;
    }
    made_ = true;
    return particles::Status::Ok;
}

void GpuParticleSort::Release()
{
    if (device_ != nullptr)
    {
        if (group_.IsValid())
        {
            device_->DestroyBindGroup(group_);
        }
        if (keys_.IsValid())
        {
            device_->DestroyBuffer(keys_);
        }
        if (indices_.IsValid())
        {
            device_->DestroyBuffer(indices_);
        }
        if (pipeline_.IsValid())
        {
            device_->DestroyPipeline(pipeline_);
        }
        if (layout_.IsValid())
        {
            device_->DestroyBindGroupLayout(layout_);
        }
        if (shader_.IsValid())
        {
            device_->DestroyShader(shader_);
        }
    }
    group_ = rhi::BindGroupHandle();
    keys_ = rhi::BufferHandle();
    indices_ = rhi::BufferHandle();
    pipeline_ = rhi::PipelineHandle();
    layout_ = rhi::BindGroupLayoutHandle();
    shader_ = rhi::ShaderHandle();
    buffer_storage_at_build_ = rhi::BufferHandle();
    device_ = nullptr;
    indices_state_ = rhi::ResourceState::Undefined;
    keys_state_ = rhi::ResourceState::Undefined;
}

bool GpuParticleSort::Recreate(rhi::Device* device)
{
    if (!made_ || device == nullptr)
    {
        return false;
    }
    Release();
    return Build(device);
}

void GpuParticleSort::IndicesToRead(rhi::CommandList* list)
{
    ENGINE_ASSERT(list != nullptr, "GpuParticleSort::IndicesToRead: null list");
    if (group_.IsValid() && indices_state_ == rhi::ResourceState::ShaderWrite)
    {
        list->Barrier(indices_, rhi::ResourceState::ShaderWrite, rhi::ResourceState::ShaderRead);
        indices_state_ = rhi::ResourceState::ShaderRead;
    }
}

void GpuParticleSort::IndicesToWrite(rhi::CommandList* list)
{
    ENGINE_ASSERT(list != nullptr, "GpuParticleSort::IndicesToWrite: null list");
    if (group_.IsValid() && indices_state_ == rhi::ResourceState::ShaderRead)
    {
        list->Barrier(indices_, rhi::ResourceState::ShaderRead, rhi::ResourceState::ShaderWrite);
        indices_state_ = rhi::ResourceState::ShaderWrite;
    }
}

bool GpuParticleSort::Record(rhi::CommandList* list, const SpawnRecord& record, const particles::SortView& view,
                             rhi::ResourceState ring_from)
{
    ENGINE_ASSERT(list != nullptr, "GpuParticleSort::Record: null list");
    if (!group_.IsValid() || record.window_count == 0)
    {
        return false;
    }
    // The bind group caches the buffer's storage handle. If the buffer was
    // re-Init'ed since Build(), the handle is stale and the sort buffers may
    // be too small for the new capacity: refuse rather than write out of bounds.
    if (buffer_->Storage() != buffer_storage_at_build_)
    {
        return false;
    }
    SortPush push = {};
    push.window_first_index = record.window_first_index;
    push.window_count = record.window_count;
    push.capacity = record.capacity;
    push.padded = SortPowerOfTwo(record.window_count);
    push.stride = static_cast<u32>(buffer_->Layout().array_bytes / 4);
    push.eye[0] = view.eye.x;
    push.eye[1] = view.eye.y;
    push.eye[2] = view.eye.z;
    push.forward[0] = view.forward.x;
    push.forward[1] = view.forward.y;
    push.forward[2] = view.forward.z;
    if (ring_from != rhi::ResourceState::ShaderRead)
    {
        list->Barrier(buffer_->Storage(), ring_from, rhi::ResourceState::ShaderRead);
    }
    list->Barrier(keys_, keys_state_, rhi::ResourceState::ShaderWrite);
    list->Barrier(indices_, indices_state_, rhi::ResourceState::ShaderWrite);
    keys_state_ = rhi::ResourceState::ShaderWrite;
    indices_state_ = rhi::ResourceState::ShaderWrite;
    list->SetPipeline(pipeline_);
    list->SetBindGroup(0, group_);
    push.mode = 0;
    list->SetPushConstants(0, &push, sizeof(push));
    list->Dispatch((push.padded + 63) / 64, 1, 1);
    push.mode = 1;
    for (u32 k = 2; k <= push.padded; k <<= 1)
    {
        for (u32 j = k >> 1; j > 0; j >>= 1)
        {
            list->Barrier(keys_, rhi::ResourceState::ShaderWrite, rhi::ResourceState::ShaderWrite);
            list->Barrier(indices_, rhi::ResourceState::ShaderWrite, rhi::ResourceState::ShaderWrite);
            push.k = k;
            push.j = j;
            list->SetPushConstants(0, &push, sizeof(push));
            list->Dispatch((push.padded / 2 + 63) / 64, 1, 1);
        }
    }
    return true;
}

}  // namespace vse::particles_render
