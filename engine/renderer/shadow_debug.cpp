#include "renderer/shadow_debug.h"

#include "fullscreen.vert.dxil.inc"
#include "shadow_debug.frag.refl.inc"
#include "shadow_debug.frag.spv.inc"

#include "algorithm.h"
#include "log/assert.h"
#include "renderer/renderer_log.h"
#include "renderer/shadow_pass.h"
#include "renderer/shadows.h"

namespace vse::renderer
{

ShadowDebugView::ShadowDebugView(rhi::Device* device) : device_(device)
{
    ENGINE_ASSERT(device != nullptr, "ShadowDebugView: device is null");
    Build();
}

ShadowDebugView::~ShadowDebugView()
{
    registration_.Reset();
    Release();
}

void ShadowDebugView::Build()
{
    static_assert(sizeof(Params) == shaders::kShadowDebugFragPushSize, "Params is the shader's push constant");
    if (!HasShadowShaders(device_->Caps().shader_format))
    {
        return;
    }
    vertex_ = rhi::CreateShaderFromSet(*device_, shaders::kFullscreenVertShader, rhi::ShaderStage::Vertex);
    rhi::ShaderDesc desc;
    desc.stage = rhi::ShaderStage::Fragment;
    desc.SetCode(rhi::SpirvBlob(shaders::kShadowDebugFragSpv, shaders::kShadowDebugFragSpvWordCount));
    desc.debug_name = "shadow_debug.frag";
    fragment_ = device_->CreateShader(desc);
    sampler_ = CreateShadowSampler(device_);
    rhi::BindingDesc surface[] = {{0, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment, 1},
                                  {1, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment, 1}};
    rhi::BindingDesc shadow[] = {{8, rhi::BindingType::ReadOnlyStorageBuffer, rhi::ShaderStage::Fragment, 1,
                                  static_cast<u32>(sizeof(ShadowViewData))},
                                 {9, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment, 1},
                                 {10, rhi::BindingType::Sampler, rhi::ShaderStage::Fragment, 1}};
    rhi::BindGroupLayoutDesc ld;
    ld.entries = rhi::Span<rhi::BindingDesc>(surface, 2);
    layouts_[0] = device_->CreateBindGroupLayout(ld);
    ld.entries = rhi::Span<rhi::BindingDesc>(shadow, 3);
    layouts_[1] = device_->CreateBindGroupLayout(ld);
    if (!Valid())
    {
        RenderLog(LogVerbosity::Error, "ShadowDebugView: creating the shaders, sampler or layouts failed");
    }
}

void ShadowDebugView::Release()
{
    if (device_ == nullptr)
    {
        return;
    }
    if (pipeline_.IsValid())
    {
        device_->DestroyPipeline(pipeline_);
    }
    for (rhi::BindGroupLayoutHandle& layout : layouts_)
    {
        if (layout.IsValid())
        {
            device_->DestroyBindGroupLayout(layout);
        }
        layout = {};
    }
    if (sampler_.IsValid())
    {
        device_->DestroySampler(sampler_);
    }
    if (fragment_.IsValid())
    {
        device_->DestroyShader(fragment_);
    }
    if (vertex_.IsValid())
    {
        device_->DestroyShader(vertex_);
    }
    pipeline_ = {};
    sampler_ = {};
    fragment_ = {};
    vertex_ = {};
    pipeline_format_ = rhi::Format::Undefined;
    device_ = nullptr;
}

bool ShadowDebugView::Recreate(rhi::Device* device)
{
    device_ = device;
    Build();
    return true;
}

bool ShadowDebugView::Valid() const
{
    return vertex_.IsValid() && fragment_.IsValid() && sampler_.IsValid() && layouts_[0].IsValid() &&
           layouts_[1].IsValid();
}

void ShadowDebugView::AddToGraph(RenderGraph* graph, const GBufferTargets& targets, const FrameData& frame,
                                 const ShadowDebugInput& input, GraphResource output, rhi::Format output_format)
{
    ENGINE_ASSERT(graph != nullptr && output_format != rhi::Format::Undefined,
                  "ShadowDebugView::AddToGraph: graph is null or the output format is undefined");
    targets_ = targets;
    output_ = output;
    input_ = input;
    width_ = frame.viewport.x;
    height_ = frame.viewport.y;
    if (!Valid() || input.map_width == 0 || input.map_height == 0)
    {
        input_.sun_map = {};
    }
    if (input_.sun_map.IsValid() && pipeline_format_ != output_format)
    {
        if (pipeline_.IsValid())
        {
            device_->DestroyPipeline(pipeline_);
        }
        rhi::GraphicsPipelineDesc gp;
        gp.vertex_shader = vertex_;
        gp.fragment_shader = fragment_;
        gp.cull_mode = rhi::CullMode::None;
        gp.color_targets[0].format = output_format;
        gp.color_target_count = 1;
        gp.bind_group_layouts[0] = layouts_[0];
        gp.bind_group_layouts[1] = layouts_[1];
        gp.bind_group_layout_count = 2;
        gp.push_constant_bytes = sizeof(Params);
        gp.push_constant_stages = rhi::ShaderStage::Fragment;
        gp.debug_name = "shadow_debug";
        pipeline_ = device_->CreateGraphicsPipeline(gp);
        pipeline_format_ = pipeline_.IsValid() ? output_format : rhi::Format::Undefined;
        if (!pipeline_.IsValid())
        {
            RenderLog(LogVerbosity::Error, "ShadowDebugView: the device made no pipeline; the picture is black");
        }
    }
    params_.inverse_view_projection = frame.inverse_view_projection;
    // The view matrix's third row is the axis pointing back at the viewer.
    params_.axis = Vec4(-frame.view.col[0].z, -frame.view.col[1].z, -frame.view.col[2].z, -frame.view.col[3].z);
    params_.to_light = Vec4(input.to_light, 0.0f);
    params_.first_view = input.sun.first_view;
    params_.view_count = input.sun.view_count;
    // A third of the picture's shorter side, in the map's own proportions.
    if (input_.sun_map.IsValid())
    {
        const f32 side = FMin(width_, height_) / 3.0f / static_cast<f32>(Max(input.map_width, input.map_height));
        params_.corner_width = static_cast<u32>(side * static_cast<f32>(input.map_width));
        params_.corner_height = static_cast<u32>(side * static_cast<f32>(input.map_height));
    }
    PassBuilder pass = graph->AddPass("shadow_debug", &ShadowDebugView::Record, this);
    if (input_.sun_map.IsValid())
    {
        pass.Read(input_.sun_map, GraphUsage::Sampled)
            .Read(targets.normal, GraphUsage::Sampled)
            .Read(targets.depth, GraphUsage::Sampled);
    }
    pass.Write(output, GraphUsage::ColorAttachment);
}

void ShadowDebugView::Record(const PassExecuteContext& context, void* user)
{
    const ShadowDebugView* self = static_cast<const ShadowDebugView*>(user);
    rhi::BindGroupHandle groups[2];
    if (self->input_.sun_map.IsValid() && self->pipeline_.IsValid())
    {
        rhi::BindGroupEntry surface[2];
        surface[0].binding = 0;
        surface[0].texture = context.graph->ResolvedTexture(self->targets_.normal);
        surface[1].binding = 1;
        surface[1].texture = context.graph->ResolvedTexture(self->targets_.depth);
        rhi::BindGroupEntry shadow[3];
        shadow[0].binding = 8;
        shadow[0].buffer = self->input_.views.buffer;
        shadow[0].offset = self->input_.views.offset;
        shadow[0].size = self->input_.views.size;
        shadow[1].binding = 9;
        shadow[1].texture = context.graph->ResolvedTexture(self->input_.sun_map);
        shadow[2].binding = 10;
        shadow[2].sampler = self->sampler_;
        rhi::BindGroupDesc gd;
        gd.transient = true;
        gd.layout = self->layouts_[0];
        gd.entries = rhi::Span<rhi::BindGroupEntry>(surface, 2);
        groups[0] = self->device_->CreateBindGroup(gd);
        gd.layout = self->layouts_[1];
        gd.entries = rhi::Span<rhi::BindGroupEntry>(shadow, 3);
        groups[1] = self->device_->CreateBindGroup(gd);
    }
    rhi::RenderingDesc rd;
    rd.color_count = 1;
    rd.color[0].texture = context.graph->ResolvedTexture(self->output_);
    rd.color[0].load = rhi::LoadOp::Clear;
    context.list->BeginRendering(rd);
    if (groups[0].IsValid() && groups[1].IsValid())
    {
        context.list->SetPipeline(self->pipeline_);
        context.list->SetViewport(rhi::Viewport{0.0f, 0.0f, self->width_, self->height_, 0.0f, 1.0f});
        context.list->SetScissor(
            rhi::ScissorRect{0, 0, static_cast<u32>(self->width_), static_cast<u32>(self->height_)});
        context.list->SetBindGroup(0, groups[0]);
        context.list->SetBindGroup(1, groups[1]);
        context.list->SetPushConstants(0, &self->params_, sizeof(Params));
        context.list->Draw(3, 1, 0, 0);
    }
    context.list->EndRendering();
}

}  // namespace vse::renderer
