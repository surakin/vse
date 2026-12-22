#include "renderer/scale_pass.h"

#include "fullscreen.vert.dxil.inc"
#include "log/assert.h"
#include "renderer/renderer_log.h"
#include "scale.frag.spv.inc"

namespace vse::renderer
{

ScalePass::ScalePass(rhi::Device* device) : device_(device)
{
    ENGINE_ASSERT(device != nullptr, "ScalePass: device is null");
    Build();
}

ScalePass::~ScalePass()
{
    registration_.Reset();
    Release();
}

void ScalePass::Build()
{
    vertex_ = rhi::CreateShaderFromSet(*device_, shaders::kFullscreenVertShader, rhi::ShaderStage::Vertex);
    // SPIR-V only so far: a device that wants another format refuses the shader, and the pass is not Valid().
    rhi::ShaderDesc fs;
    fs.stage = rhi::ShaderStage::Fragment;
    fs.SetCode(rhi::SpirvBlob(shaders::kScaleFragSpv, shaders::kScaleFragSpvWordCount));
    fs.debug_name = "scale.frag";
    if (device_->Caps().shader_format == rhi::ShaderFormat::Spirv)
    {
        fragment_ = device_->CreateShader(fs);
    }
    rhi::BindingDesc binding = {0, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment, 1};
    rhi::BindGroupLayoutDesc ld;
    ld.entries = rhi::Span<rhi::BindingDesc>(&binding, 1);
    layout_ = device_->CreateBindGroupLayout(ld);
}

void ScalePass::Release()
{
    if (device_ == nullptr)
    {
        return;
    }
    if (pipeline_.IsValid())
    {
        device_->DestroyPipeline(pipeline_);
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
    layout_ = {};
    fragment_ = {};
    vertex_ = {};
    pipeline_format_ = rhi::Format::Undefined;
}

bool ScalePass::Recreate(rhi::Device* device)
{
    device_ = device;
    Build();
    return true;  // a missing shader is reported by Valid(), as on first creation
}

bool ScalePass::Valid() const
{
    return vertex_.IsValid() && fragment_.IsValid() && layout_.IsValid();
}

void ScalePass::AddToGraph(RenderGraph* graph, GraphResource source, u32 source_width, u32 source_height,
                           GraphResource output, u32 width, u32 height, rhi::Format output_format)
{
    ENGINE_ASSERT(graph != nullptr && output_format != rhi::Format::Undefined,
                  "ScalePass::AddToGraph: graph is null or the output format is undefined");
    source_ = source;
    source_width_ = source_width;
    source_height_ = source_height;
    output_ = output;
    width_ = width;
    height_ = height;
    if (pipeline_format_ != output_format && Valid())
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
        gp.bind_group_layouts[0] = layout_;
        gp.bind_group_layout_count = 1;
        gp.push_constant_bytes = sizeof(Push);
        gp.push_constant_stages = rhi::ShaderStage::Fragment;
        gp.debug_name = "scale";
        pipeline_ = device_->CreateGraphicsPipeline(gp);
        pipeline_format_ = pipeline_.IsValid() ? output_format : rhi::Format::Undefined;
    }
    graph->AddPass("scale", &ScalePass::Record, this)
        .Read(source, GraphUsage::Sampled)
        .Write(output, GraphUsage::ColorAttachment);
}

void ScalePass::Record(const PassExecuteContext& context, void* user)
{
    ScalePass* self = static_cast<ScalePass*>(user);
    if (!self->pipeline_.IsValid())
    {
        RenderLog(LogVerbosity::Error, "ScalePass: no pipeline for the output format; nothing is drawn");
        return;
    }
    rhi::BindGroupEntry e;
    e.binding = 0;
    e.texture = context.graph->ResolvedTexture(self->source_);
    rhi::BindGroupDesc gd;
    gd.layout = self->layout_;
    gd.entries = rhi::Span<rhi::BindGroupEntry>(&e, 1);
    gd.transient = true;
    const rhi::BindGroupHandle group = self->device_->CreateBindGroup(gd);
    Push push;
    push.ratio[0] = static_cast<f32>(self->source_width_) / static_cast<f32>(self->width_);
    push.ratio[1] = static_cast<f32>(self->source_height_) / static_cast<f32>(self->height_);
    push.size[0] = static_cast<f32>(self->source_width_);
    push.size[1] = static_cast<f32>(self->source_height_);
    rhi::RenderingDesc rd;
    rd.color_count = 1;
    rd.color[0].texture = context.graph->IsImport(self->output_) ? context.graph->ImportedTexture(self->output_)
                                                                 : context.graph->ResolvedTexture(self->output_);
    rd.color[0].load = rhi::LoadOp::Clear;
    context.list->BeginRendering(rd);
    context.list->SetPipeline(self->pipeline_);
    context.list->SetViewport(
        rhi::Viewport{0.0f, 0.0f, static_cast<f32>(self->width_), static_cast<f32>(self->height_), 0.0f, 1.0f});
    context.list->SetScissor(rhi::ScissorRect{0, 0, self->width_, self->height_});
    context.list->SetBindGroup(0, group);
    context.list->SetPushConstants(0, &push, sizeof(Push));
    context.list->Draw(3, 1, 0, 0);
    context.list->EndRendering();
}

}  // namespace vse::renderer
