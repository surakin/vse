#include "renderer/smaa_pass.h"

#include "fullscreen.vert.dxil.inc"
#include "log/assert.h"
#include "renderer/renderer_log.h"
#include "renderer/smaa_tables.inc"
#include "smaa_blend.frag.spv.inc"
#include "smaa_edges.frag.spv.inc"
#include "smaa_weights.frag.spv.inc"

namespace vse::renderer
{

SmaaPass::SmaaPass(rhi::Device* device) : device_(device)
{
    ENGINE_ASSERT(device != nullptr, "SmaaPass: device is null");
    Build();
}

SmaaPass::~SmaaPass()
{
    registration_.Reset();
    Release();
}

rhi::PipelineHandle SmaaPass::MakePipeline(const Stage& stage, rhi::Format format, bool push_constants,
                                           const char* name)
{
    if (!vertex_.IsValid() || !stage.fragment.IsValid() || !stage.layout.IsValid())
    {
        return rhi::PipelineHandle{};
    }
    rhi::GraphicsPipelineDesc gp;
    gp.vertex_shader = vertex_;
    gp.fragment_shader = stage.fragment;
    gp.cull_mode = rhi::CullMode::None;
    gp.color_targets[0].format = format;
    gp.color_target_count = 1;
    gp.bind_group_layouts[0] = stage.layout;
    gp.bind_group_layout_count = 1;
    if (push_constants)
    {
        gp.push_constant_bytes = sizeof(Push);
        gp.push_constant_stages = rhi::ShaderStage::Fragment;
    }
    gp.debug_name = name;
    return device_->CreateGraphicsPipeline(gp);
}

void SmaaPass::Build()
{
    rhi::Device* device = device_;
    if (device->Caps().shader_format != rhi::ShaderFormat::Spirv)
    {
        return;  // SPIR-V only so far
    }
    vertex_ = rhi::CreateShaderFromSet(*device, shaders::kFullscreenVertShader, rhi::ShaderStage::Vertex);
    auto fragment = [device](const u32* words, usize count, const char* name)
    {
        rhi::ShaderDesc desc;
        desc.stage = rhi::ShaderStage::Fragment;
        desc.SetCode(rhi::SpirvBlob(words, count));
        desc.debug_name = name;
        return device->CreateShader(desc);
    };
    auto layout = [device](const rhi::BindingDesc* bindings, u32 count)
    {
        rhi::BindGroupLayoutDesc desc;
        desc.entries = rhi::Span<rhi::BindingDesc>(bindings, count);
        return device->CreateBindGroupLayout(desc);
    };
    constexpr rhi::ShaderStage kStage = rhi::ShaderStage::Fragment;
    const rhi::BindingDesc edge_bindings[] = {{0, rhi::BindingType::SampledTexture, kStage, 1}};
    const rhi::BindingDesc weight_bindings[] = {{0, rhi::BindingType::SampledTexture, kStage, 1},
                                                {1, rhi::BindingType::SampledTexture, kStage, 1},
                                                {2, rhi::BindingType::SampledTexture, kStage, 1},
                                                {3, rhi::BindingType::Sampler, kStage, 1}};
    const rhi::BindingDesc blend_bindings[] = {{0, rhi::BindingType::SampledTexture, kStage, 1},
                                               {1, rhi::BindingType::SampledTexture, kStage, 1},
                                               {2, rhi::BindingType::Sampler, kStage, 1}};
    edges_.fragment = fragment(shaders::kSmaaEdgesFragSpv, shaders::kSmaaEdgesFragSpvWordCount, "smaa_edges.frag");
    edges_.layout = layout(edge_bindings, 1);
    weights_.fragment = fragment(shaders::kSmaaWeightsFragSpv, shaders::kSmaaWeightsFragSpvWordCount,
                                 "smaa_weights.frag");
    weights_.layout = layout(weight_bindings, 4);
    blend_.fragment = fragment(shaders::kSmaaBlendFragSpv, shaders::kSmaaBlendFragSpvWordCount, "smaa_blend.frag");
    blend_.layout = layout(blend_bindings, 3);
    edges_.pipeline = MakePipeline(edges_, rhi::Format::RG8_UNorm, false, "smaa edges");
    weights_.pipeline = MakePipeline(weights_, rhi::Format::RGBA8_UNorm, true, "smaa weights");

    rhi::SamplerDesc sampler;
    sampler.address_u = sampler.address_v = sampler.address_w = rhi::AddressMode::ClampToEdge;
    sampler.mip_filter = rhi::FilterMode::Nearest;
    sampler.debug_name = "smaa";
    sampler_ = device->CreateSampler(sampler);

    auto table = [device](u32 width, u32 height, rhi::Format format, const u8* data, u32 pitch, const char* name)
    {
        rhi::TextureDesc desc;
        desc.width = width;
        desc.height = height;
        desc.format = format;
        desc.usage = rhi::TextureUsage::Sampled | rhi::TextureUsage::CopyDst;
        desc.debug_name = name;
        const rhi::TextureHandle texture = device->CreateTexture(desc);
        if (texture.IsValid())
        {
            device->UploadTexture(texture, 0, 0, data, pitch);
        }
        return texture;
    };
    area_ = table(160, 560, rhi::Format::RG8_UNorm, kSmaaAreaTable, 320, "smaa area");
    search_ = table(64, 16, rhi::Format::R8_UNorm, kSmaaSearchTable, 64, "smaa search");
}

void SmaaPass::Release()
{
    if (device_ == nullptr)
    {
        return;
    }
    for (Stage* stage : {&edges_, &weights_, &blend_})
    {
        if (stage->pipeline.IsValid())
        {
            device_->DestroyPipeline(stage->pipeline);
        }
        if (stage->layout.IsValid())
        {
            device_->DestroyBindGroupLayout(stage->layout);
        }
        if (stage->fragment.IsValid())
        {
            device_->DestroyShader(stage->fragment);
        }
        *stage = Stage{};
    }
    if (vertex_.IsValid())
    {
        device_->DestroyShader(vertex_);
    }
    if (sampler_.IsValid())
    {
        device_->DestroySampler(sampler_);
    }
    if (area_.IsValid())
    {
        device_->DestroyTexture(area_);
    }
    if (search_.IsValid())
    {
        device_->DestroyTexture(search_);
    }
    vertex_ = {};
    sampler_ = {};
    area_ = {};
    search_ = {};
    blend_format_ = rhi::Format::Undefined;
}

bool SmaaPass::Recreate(rhi::Device* device)
{
    device_ = device;
    Build();
    return true;  // a missing object is reported by Valid(), as on first creation
}

bool SmaaPass::Valid() const
{
    return edges_.pipeline.IsValid() && weights_.pipeline.IsValid() && blend_.fragment.IsValid() &&
           blend_.layout.IsValid() && sampler_.IsValid() && area_.IsValid() && search_.IsValid();
}

bool SmaaPass::Prepare(rhi::Format output_format)
{
    if (!Valid())
    {
        return false;
    }
    if (blend_format_ != output_format)
    {
        if (blend_.pipeline.IsValid())
        {
            device_->DestroyPipeline(blend_.pipeline);
        }
        blend_.pipeline = MakePipeline(blend_, output_format, true, "smaa blend");
        blend_format_ = blend_.pipeline.IsValid() ? output_format : rhi::Format::Undefined;
    }
    return blend_.pipeline.IsValid();
}

void SmaaPass::AddToGraph(RenderGraph* graph, GraphResource source, GraphResource output, u32 width, u32 height,
                          rhi::Format output_format)
{
    ENGINE_ASSERT(graph != nullptr && output_format != rhi::Format::Undefined,
                  "SmaaPass::AddToGraph: graph is null or the output format is undefined");
    Prepare(output_format);  // a caller that did not ask first; a failure is logged when the pass records
    source_ = source;
    output_ = output;
    width_ = width;
    height_ = height;
    rhi::TextureDesc desc;
    desc.width = width;
    desc.height = height;
    desc.usage = rhi::TextureUsage::ColorAttachment | rhi::TextureUsage::Sampled;
    desc.format = rhi::Format::RG8_UNorm;
    desc.debug_name = "smaa_edges";
    edges_target_ = graph->CreateTexture("smaa_edges", desc);
    desc.format = rhi::Format::RGBA8_UNorm;
    desc.debug_name = "smaa_weights";
    weights_target_ = graph->CreateTexture("smaa_weights", desc);
    graph->AddPass("smaa_edges", &SmaaPass::RecordEdges, this)
        .Read(source, GraphUsage::Sampled)
        .Write(edges_target_, GraphUsage::ColorAttachment);
    graph->AddPass("smaa_weights", &SmaaPass::RecordWeights, this)
        .Read(edges_target_, GraphUsage::Sampled)
        .Write(weights_target_, GraphUsage::ColorAttachment);
    graph->AddPass("smaa_blend", &SmaaPass::RecordBlend, this)
        .Read(source, GraphUsage::Sampled)
        .Read(weights_target_, GraphUsage::Sampled)
        .Write(output, GraphUsage::ColorAttachment);
}

void SmaaPass::Draw(const PassExecuteContext& context, const Stage& stage, GraphResource target,
                    const rhi::BindGroupEntry* entries, u32 count, bool push_constants)
{
    if (!stage.pipeline.IsValid())
    {
        RenderLog(LogVerbosity::Error, "SmaaPass: a pipeline is missing; nothing is drawn");
        return;
    }
    rhi::BindGroupDesc gd;
    gd.layout = stage.layout;
    gd.entries = rhi::Span<rhi::BindGroupEntry>(entries, count);
    gd.transient = true;
    const rhi::BindGroupHandle group = device_->CreateBindGroup(gd);
    rhi::RenderingDesc rd;
    rd.color_count = 1;
    rd.color[0].texture = context.graph->IsImport(target) ? context.graph->ImportedTexture(target)
                                                          : context.graph->ResolvedTexture(target);
    rd.color[0].load = rhi::LoadOp::Clear;  // the edge pass leaves pixels without an edge at zero
    context.list->BeginRendering(rd);
    context.list->SetPipeline(stage.pipeline);
    context.list->SetViewport(
        rhi::Viewport{0.0f, 0.0f, static_cast<f32>(width_), static_cast<f32>(height_), 0.0f, 1.0f});
    context.list->SetScissor(rhi::ScissorRect{0, 0, width_, height_});
    context.list->SetBindGroup(0, group);
    if (push_constants)
    {
        Push push;
        push.metrics[0] = 1.0f / static_cast<f32>(width_);
        push.metrics[1] = 1.0f / static_cast<f32>(height_);
        push.metrics[2] = static_cast<f32>(width_);
        push.metrics[3] = static_cast<f32>(height_);
        context.list->SetPushConstants(0, &push, sizeof(Push));
    }
    context.list->Draw(3, 1, 0, 0);
    context.list->EndRendering();
}

void SmaaPass::RecordEdges(const PassExecuteContext& context, void* user)
{
    SmaaPass* self = static_cast<SmaaPass*>(user);
    rhi::BindGroupEntry e;
    e.binding = 0;
    e.texture = context.graph->ResolvedTexture(self->source_);
    self->Draw(context, self->edges_, self->edges_target_, &e, 1, false);
}

void SmaaPass::RecordWeights(const PassExecuteContext& context, void* user)
{
    SmaaPass* self = static_cast<SmaaPass*>(user);
    rhi::BindGroupEntry e[4];
    e[0].binding = 0;
    e[0].texture = context.graph->ResolvedTexture(self->edges_target_);
    e[1].binding = 1;
    e[1].texture = self->area_;
    e[2].binding = 2;
    e[2].texture = self->search_;
    e[3].binding = 3;
    e[3].sampler = self->sampler_;
    self->Draw(context, self->weights_, self->weights_target_, e, 4, true);
}

void SmaaPass::RecordBlend(const PassExecuteContext& context, void* user)
{
    SmaaPass* self = static_cast<SmaaPass*>(user);
    rhi::BindGroupEntry e[3];
    e[0].binding = 0;
    e[0].texture = context.graph->ResolvedTexture(self->source_);
    e[1].binding = 1;
    e[1].texture = context.graph->ResolvedTexture(self->weights_target_);
    e[2].binding = 2;
    e[2].sampler = self->sampler_;
    self->Draw(context, self->blend_, self->output_, e, 3, true);
}

}  // namespace vse::renderer
