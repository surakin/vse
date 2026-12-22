#include "renderer/temporal_pass.h"

#include "fullscreen.vert.dxil.inc"
#include "log/assert.h"
#include "renderer/lighting.h"
#include "renderer/renderer_log.h"
#include "taa_resolve.frag.spv.inc"

namespace vse::renderer
{

TemporalPass::TemporalPass(rhi::Device* device) : device_(device)
{
    ENGINE_ASSERT(device != nullptr, "TemporalPass: device is null");
    Build();
}

TemporalPass::~TemporalPass()
{
    registration_.Reset();
    Release();
}

void TemporalPass::Build()
{
    if (device_->Caps().shader_format != rhi::ShaderFormat::Spirv)
    {
        return;  // SPIR-V only so far
    }
    vertex_ = rhi::CreateShaderFromSet(*device_, shaders::kFullscreenVertShader, rhi::ShaderStage::Vertex);
    rhi::ShaderDesc sd;
    sd.stage = rhi::ShaderStage::Fragment;
    sd.SetCode(rhi::SpirvBlob(shaders::kTaaResolveFragSpv, shaders::kTaaResolveFragSpvWordCount));
    sd.debug_name = "taa_resolve.frag";
    fragment_ = device_->CreateShader(sd);
    constexpr rhi::ShaderStage kStage = rhi::ShaderStage::Fragment;
    const rhi::BindingDesc bindings[] = {{0, rhi::BindingType::SampledTexture, kStage, 1},
                                         {1, rhi::BindingType::SampledTexture, kStage, 1},
                                         {2, rhi::BindingType::SampledTexture, kStage, 1},
                                         {3, rhi::BindingType::SampledTexture, kStage, 1},
                                         {4, rhi::BindingType::Sampler, kStage, 1}};
    rhi::BindGroupLayoutDesc ld;
    ld.entries = rhi::Span<rhi::BindingDesc>(bindings, 5);
    layout_ = device_->CreateBindGroupLayout(ld);
    rhi::SamplerDesc sampler;
    sampler.address_u = sampler.address_v = sampler.address_w = rhi::AddressMode::ClampToEdge;
    sampler.mip_filter = rhi::FilterMode::Nearest;
    sampler.debug_name = "temporal";
    sampler_ = device_->CreateSampler(sampler);
    if (!vertex_.IsValid() || !fragment_.IsValid() || !layout_.IsValid() || !sampler_.IsValid())
    {
        return;
    }
    rhi::GraphicsPipelineDesc gp;
    gp.vertex_shader = vertex_;
    gp.fragment_shader = fragment_;
    gp.cull_mode = rhi::CullMode::None;
    gp.color_targets[0].format = kLightAccumFormat;
    gp.color_target_count = 1;
    gp.bind_group_layouts[0] = layout_;
    gp.bind_group_layout_count = 1;
    gp.push_constant_bytes = sizeof(Push);
    gp.push_constant_stages = rhi::ShaderStage::Fragment;
    gp.debug_name = "temporal resolve";
    pipeline_ = device_->CreateGraphicsPipeline(gp);
}

void TemporalPass::Release()
{
    if (device_ == nullptr)
    {
        return;
    }
    if (pipeline_.IsValid())
    {
        device_->DestroyPipeline(pipeline_);
    }
    if (sampler_.IsValid())
    {
        device_->DestroySampler(sampler_);
    }
    if (layout_.IsValid())
    {
        device_->DestroyBindGroupLayout(layout_);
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
    layout_ = {};
    fragment_ = {};
    vertex_ = {};
}

bool TemporalPass::Recreate(rhi::Device* device)
{
    device_ = device;
    Build();
    return true;  // a missing object is reported by Valid(), as on first creation
}

GraphResource TemporalPass::AddToGraph(RenderGraph* graph, const TemporalInputs& inputs, ViewHistory* view)
{
    ENGINE_ASSERT(graph != nullptr && view != nullptr && view->image[0].IsValid() && view->image[1].IsValid(),
                  "TemporalPass::AddToGraph: graph or view is null, or the view has no images");
    inputs_ = inputs;
    width_ = view->width;
    height_ = view->height;
    rhi::TextureDesc desc;
    desc.width = width_;
    desc.height = height_;
    desc.format = kLightAccumFormat;
    desc.usage = rhi::TextureUsage::ColorAttachment | rhi::TextureUsage::Sampled;
    const u32 next = 1 - view->current;
    // Without a history the light itself stands in: the shader does not read it, and an image never written has no
    // defined state.
    history_ = view->image_valid
                   ? graph->ImportTexture("temporal_history", view->image[view->current],
                                          rhi::ResourceState::ShaderRead, rhi::ResourceState::ShaderRead, true, &desc)
                   : inputs.light;
    output_ = graph->ImportTexture("temporal_output", view->image[next], rhi::ResourceState::Undefined,
                                   rhi::ResourceState::ShaderRead, false, &desc);
    push_.sizes[0] = static_cast<f32>(width_);
    push_.sizes[1] = static_cast<f32>(height_);
    push_.sizes[2] = static_cast<f32>(inputs.input_width);
    push_.sizes[3] = static_cast<f32>(inputs.input_height);
    push_.params[0] = view->image_valid ? 1.0f : 0.0f;
    PassBuilder pass = graph->AddPass("temporal_resolve", &TemporalPass::Record, this);
    pass.Read(inputs.light, GraphUsage::Sampled)
        .Read(inputs.motion, GraphUsage::Sampled)
        .Read(inputs.reactive, GraphUsage::Sampled)
        .Write(output_, GraphUsage::ColorAttachment);
    if (view->image_valid)
    {
        pass.Read(history_, GraphUsage::Sampled);
    }
    if (!view->write)
    {
        view->write = MakeShared<TemporalWrite>();
    }
    view->write->done = false;
    write_ = view->write;
    view->current = next;
    view->image_valid = true;
    return output_;
}

void TemporalPass::Record(const PassExecuteContext& context, void* user)
{
    TemporalPass* self = static_cast<TemporalPass*>(user);
    if (!self->pipeline_.IsValid())
    {
        RenderLog(LogVerbosity::Error, "TemporalPass: the pipeline is missing");
        return;
    }
    const GraphResource textures[4] = {self->inputs_.light, self->history_, self->inputs_.motion,
                                       self->inputs_.reactive};
    rhi::BindGroupEntry e[5];
    for (u32 i = 0; i < 4; ++i)
    {
        e[i].binding = i;
        e[i].texture = context.graph->ResolvedTexture(textures[i]);
    }
    e[4].binding = 4;
    e[4].sampler = self->sampler_;
    rhi::BindGroupDesc gd;
    gd.layout = self->layout_;
    gd.entries = rhi::Span<rhi::BindGroupEntry>(e, 5);
    gd.transient = true;
    const rhi::BindGroupHandle group = self->device_->CreateBindGroup(gd);
    rhi::RenderingDesc rd;
    rd.color_count = 1;
    rd.color[0].texture = context.graph->ResolvedTexture(self->output_);
    rd.color[0].load = rhi::LoadOp::Clear;
    context.list->BeginRendering(rd);
    context.list->SetPipeline(self->pipeline_);
    context.list->SetViewport(
        rhi::Viewport{0.0f, 0.0f, static_cast<f32>(self->width_), static_cast<f32>(self->height_), 0.0f, 1.0f});
    context.list->SetScissor(rhi::ScissorRect{0, 0, self->width_, self->height_});
    context.list->SetBindGroup(0, group);
    context.list->SetPushConstants(0, &self->push_, sizeof(Push));
    context.list->Draw(3, 1, 0, 0);
    context.list->EndRendering();
    self->write_->done = true;
}

}  // namespace vse::renderer
