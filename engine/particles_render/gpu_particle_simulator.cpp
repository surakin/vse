#include "particles_render/gpu_particle_simulator.h"

#include "cstr/mem_ops.h"
#include "log/assert.h"
#include "particles_sim.comp.refl.inc"
#include "particles_sim.comp.dxil.inc"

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
    u32 mode;
    u32 link_kind;
    u32 link_count;
    f32 probability;
    f32 inherit_part;
    u32 inherit_colour;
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
    if (device->Caps().shader_format == rhi::ShaderFormat::MetalLib)  // no Metal library of these shaders yet
    {
        return false;
    }
    rhi::ShaderDesc sd;
    sd.stage = rhi::ShaderStage::Compute;
    sd.SetCode(shaders::kParticlesSimCompShader.For(device->Caps().shader_format));
    sd.debug_name = "particles_sim";
    shader_ = device->CreateShader(sd);
    rhi::BindingDesc entries[6] = {
        {0, rhi::BindingType::StorageBuffer, rhi::ShaderStage::Compute, 1, 4},
        {1, rhi::BindingType::ReadOnlyStorageBuffer, rhi::ShaderStage::Compute, 1, sizeof(GpuSimParams)},
        {2, rhi::BindingType::SampledTexture, rhi::ShaderStage::Compute, 1},
        {3, rhi::BindingType::StorageBuffer, rhi::ShaderStage::Compute, 1, 4},
        {4, rhi::BindingType::StorageBuffer, rhi::ShaderStage::Compute, 1, 4},
        {5, rhi::BindingType::StorageBuffer, rhi::ShaderStage::Compute, 1, 4}};
    rhi::BindGroupLayoutDesc ld;
    ld.entries = rhi::Span<rhi::BindingDesc>(entries, 6);
    layout_ = device->CreateBindGroupLayout(ld);
    rhi::BindingDesc depth_entries[2] = {
        {0, rhi::BindingType::SampledTexture, rhi::ShaderStage::Compute, 1},
        {1, rhi::BindingType::ReadOnlyStorageBuffer, rhi::ShaderStage::Compute, 1, sizeof(GpuDepthView)}};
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
    // What the event bindings of an emitter without links point at; no pass of such an emitter touches it.
    rhi::BufferDesc dbd;
    dbd.size = 64;
    dbd.usage = rhi::BufferUsage::Storage;
    dbd.location = rhi::MemoryLocation::GpuOnly;
    dbd.debug_name = "particle event placeholder";
    dummy_events_ = device->CreateBuffer(dbd);
    dummy_pending_ = true;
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
    // A structured view starts on a whole element, and a storage binding on the device's alignment: both.
    view_stride_ = align;
    while (view_stride_ % sizeof(GpuDepthView) != 0)
    {
        view_stride_ += align;
    }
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
    if (!pipeline_.IsValid() || !dummy_height_.IsValid() || !dummy_events_.IsValid() || !views_ok)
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
    if (device->Caps().shader_format == rhi::ShaderFormat::MetalLib)  // no Metal library of these shaders yet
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
        if (dummy_events_.IsValid())
        {
            device_->DestroyBuffer(dummy_events_);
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
    dummy_events_ = rhi::BufferHandle();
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

void GpuParticleSimulator::PrepareDummy(rhi::CommandList* list) const
{
    if (dummy_pending_)
    {
        list->Barrier(dummy_events_, rhi::ResourceState::Undefined, rhi::ResourceState::ShaderWrite);
        dummy_pending_ = false;
    }
}

bool GpuParticleSimulator::Record(rhi::CommandList* list, GpuParticleBuffer& buffer, const SpawnRecord& record,
                                  const GpuStepInputs& inputs, rhi::ResourceState from) const
{
    ENGINE_ASSERT(list != nullptr, "GpuParticleSimulator::Record: null list");
    if (!pipeline_.IsValid() || !buffer.SimGroup().IsValid() ||
        (record.window_count == 0 && !buffer.Events().IsValid()))
    {
        return false;
    }
    SimPush push = {};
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
    PrepareDummy(list);
    buffer.PrepareLinks(list);
    list->Barrier(buffer.Storage(), from, rhi::ResourceState::ShaderWrite);
    list->SetPipeline(pipeline_);
    list->SetBindGroup(0, buffer.SimGroup());
    list->SetBindGroup(1, depth_group);
    if (buffer.Events().IsValid())
    {
        // The list is emptied before the step fills it; whoever read the last one is done.
        list->Barrier(buffer.Events(), rhi::ResourceState::ShaderWrite, rhi::ResourceState::ShaderWrite);
        push.mode = 2;
        list->SetPushConstants(0, &push, sizeof(push));
        list->Dispatch(1, 1, 1);
        list->Barrier(buffer.Events(), rhi::ResourceState::ShaderWrite, rhi::ResourceState::ShaderWrite);
        push.mode = 1;
    }
    if (record.window_count != 0)
    {
        list->SetPushConstants(0, &push, sizeof(push));
        list->Dispatch((record.window_count + 63) / 64, 1, 1);
    }
    return true;
}

void GpuParticleSimulator::RecordInit(rhi::CommandList* list, GpuParticleBuffer& child, rhi::ResourceState from) const
{
    ENGINE_ASSERT(list != nullptr, "GpuParticleSimulator::RecordInit: null list");
    ENGINE_ASSERT(pipeline_.IsValid() && child.Args().IsValid(), "GpuParticleSimulator::RecordInit: not a child");
    SimPush push = {};
    push.record.capacity = child.Layout().capacity;
    push.stride_words = static_cast<u32>(child.Layout().array_bytes / 4);
    push.mode = 5;
    PrepareDummy(list);
    child.PrepareLinks(list);
    if (child.ParamsPending())
    {
        list->Barrier(child.ParamsBuffer(), rhi::ResourceState::CopyDst, rhi::ResourceState::ShaderRead);
        child.ClearParamsPending();
    }
    list->Barrier(child.Storage(), from, rhi::ResourceState::ShaderWrite);
    list->Barrier(child.Args(), rhi::ResourceState::ShaderWrite, rhi::ResourceState::ShaderWrite);
    list->SetPipeline(pipeline_);
    list->SetBindGroup(0, child.SimGroup());
    list->SetBindGroup(1, empty_group_);
    list->SetPushConstants(0, &push, sizeof(push));
    list->Dispatch((push.record.capacity + 63) / 64, 1, 1);
}

bool GpuParticleSimulator::RecordSpawn(rhi::CommandList* list, GpuParticleBuffer& parent, GpuParticleBuffer& child,
                                       const SpawnRecord& record, const GpuSpawnLink& link,
                                       rhi::ResourceState from) const
{
    ENGINE_ASSERT(list != nullptr, "GpuParticleSimulator::RecordSpawn: null list");
    if (!pipeline_.IsValid() || !parent.Events().IsValid() || !child.Args().IsValid())
    {
        return false;
    }
    // The child's own group with the parent's list in place of the placeholder; a second one for the indirect
    // dispatch, which may not have its arguments bound as storage too.
    rhi::BindGroupEntry entries[6];
    child.FillSimEntries(entries);
    entries[4].buffer = parent.Events();
    rhi::BindGroupDesc gd;
    gd.layout = layout_;
    gd.entries = rhi::Span<rhi::BindGroupEntry>(entries, 6);
    gd.transient = true;
    const rhi::BindGroupHandle sizing = device_->CreateBindGroup(gd);
    entries[5].buffer = dummy_events_;
    const rhi::BindGroupHandle spawning = device_->CreateBindGroup(gd);
    if (!sizing.IsValid() || !spawning.IsValid())
    {
        return false;
    }
    SimPush push = {};
    push.record = record;
    push.stride_words = static_cast<u32>(child.Layout().array_bytes / 4);
    push.link_kind = link.collision ? 1 : 0;
    push.link_count = link.count;
    push.probability = link.probability;
    push.inherit_part = link.inherit;
    push.inherit_colour = link.inherit_colour ? 1 : 0;
    for (u32 i = 0; i < 3; ++i)
    {
        push.position[i] = link.offset[i];
    }
    PrepareDummy(list);
    parent.PrepareLinks(list);
    child.PrepareLinks(list);
    list->Barrier(child.Storage(), from, rhi::ResourceState::ShaderWrite);
    list->Barrier(parent.Events(), rhi::ResourceState::ShaderWrite, rhi::ResourceState::ShaderWrite);
    list->Barrier(child.Args(), rhi::ResourceState::ShaderWrite, rhi::ResourceState::ShaderWrite);
    list->SetPipeline(pipeline_);
    list->SetBindGroup(0, sizing);
    list->SetBindGroup(1, empty_group_);
    push.mode = 3;
    list->SetPushConstants(0, &push, sizeof(push));
    list->Dispatch(1, 1, 1);
    list->Barrier(parent.Events(), rhi::ResourceState::ShaderWrite, rhi::ResourceState::ShaderWrite);
    list->Barrier(child.Args(), rhi::ResourceState::ShaderWrite, rhi::ResourceState::IndirectArgument);
    push.mode = 4;
    list->SetBindGroup(0, spawning);
    list->SetPushConstants(0, &push, sizeof(push));
    list->DispatchIndirect(child.Args(), 0);
    list->Barrier(child.Args(), rhi::ResourceState::IndirectArgument, rhi::ResourceState::ShaderWrite);
    return true;
}

}  // namespace vse::particles_render
