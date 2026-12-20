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
static_assert(sizeof(GpuDepthView) == 4 * (32 + 3 + 3 + 2 + 2), "the shader's depth view");

// The inverse of a column-major 4x4 matrix by cofactors; false when it is singular.
bool Invert4(const f32* m, f32* inv)
{
    f32 t[16];
    t[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] +
           m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
    t[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] -
           m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
    t[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] +
           m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
    t[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] -
            m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
    t[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] -
           m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
    t[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] +
           m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
    t[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] -
           m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
    t[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] +
            m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
    t[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] + m[13] * m[2] * m[7] -
           m[13] * m[3] * m[6];
    t[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] -
           m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
    t[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] +
            m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
    t[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] -
            m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
    t[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] - m[9] * m[2] * m[7] +
           m[9] * m[3] * m[6];
    t[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] + m[8] * m[2] * m[7] -
           m[8] * m[3] * m[6];
    t[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] - m[8] * m[1] * m[7] +
            m[8] * m[3] * m[5];
    t[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] -
            m[8] * m[2] * m[5];
    const f32 det = m[0] * t[0] + m[1] * t[4] + m[2] * t[8] + m[3] * t[12];
    if (!IsFinite(det) || Abs(det) < 1.0e-30f)
    {
        return false;
    }
    const f32 inv_det = 1.0f / det;
    for (u32 i = 0; i < 16; ++i)
    {
        inv[i] = t[i] * inv_det;
    }
    return true;
}

const GpuDepthView kEmptyView;
constexpr u32 kViewsPerFrame = 64;

}  // namespace

