#include "particles_render/gpu_particle_simulator.h"

#include "cstr/mem_ops.h"
#include "log/assert.h"
#include "particles_sim.comp.refl.inc"
#include "particles_sim.comp.spv.inc"

namespace vse::particles_render
{

namespace
{

// The push constants of the shader: the record, the stride between arrays in words, and the step's inputs.
struct SimPush
{
    SpawnRecord record;
    u32 stride_words;
    f32 gravity[3];
    f32 position[3];
    f32 velocity[3];
};

static_assert(sizeof(SimPush) == shaders::kParticlesSimCompPushSize, "the push block of particles_sim.comp");

}  // namespace

GpuParticleSimulator::~GpuParticleSimulator()
{
    Release();
}

bool GpuParticleSimulator::Build(rhi::Device* device)
{
    if (device->Caps().shader_format != rhi::ShaderFormat::Spirv)
    {
        return false;
    }
    rhi::ShaderDesc sd;
    sd.stage = rhi::ShaderStage::Compute;
    sd.SetCode(rhi::SpirvBlob(shaders::kParticlesSimCompSpv, shaders::kParticlesSimCompSpvWordCount));
    sd.debug_name = "particles_sim";
    shader_ = device->CreateShader(sd);
    rhi::BindingDesc entries[2] = {{0, rhi::BindingType::StorageBuffer, rhi::ShaderStage::Compute, 1},
                                   {1, rhi::BindingType::StorageBuffer, rhi::ShaderStage::Compute, 1}};
    rhi::BindGroupLayoutDesc ld;
    ld.entries = rhi::Span<rhi::BindingDesc>(entries, 2);
    layout_ = device->CreateBindGroupLayout(ld);
    if (shader_.IsValid() && layout_.IsValid())
    {
        rhi::ComputePipelineDesc cp;
        cp.bind_group_layouts[0] = layout_;
        cp.bind_group_layout_count = 1;
        cp.shader = shader_;
        cp.push_constant_bytes = sizeof(SimPush);
        pipeline_ = device->CreateComputePipeline(cp);
    }
    device_ = device;
    if (!pipeline_.IsValid())
    {
        Release();
        return false;
    }
    return true;
}

particles::Status GpuParticleSimulator::Init(renderer::DeviceResources* registry, rhi::Device* device)
{
    ENGINE_ASSERT(device != nullptr, "GpuParticleSimulator::Init: null device");
    Release();
    registration_.Reset();
    made_ = false;
    if (device->Caps().shader_format != rhi::ShaderFormat::Spirv)
    {
        return particles::Status::Unsupported;
    }
    if (!Build(device))
    {
        return particles::Status::Budget;
    }
    if (!registration_.Attach(registry, this, renderer::tiers::kTextures))
    {
        Release();
        return particles::Status::Budget;
    }
    made_ = true;
    return particles::Status::Ok;
}

void GpuParticleSimulator::Release()
{
    if (device_ != nullptr)
    {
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
    pipeline_ = rhi::PipelineHandle();
    layout_ = rhi::BindGroupLayoutHandle();
    shader_ = rhi::ShaderHandle();
    device_ = nullptr;
}

bool GpuParticleSimulator::Recreate(rhi::Device* device)
{
    if (!made_ || device == nullptr)
    {
        return false;
    }
    Release();
    return Build(device);
}

bool GpuParticleSimulator::Record(rhi::CommandList* list, GpuParticleBuffer& buffer, const SpawnRecord& record,
                                  const GpuStepInputs& inputs, rhi::ResourceState from) const
{
    ENGINE_ASSERT(list != nullptr, "GpuParticleSimulator::Record: null list");
    if (!pipeline_.IsValid() || !buffer.SimGroup().IsValid() || record.window_count == 0)
    {
        return false;
    }
    SimPush push;
    push.record = record;
    push.stride_words = static_cast<u32>(buffer.Layout().array_bytes / 4);
    for (u32 i = 0; i < 3; ++i)
    {
        push.gravity[i] = inputs.gravity[i];
        push.position[i] = inputs.emitter_position[i];
        push.velocity[i] = inputs.emitter_velocity[i];
    }
    if (buffer.ParamsPending())
    {
        list->Barrier(buffer.ParamsBuffer(), rhi::ResourceState::CopyDst, rhi::ResourceState::ShaderRead);
        buffer.ClearParamsPending();
    }
    list->Barrier(buffer.Storage(), from, rhi::ResourceState::ShaderWrite);
    list->SetPipeline(pipeline_);
    list->SetBindGroup(0, buffer.SimGroup());
    list->SetPushConstants(0, &push, sizeof(push));
    list->Dispatch((record.window_count + 63) / 64, 1, 1);
    return true;
}

}  // namespace vse::particles_render
