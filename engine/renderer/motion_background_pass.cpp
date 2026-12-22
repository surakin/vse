#include "renderer/motion_background_pass.h"

#include "fullscreen.vert.dxil.inc"
#include "log/assert.h"
#include "motion_background.frag.spv.inc"
#include "renderer/gbuffer.h"
#include "renderer/renderer_log.h"

namespace vse::renderer
{

MotionBackgroundPass::MotionBackgroundPass(rhi::Device* device) : device_(device)
{
    ENGINE_ASSERT(device != nullptr, "MotionBackgroundPass: device is null");
    Build();
}

MotionBackgroundPass::~MotionBackgroundPass()
{
    registration_.Reset();
    Release();
}

void MotionBackgroundPass::Build()
{
    if (device_->Caps().shader_format != rhi::ShaderFormat::Spirv)
    {
        return;  // SPIR-V only so far
    }
    vertex_ = rhi::CreateShaderFromSet(*device_, shaders::kFullscreenVertShader, rhi::ShaderStage::Vertex);
    rhi::ShaderDesc sd;
    sd.stage = rhi::ShaderStage::Fragment;
    sd.SetCode(rhi::SpirvBlob(shaders::kMotionBackgroundFragSpv, shaders::kMotionBackgroundFragSpvWordCount));
    sd.debug_name = "motion_background.frag";
    fragment_ = device_->CreateShader(sd);
    const rhi::BindingDesc bindings[] = {{0, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment, 1}};
    rhi::BindGroupLayoutDesc ld;
    ld.entries = rhi::Span<rhi::BindingDesc>(bindings, 1);
    layout_ = device_->CreateBindGroupLayout(ld);
    if (!vertex_.IsValid() || !fragment_.IsValid() || !layout_.IsValid())
    {
        return;
    }
    rhi::GraphicsPipelineDesc gp;
    gp.vertex_shader = vertex_;
    gp.fragment_shader = fragment_;
    gp.cull_mode = rhi::CullMode::None;
    gp.color_targets[0].format = kGBufferMotionFormat;
    gp.color_target_count = 1;
    gp.bind_group_layouts[0] = layout_;
    gp.bind_group_layout_count = 1;
    gp.push_constant_bytes = sizeof(Push);
    gp.push_constant_stages = rhi::ShaderStage::Fragment;
    gp.debug_name = "motion background";
    pipeline_ = device_->CreateGraphicsPipeline(gp);
}

void MotionBackgroundPass::Release()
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
}

bool MotionBackgroundPass::Recreate(rhi::Device* device)
{
    device_ = device;
    Build();
    return true;  // a missing object is reported by Valid(), as on first creation
}

void MotionBackgroundPass::AddToGraph(RenderGraph* graph, GraphResource depth, GraphResource motion, u32 width,
                                      u32 height, const Mat4& reproject)
{
    ENGINE_ASSERT(graph != nullptr, "MotionBackgroundPass::AddToGraph: graph is null");
    depth_ = depth;
    motion_ = motion;
    width_ = width;
    height_ = height;
    push_.reproject = reproject;
    push_.texel[0] = 1.0f / static_cast<f32>(width);
    push_.texel[1] = 1.0f / static_cast<f32>(height);
    graph->AddPass("motion_background", &MotionBackgroundPass::Record, this)
        .Read(depth, GraphUsage::Sampled)
        .ReadWrite(motion, GraphUsage::ColorAttachment);
}

void MotionBackgroundPass::Record(const PassExecuteContext& context, void* user)
{
    MotionBackgroundPass* self = static_cast<MotionBackgroundPass*>(user);
    if (!self->pipeline_.IsValid())
    {
        RenderLog(LogVerbosity::Error, "MotionBackgroundPass: the pipeline is missing");
        return;
    }
    rhi::BindGroupEntry entry;
    entry.binding = 0;
    entry.texture = context.graph->ResolvedTexture(self->depth_);
    rhi::BindGroupDesc gd;
    gd.layout = self->layout_;
    gd.entries = rhi::Span<rhi::BindGroupEntry>(&entry, 1);
    gd.transient = true;
    const rhi::BindGroupHandle group = self->device_->CreateBindGroup(gd);
    rhi::RenderingDesc rd;
    rd.color_count = 1;
    rd.color[0].texture = context.graph->ResolvedTexture(self->motion_);
    rd.color[0].load = rhi::LoadOp::Load;
    context.list->BeginRendering(rd);
    context.list->SetPipeline(self->pipeline_);
    context.list->SetViewport(
        rhi::Viewport{0.0f, 0.0f, static_cast<f32>(self->width_), static_cast<f32>(self->height_), 0.0f, 1.0f});
    context.list->SetScissor(rhi::ScissorRect{0, 0, self->width_, self->height_});
    context.list->SetBindGroup(0, group);
    context.list->SetPushConstants(0, &self->push_, sizeof(Push));
    context.list->Draw(3, 1, 0, 0);
    context.list->EndRendering();
}

}  // namespace vse::renderer