bool MakeGpuDepthView(const Mat4& view_projection, const Vec3& eye, const Vec3& forward, u32 width, u32 height,
                      GpuDepthView* out)
{
    ENGINE_ASSERT(out != nullptr, "MakeGpuDepthView: null out");
    *out = GpuDepthView();
    if (width == 0 || height == 0)
    {
        return false;
    }
    GpuDepthView v;
    MemCopy(v.view_projection, &view_projection, sizeof(v.view_projection));
    if (!Invert4(v.view_projection, v.inverse_view_projection))
    {
        return false;
    }
    v.eye[0] = eye.x;
    v.eye[1] = eye.y;
    v.eye[2] = eye.z;
    v.forward[0] = forward.x;
    v.forward[1] = forward.y;
    v.forward[2] = forward.z;
    v.width = static_cast<f32>(width);
    v.height = static_cast<f32>(height);
    *out = v;
    return true;
}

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
    rhi::BindingDesc entries[3] = {{0, rhi::BindingType::StorageBuffer, rhi::ShaderStage::Compute, 1},
                                   {1, rhi::BindingType::StorageBuffer, rhi::ShaderStage::Compute, 1},
                                   {2, rhi::BindingType::SampledTexture, rhi::ShaderStage::Compute, 1}};
    rhi::BindGroupLayoutDesc ld;
    ld.entries = rhi::Span<rhi::BindingDesc>(entries, 3);
    layout_ = device->CreateBindGroupLayout(ld);
    rhi::BindingDesc depth_entries[2] = {{0, rhi::BindingType::SampledTexture, rhi::ShaderStage::Compute, 1},
                                         {1, rhi::BindingType::StorageBuffer, rhi::ShaderStage::Compute, 1}};
    rhi::BindGroupLayoutDesc dld;
    dld.entries = rhi::Span<rhi::BindingDesc>(depth_entries, 2);
    depth_layout_ = device->CreateBindGroupLayout(dld);
    if (shader_.IsValid() && layout_.IsValid() && depth_layout_.IsValid())
    {
        rhi::ComputePipelineDesc cp;
        cp.bind_group_layouts[0] = layout_;
        cp.bind_group_layouts[1] = depth_layout_;
        cp.bind_group_layout_count = 2;
        cp.shader = shader_;
        cp.push_constant_bytes = sizeof(SimPush);
        pipeline_ = device->CreateComputePipeline(cp);
    }
    device_ = device;
    // The height texture of an emitter without a height field: one texel the shader never reads.
    rhi::TextureDesc td;
    td.width = 1;
    td.height = 1;
    td.format = rhi::Format::R16_UNorm;
    td.usage = rhi::TextureUsage::Sampled | rhi::TextureUsage::CopyDst;
    td.debug_name = "particle height placeholder";
    dummy_height_ = device->CreateTexture(td);
    const u16 zero = 0;
    if (dummy_height_.IsValid() && !device->UploadTexture(dummy_height_, 0, 0, &zero, 0).ok)
    {
        device->DestroyTexture(dummy_height_);
        dummy_height_ = rhi::TextureHandle();
    }
    // The depth image of a step without one: a sky pixel (depth 1), and a view buffer for each of three frames.
    rhi::TextureDesc dd;
    dd.width = 1;
    dd.height = 1;
    dd.format = rhi::Format::R32_Float;
    dd.usage = rhi::TextureUsage::Sampled | rhi::TextureUsage::CopyDst;
    dd.debug_name = "particle depth placeholder";
    dummy_depth_ = device->CreateTexture(dd);
    const f32 sky = 1.0f;
    const u64 align = device->Caps().min_storage_buffer_offset_alignment == 0
                          ? 1
                          : device->Caps().min_storage_buffer_offset_alignment;
    view_stride_ = (sizeof(GpuDepthView) + align - 1) / align * align;
    views_frame_ = ~0ull;
    views_used_ = 0;
    bool views_ok = dummy_depth_.IsValid() && device->UploadTexture(dummy_depth_, 0, 0, &sky, 0).ok;
    for (u32 f = 0; f < 3; ++f)
    {
        rhi::BufferDesc bd;
        bd.size = view_stride_ * kViewsPerFrame;
        bd.usage = rhi::BufferUsage::Storage | rhi::BufferUsage::CopyDst;
        bd.location = rhi::MemoryLocation::CpuToGpu;
        bd.debug_name = "particle depth view";
        depth_view_[f] = device->CreateBuffer(bd);
        views_ok = views_ok && depth_view_[f].IsValid();
    }
    rhi::BufferDesc ebd;
    ebd.size = sizeof(GpuDepthView);
    ebd.usage = rhi::BufferUsage::Storage | rhi::BufferUsage::CopyDst;
    ebd.location = rhi::MemoryLocation::CpuToGpu;
    ebd.debug_name = "particle empty depth view";
    empty_view_ = device->CreateBuffer(ebd);
    views_ok = views_ok && empty_view_.IsValid() &&
               device->UploadBuffer(empty_view_, 0, &kEmptyView, sizeof(kEmptyView)).ok;
    if (views_ok && depth_layout_.IsValid())
    {
        rhi::BindGroupEntry ee[2];
        ee[0].binding = 0;
        ee[0].texture = dummy_depth_;
        ee[1].binding = 1;
        ee[1].buffer = empty_view_;
        rhi::BindGroupDesc eg;
        eg.layout = depth_layout_;
        eg.entries = rhi::Span<rhi::BindGroupEntry>(ee, 2);
        empty_group_ = device->CreateBindGroup(eg);
        views_ok = empty_group_.IsValid();
    }
    if (!pipeline_.IsValid() || !dummy_height_.IsValid() || !views_ok)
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
        if (dummy_height_.IsValid())
        {
            device_->DestroyTexture(dummy_height_);
        }
        if (empty_group_.IsValid())
        {
            device_->DestroyBindGroup(empty_group_);
        }
        if (empty_view_.IsValid())
        {
            device_->DestroyBuffer(empty_view_);
        }
        if (dummy_depth_.IsValid())
        {
            device_->DestroyTexture(dummy_depth_);
        }
        for (u32 f = 0; f < 3; ++f)
        {
            if (depth_view_[f].IsValid())
            {
                device_->DestroyBuffer(depth_view_[f]);
            }
        }
        if (depth_layout_.IsValid())
        {
            device_->DestroyBindGroupLayout(depth_layout_);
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
    pipeline_ = rhi::PipelineHandle();
    layout_ = rhi::BindGroupLayoutHandle();
    shader_ = rhi::ShaderHandle();
    dummy_height_ = rhi::TextureHandle();
    dummy_depth_ = rhi::TextureHandle();
    empty_view_ = rhi::BufferHandle();
    empty_group_ = rhi::BindGroupHandle();
    depth_layout_ = rhi::BindGroupLayoutHandle();
    for (u32 f = 0; f < 3; ++f)
    {
        depth_view_[f] = rhi::BufferHandle();
    }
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
    // Everything that can fail comes before the first command, so a false return leaves the list as it was.
    rhi::BindGroupHandle depth_group = empty_group_;
    if (inputs.depth.IsValid())
    {
        if (inputs.frame_index != views_frame_)
        {
            views_frame_ = inputs.frame_index;
            views_used_ = 0;
        }
        if (views_used_ >= kViewsPerFrame)
        {
            return false;
        }
        const rhi::BufferHandle views = depth_view_[inputs.frame_index % 3];
        const u64 offset = static_cast<u64>(views_used_) * view_stride_;
        if (!device_->UploadBuffer(views, offset, &inputs.depth_view, sizeof(GpuDepthView)).ok)
        {
            return false;
        }
        rhi::BindGroupEntry de[2];
        de[0].binding = 0;
        de[0].texture = inputs.depth;
        de[1].binding = 1;
        de[1].buffer = views;
        de[1].offset = offset;
        de[1].size = sizeof(GpuDepthView);
        rhi::BindGroupDesc dg;
        dg.layout = depth_layout_;
        dg.entries = rhi::Span<rhi::BindGroupEntry>(de, 2);
        dg.transient = true;
        depth_group = device_->CreateBindGroup(dg);
        if (!depth_group.IsValid())
        {
            return false;
        }
        ++views_used_;
    }
    if (buffer.ParamsPending())
    {
        list->Barrier(buffer.ParamsBuffer(), rhi::ResourceState::CopyDst, rhi::ResourceState::ShaderRead);
        buffer.ClearParamsPending();
    }
    list->Barrier(buffer.Storage(), from, rhi::ResourceState::ShaderWrite);
    list->SetPipeline(pipeline_);
    list->SetBindGroup(0, buffer.SimGroup());
    list->SetBindGroup(1, depth_group);
    list->SetPushConstants(0, &push, sizeof(push));
    list->Dispatch((record.window_count + 63) / 64, 1, 1);
    return true;
}

}  // namespace vse::particles_render
