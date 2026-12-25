#include "renderer/shadow_pass.h"

#include "fullscreen.vert.dxil.inc"
#include "shadow.vert.refl.inc"
#include "shadow.vert.spv.inc"

#include "algorithm.h"
#include "lang/initializer_list.h"
#include "log/assert.h"
#include "renderer/renderer_log.h"
#include "renderer/shadows.h"

namespace vse::renderer
{

namespace
{

constexpr u32 kShadowObjectSet = 0;
constexpr u32 kPositionLocation = 0;
static_assert(sizeof(Mat4) == shaders::kShadowVertPushSize, "the push constant is the view's matrix");

}  // namespace

rhi::Format ShadowMapFormat(const rhi::Device& device)
{
    for (const rhi::Format format : {rhi::Format::D16_UNorm, rhi::Format::D32_Float})
    {
        if (device.FormatSupport(format, rhi::TextureUsage::DepthAttachment | rhi::TextureUsage::Sampled))
        {
            return format;
        }
    }
    return rhi::Format::Undefined;
}

rhi::SamplerHandle CreateShadowSampler(rhi::Device* device)
{
    ENGINE_ASSERT(device != nullptr, "CreateShadowSampler: device is null");
    rhi::SamplerDesc sd;
    sd.mip_filter = rhi::FilterMode::Nearest;
    sd.address_u = sd.address_v = sd.address_w = rhi::AddressMode::ClampToEdge;
    sd.compare_enable = true;
    sd.compare_op = rhi::CompareOp::LessEqual;
    sd.debug_name = "shadow comparison";
    return device->CreateSampler(sd);
}

ShadowPass::ShadowPass(rhi::Device* device, MaterialSystem* materials, FrameResources* frame)
    : device_(device), materials_(materials), frame_(frame)
{
    ENGINE_ASSERT(device != nullptr && materials != nullptr && frame != nullptr, "ShadowPass: an argument is null");
    Build();
}

ShadowPass::~ShadowPass()
{
    registration_.Reset();
    Release();
}

void ShadowPass::Build()
{
    clear_vertex_ = rhi::CreateShaderFromSet(*device_, shaders::kFullscreenVertShader, rhi::ShaderStage::Vertex);
    if (HasShadowShaders(device_->Caps().shader_format))
    {
        rhi::ShaderDesc desc;
        desc.stage = rhi::ShaderStage::Vertex;
        desc.SetCode(rhi::SpirvBlob(shaders::kShadowVertSpv, shaders::kShadowVertSpvWordCount));
        desc.debug_name = "shadow.vert";
        vertex_ = device_->CreateShader(desc);
    }
}

void ShadowPass::DestroyPipelines()
{
    for (const PipelineEntry& entry : pipelines_)
    {
        if (entry.pipeline.IsValid())
        {
            device_->DestroyPipeline(entry.pipeline);
        }
    }
    pipelines_.Clear();
    if (clear_pipeline_.IsValid())
    {
        device_->DestroyPipeline(clear_pipeline_);
    }
    clear_pipeline_ = {};
    format_ = rhi::Format::Undefined;
}

void ShadowPass::Release()
{
    if (device_ == nullptr)
    {
        return;
    }
    DestroyPipelines();
    if (vertex_.IsValid())
    {
        device_->DestroyShader(vertex_);
    }
    if (clear_vertex_.IsValid())
    {
        device_->DestroyShader(clear_vertex_);
    }
    vertex_ = {};
    clear_vertex_ = {};
    object_group_ = {};
    device_ = nullptr;
}

bool ShadowPass::Recreate(rhi::Device* device)
{
    device_ = device;
    Build();
    return true;  // a missing shader is reported by Valid(), as on first creation
}

u32 ShadowPass::PipelineCount() const
{
    u32 count = clear_pipeline_.IsValid() ? 1 : 0;
    for (const PipelineEntry& entry : pipelines_)
    {
        count += entry.pipeline.IsValid() ? 1u : 0u;
    }
    return count;
}

rhi::PipelineHandle ShadowPass::MakeClearPipeline() const
{
    rhi::GraphicsPipelineDesc pd;
    pd.vertex_shader = clear_vertex_;
    pd.cull_mode = rhi::CullMode::None;
    pd.depth_format = format_;
    pd.depth_test = true;
    pd.depth_write = true;
    pd.depth_compare = rhi::CompareOp::Always;
    pd.debug_name = "shadow tile clear";
    return device_->CreateGraphicsPipeline(pd);
}

rhi::PipelineHandle ShadowPass::MakePipeline(const PipelineKey& key) const
{
    rhi::VertexBindingDesc bindings[2];
    bindings[0].stride = key.stride;
    u32 binding_count = 1;
    rhi::VertexAttributeDesc attributes[2];
    attributes[0].location = kPositionLocation;
    attributes[0].format = key.position_format;
    attributes[0].offset = key.position_offset;
    u32 attribute_count = 1;
    if (!MaterialSystem::AddObjectIndexAttribute(*device_, bindings, &binding_count, 2, attributes, &attribute_count, 2,
                                                 MaterialSystem::ObjectIndexSlotFor(false)))
    {
        return {};
    }
    rhi::GraphicsPipelineDesc pd;
    pd.vertex_shader = vertex_;
    pd.vertex_bindings = rhi::Span<rhi::VertexBindingDesc>(bindings, binding_count);
    pd.vertex_attributes = rhi::Span<rhi::VertexAttributeDesc>(attributes, attribute_count);
    pd.topology = key.topology;
    pd.primitive_restart = key.restart;
    pd.cull_mode = key.cull;
    pd.depth_format = format_;
    pd.depth_test = true;
    pd.depth_write = true;
    pd.depth_compare = rhi::CompareOp::Less;
    pd.depth_bias = depth_bias_;
    pd.depth_bias_slope = depth_bias_slope_;
    pd.depth_clamp = key.clamp;
    pd.bind_group_layouts[kShadowObjectSet] = materials_->ObjectLayout();
    pd.bind_group_layout_count = 1;
    pd.push_constant_bytes = sizeof(Mat4);
    pd.push_constant_stages = rhi::ShaderStage::Vertex;
    pd.debug_name = "shadow";
    return device_->CreateGraphicsPipeline(pd);
}

u32 ShadowPass::PipelineFor(const PipelineKey& key)
{
    for (usize i = 0; i < pipelines_.Size(); ++i)
    {
        if (pipelines_[i].key == key)
        {
            return static_cast<u32>(i);
        }
    }
    PipelineEntry entry;
    entry.key = key;
    entry.pipeline = MakePipeline(key);
    if (!entry.pipeline.IsValid())
    {
        RenderLog(LogVerbosity::Error, "ShadowPass: the device made no pipeline for a mesh; it casts no shadow");
    }
    pipelines_.Push(entry);
    return static_cast<u32>(pipelines_.Size() - 1);
}

void ShadowPass::AddToGraph(RenderGraph* graph, const ShadowTarget& target, const RenderScene& scene,
                            const ShadowCasters& casters, Span<const ShadowView> views, Span<const ShadowTile> tiles)
{
    ENGINE_ASSERT(graph != nullptr && Valid(), "ShadowPass::AddToGraph: graph is null or the pass is not valid");
    ENGINE_ASSERT(rhi::FormatInfo(target.format).is_depth, "ShadowPass::AddToGraph: the format is not a depth format");
    stats_ = ShadowPassStats{};
    draws_.Clear();
    tiles_.Clear();
    if (tiles.Empty() && target.keep_contents)
    {
        return;
    }
    if (format_ != target.format || depth_bias_ != target.depth_bias || depth_bias_slope_ != target.depth_bias_slope)
    {
        DestroyPipelines();
        format_ = target.format;
        depth_bias_ = target.depth_bias;
        depth_bias_slope_ = target.depth_bias_slope;
    }
    // Without the kept contents the whole texture is cleared at once.
    if (target.keep_contents && !clear_pipeline_.IsValid())
    {
        clear_pipeline_ = MakeClearPipeline();
    }
    depth_ = target.depth;
    keep_contents_ = target.keep_contents;
    scene_ = &scene;
    object_group_ = materials_->ObjectBindGroup(frame_->ObjectRegion());

    const bool can_clamp = device_->Caps().depth_clamp;
    const Span<const ShadowCaster> all = casters.Casters();
    for (const ShadowTile& tile : tiles)
    {
        const rhi::ScissorRect& r = tile.rect;
        ENGINE_ASSERT(tile.view < views.Size(), "ShadowPass::AddToGraph: a tile names a view that does not exist");
        ENGINE_ASSERT(r.x >= 0 && r.y >= 0 && r.width > 0 && r.height > 0 &&
                          static_cast<u64>(r.x) + r.width <= target.width &&
                          static_cast<u64>(r.y) + r.height <= target.height,
                      "ShadowPass::AddToGraph: a tile is empty or leaves the texture");
        const ShadowView& view = views[tile.view];
        TileDraws out;
        out.view_projection = view.view_projection;
        out.rect = r;
        out.first = static_cast<u32>(draws_.Size());
        for (const u32 index : casters.InView(tile.view))
        {
            const ShadowCaster& caster = all[index];
            const RenderObject& object = scene.ObjectAt(caster.slot);
            if (object.mesh->Skinned() || caster.morph_job != kNoMorphJob)
            {
                ++stats_.deformed;
                continue;
            }
            if (!object_group_.IsValid())  // logged; the tiles are still cleared
            {
                ++stats_.refused;
                continue;
            }
            const VertexLayoutData& layout = object.mesh->Layout();
            PipelineKey key;
            key.stride = layout.stride;
            key.topology = object.mesh->Topology();
            key.restart = object.mesh->HasPrimitiveRestart();
            key.cull = materials_->CullModeOf(caster.material);
            key.clamp = view.open_near && can_clamp;
            bool has_position = false;
            for (u32 a = 0; a < layout.attribute_count && !has_position; ++a)
            {
                if (layout.attributes[a].location == kPositionLocation && layout.attributes[a].binding == 0)
                {
                    key.position_offset = layout.attributes[a].offset;
                    key.position_format = layout.attributes[a].format;
                    has_position = rhi::VertexFormatFeedsInput(key.position_format, rhi::VertexFormat::Float3);
                }
            }
            const u32 pipeline = has_position ? PipelineFor(key) : 0;
            if (!has_position || !pipelines_[pipeline].pipeline.IsValid())
            {
                ++stats_.refused;
                continue;
            }
            Draw draw;
            draw.key = (static_cast<u64>(pipeline) << 32) | object.mesh->SortId();
            draw.slot = caster.slot;
            draw.record = caster.record;
            draw.pipeline = pipeline;
            draws_.Push(draw);
        }
        out.count = static_cast<u32>(draws_.Size()) - out.first;
        StableSort(Span<Draw>(draws_.Data() + out.first, out.count),
                   [](const Draw& a, const Draw& b) { return a.key < b.key; });
        tiles_.Push(out);
    }
    stats_.tiles = static_cast<u32>(tiles_.Size());
    stats_.draws = static_cast<u32>(draws_.Size());

    PassBuilder pass = graph->AddPass(target.name, &ShadowPass::Record, this);
    if (target.keep_contents)
    {
        pass.ReadWrite(target.depth, GraphUsage::DepthAttachment);
    }
    else
    {
        pass.Write(target.depth, GraphUsage::DepthAttachment);
    }
}

void ShadowPass::Record(const PassExecuteContext& context, void* user)
{
    const ShadowPass* self = static_cast<const ShadowPass*>(user);
    rhi::CommandList* list = context.list;
    rhi::RenderingDesc rd;
    rd.depth.texture = context.graph->ResolvedTexture(self->depth_);
    rd.depth.load = self->keep_contents_ ? rhi::LoadOp::Load : rhi::LoadOp::Clear;
    rd.depth.store = rhi::StoreOp::Store;
    rd.depth.clear_depth = 1.0f;
    list->BeginRendering(rd);
    const auto place = [list](const rhi::ScissorRect& r, f32 min_depth)
    {
        list->SetViewport(rhi::Viewport{static_cast<f32>(r.x), static_cast<f32>(r.y), static_cast<f32>(r.width),
                                        static_cast<f32>(r.height), min_depth, 1.0f});
        list->SetScissor(r);
    };
    if (self->keep_contents_ && self->clear_pipeline_.IsValid())
    {
        // The RHI clears whole textures only: a triangle over the tile, which a viewport of depths 1 to 1 puts at 1.
        list->SetPipeline(self->clear_pipeline_);
        for (const TileDraws& tile : self->tiles_)
        {
            place(tile.rect, 1.0f);
            list->Draw(3, 1, 0, 0);
        }
    }
    const rhi::BufferHandle index_stream = self->materials_->ObjectIndexStream();
    u32 bound = 0xffffffffu;
    for (const TileDraws& tile : self->tiles_)
    {
        if (tile.count == 0)
        {
            continue;
        }
        place(tile.rect, 0.0f);
        for (u32 i = tile.first; i < tile.first + tile.count; ++i)
        {
            const Draw& draw = self->draws_[i];
            if (draw.pipeline != bound)
            {
                list->SetPipeline(self->pipelines_[draw.pipeline].pipeline);
                if (bound == 0xffffffffu)  // every caster pipeline has the same layout and streams
                {
                    list->SetBindGroup(kShadowObjectSet, self->object_group_);
                    if (index_stream.IsValid())
                    {
                        list->SetVertexBuffer(MaterialSystem::ObjectIndexSlotFor(false), index_stream, 0);
                    }
                }
                bound = draw.pipeline;
                list->SetPushConstants(0, &tile.view_projection, sizeof(Mat4));  // they go with the bound pipeline
            }
            else if (i == tile.first)
            {
                list->SetPushConstants(0, &tile.view_projection, sizeof(Mat4));
            }
            const RenderObject& object = self->scene_->ObjectAt(draw.slot);
            object.mesh->Draw(list, 1, draw.record, object.first_index, object.index_count);
        }
    }
    list->EndRendering();
}

}  // namespace vse::renderer
