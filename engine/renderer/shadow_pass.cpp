#include "renderer/shadow_pass.h"

#include "fullscreen.vert.dxil.inc"
#include "shadow.vert.perm.inc"

#include "algorithm.h"
#include "lang/initializer_list.h"
#include "log/assert.h"
#include "renderer/renderer_log.h"
#include "renderer/shadows.h"
#include "renderer/terrain_pass.h"

namespace vse::renderer
{

namespace
{

constexpr u32 kShadowObjectSet = 0;
constexpr u32 kShadowMaterialSet = 1;  // of a cut-out caster; the joint palette is at the set after the last one used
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

rhi::TextureHandle CreateShadowStandIn(rhi::Device* device, const char* name)
{
    ENGINE_ASSERT(device != nullptr, "CreateShadowStandIn: device is null");
    rhi::TextureDesc desc;
    desc.format = ShadowMapFormat(*device);
    desc.usage = rhi::TextureUsage::DepthAttachment | rhi::TextureUsage::Sampled | rhi::TextureUsage::CopyDst;
    desc.width = 1;
    desc.height = 1;
    desc.debug_name = name;
    if (desc.format == rhi::Format::Undefined)
    {
        return {};
    }
    const u16 far16 = 0xffff;
    const f32 far32 = 1.0f;
    const void* far = desc.format == rhi::Format::D16_UNorm ? static_cast<const void*>(&far16) : &far32;
    const rhi::TextureHandle texture = device->CreateTexture(desc);
    if (texture.IsValid() && !device->UploadTexture(texture, 0, 0, far, 0).ok)
    {
        device->DestroyTexture(texture);
        return {};
    }
    return texture;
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
    const rhi::ShaderFormat format = device_->Caps().shader_format;
    const char* const options[3] = {nullptr, "SKINNED", "INSTANCED"};
    for (u32 i = 0; i < 3 && HasShadowShaders(format); ++i)
    {
        PermutationKey key;
        ReflectionError error;
        const PermutationModule* module = nullptr;
        if (MakePermutationKey(shaders::kShadowVertPermutations, i == 0 ? nullptr : &options[i], i == 0 ? 0 : 1, &key,
                               &error))
        {
            module = FindPermutation(shaders::kShadowVertPermutations, key, &error);
        }
        const char* problem = module == nullptr ? error.message
                                                : ParseShaderReflection(module->reflection, module->reflection_size,
                                                                        &opaque_[i].reflection);
        if (problem != nullptr)
        {
            RenderLog(LogVerbosity::Error, "ShadowPass: shadow.vert: %s", problem);
            return;
        }
        rhi::ShaderDesc desc;
        desc.stage = rhi::ShaderStage::Vertex;
        desc.SetCode(module->Blob(format));
        desc.debug_name = "shadow.vert";
        opaque_[i].vertex = device_->CreateShader(desc);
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
    for (VertexModule& module : opaque_)
    {
        if (module.vertex.IsValid())
        {
            device_->DestroyShader(module.vertex);
        }
        module.vertex = {};
    }
    if (clear_vertex_.IsValid())
    {
        device_->DestroyShader(clear_vertex_);
    }
    clear_vertex_ = {};
    object_group_ = {};
    joint_group_ = {};
    instance_group_ = {};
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

bool ShadowPass::PipelineKey::operator==(const PipelineKey& other) const
{
    if (vertex != other.vertex || fragment != other.fragment || stride != other.stride ||
        skin_stride != other.skin_stride || attribute_count != other.attribute_count || topology != other.topology ||
        cull != other.cull || restart != other.restart || clamp != other.clamp || instanced != other.instanced)
    {
        return false;
    }
    for (u32 i = 0; i < attribute_count; ++i)
    {
        const rhi::VertexAttributeDesc& a = attributes[i];
        const rhi::VertexAttributeDesc& b = other.attributes[i];
        if (a.location != b.location || a.binding != b.binding || a.format != b.format || a.offset != b.offset)
        {
            return false;
        }
    }
    return true;
}

bool ShadowPass::TakeInputs(const ShaderReflection& reads, const VertexLayoutData& layout, PipelineKey* key)
{
    for (u32 i = 0; i < reads.vertex_input_count; ++i)
    {
        const ReflectedVertexInput& input = reads.vertex_inputs[i];
        bool found = false;
        for (u32 a = 0; a < layout.attribute_count && !found; ++a)
        {
            const rhi::VertexAttributeDesc& have = layout.attributes[a];
            if (have.location == input.location && rhi::VertexFormatFeedsInput(have.format, input.format) &&
                key->attribute_count < rhi::kMaxVertexAttributes)
            {
                key->attributes[key->attribute_count++] = have;
                found = true;
            }
        }
        if (!found)
        {
            return false;
        }
    }
    return true;
}

rhi::PipelineHandle ShadowPass::MakePipeline(const PipelineKey& key, MaterialId material) const
{
    rhi::VertexBindingDesc bindings[3];
    bindings[0].stride = key.stride;
    u32 binding_count = 1;
    if (key.skin_stride != 0)
    {
        bindings[binding_count++].stride = key.skin_stride;
    }
    rhi::VertexAttributeDesc attributes[rhi::kMaxVertexAttributes];
    u32 attribute_count = key.attribute_count;
    for (u32 i = 0; i < attribute_count; ++i)
    {
        attributes[i] = key.attributes[i];
    }
    if (!MaterialSystem::AddObjectIndexAttribute(*device_, bindings, &binding_count, 3, attributes, &attribute_count,
                                                 rhi::kMaxVertexAttributes,
                                                 MaterialSystem::ObjectIndexSlotFor(key.skin_stride != 0)))
    {
        return {};
    }
    rhi::GraphicsPipelineDesc pd;
    pd.vertex_shader = key.vertex;
    pd.fragment_shader = key.fragment;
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
    if (key.fragment.IsValid())
    {
        pd.bind_group_layouts[pd.bind_group_layout_count++] = materials_->MaterialLayout(material);
    }
    if (key.skin_stride != 0)
    {
        pd.bind_group_layouts[pd.bind_group_layout_count++] = materials_->JointLayout();
    }
    if (key.instanced)
    {
        pd.bind_group_layouts[pd.bind_group_layout_count++] = materials_->InstanceLayout();
    }
    pd.push_constant_bytes = sizeof(Mat4);
    pd.push_constant_stages = rhi::ShaderStage::Vertex;
    pd.debug_name = "shadow";
    return device_->CreateGraphicsPipeline(pd);
}

u32 ShadowPass::PipelineFor(const PipelineKey& key, MaterialId material)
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
    entry.pipeline = MakePipeline(key, material);
    if (!entry.pipeline.IsValid())
    {
        RenderLog(LogVerbosity::Error, "ShadowPass: the device made no pipeline for a mesh; it casts no shadow");
    }
    pipelines_.Push(entry);
    return static_cast<u32>(pipelines_.Size() - 1);
}

void ShadowPass::UseState(rhi::Format format, i32 depth_bias, f32 depth_bias_slope)
{
    if (format_ != format || depth_bias_ != depth_bias || depth_bias_slope_ != depth_bias_slope)
    {
        DestroyPipelines();
        format_ = format;
        depth_bias_ = depth_bias;
        depth_bias_slope_ = depth_bias_slope;
    }
}

bool ShadowPass::CanKeepContents(rhi::Format format, i32 depth_bias, f32 depth_bias_slope)
{
    UseState(format, depth_bias, depth_bias_slope);
    if (!clear_pipeline_.IsValid())
    {
        clear_pipeline_ = MakeClearPipeline();
        if (!clear_pipeline_.IsValid() && !clear_failed_)
        {
            clear_failed_ = true;
            RenderLog(LogVerbosity::Error, "ShadowPass: the device made no pipeline to clear a tile; all are drawn");
        }
    }
    return clear_pipeline_.IsValid();
}

void ShadowPass::AddToGraph(RenderGraph* graph, const ShadowTarget& target, const RenderScene& scene,
                            const ShadowCasters& casters, const GBufferPass* gbuffer, Span<const ShadowView> views,
                            Span<const ShadowTile> tiles, TerrainPass* terrain)
{
    ENGINE_ASSERT(graph != nullptr && Valid(), "ShadowPass::AddToGraph: graph is null or the pass is not valid");
    ENGINE_ASSERT(rhi::FormatInfo(target.format).is_depth, "ShadowPass::AddToGraph: the format is not a depth format");
    stats_ = ShadowPassStats{};
    refused_tiles_.Clear();
    draws_.Clear();
    tiles_.Clear();
    if (tiles.Empty() && target.keep_contents)
    {
        return;
    }
    UseState(target.format, target.depth_bias, target.depth_bias_slope);
    // Without the kept contents the whole texture is cleared at once.
    if (target.keep_contents && !clear_pipeline_.IsValid())
    {
        clear_pipeline_ = MakeClearPipeline();
    }
    depth_ = target.depth;
    keep_contents_ = target.keep_contents;
    scene_ = &scene;
    gbuffer_ = gbuffer;
    object_group_ = materials_->ObjectBindGroup(frame_->ObjectRegion());
    joint_group_ = {};
    instance_group_ = {};
    terrain_ = terrain;
    if (terrain_ != nullptr)
    {
        terrain_pipelines_ = terrain_->PrepareShadowPipelines(target.format, target.depth_bias,
                                                              target.depth_bias_slope);
    }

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
        out.view = tile.view;
        out.clamp = view.open_near && can_clamp;
        out.first = static_cast<u32>(draws_.Size());
        for (const u32 index : casters.InView(tile.view))
        {
            const ShadowCaster& caster = all[index];
            const RenderObject& object = scene.ObjectAt(caster.slot);
            const bool skinned = object.mesh->Skinned();
            const bool morphed = caster.morph_job != kNoMorphJob;
            ENGINE_ASSERT(!morphed || (gbuffer != nullptr && gbuffer->MorphedVertices().IsValid()),
                          "ShadowPass::AddToGraph: a caster morphs and the G-buffer pass is not in the graph");
            if (skinned && !joint_group_.IsValid())
            {
                joint_group_ = materials_->JointBindGroup(frame_->JointRegion());
            }
            const ShadowShaders holes = materials_->ShadowShadersOf(caster.material);
            const VertexModule& opaque = opaque_[skinned ? 1 : 0];
            Draw draw;
            if (holes.CutOut())
            {
                draw.material = materials_->MaterialBindGroup(caster.material);
            }
            const VertexLayoutData& layout = object.mesh->Layout();
            PipelineKey key;
            key.vertex = holes.CutOut() ? holes.vertex : opaque.vertex;
            key.fragment = holes.fragment;
            key.stride = layout.stride;
            key.skin_stride = layout.skin_stride;
            key.topology = object.mesh->Topology();
            key.restart = object.mesh->HasPrimitiveRestart();
            key.cull = materials_->CullModeOf(caster.material);
            key.clamp = view.open_near && can_clamp;
            // Without a bind group (logged) nothing is drawn, but the tiles are still cleared.
            const bool drawable = object_group_.IsValid() && (!skinned || joint_group_.IsValid()) &&
                                  (!holes.CutOut() || draw.material.IsValid()) &&
                                  TakeInputs(holes.CutOut() ? *holes.reflection : opaque.reflection, layout, &key);
            const u32 pipeline = drawable ? PipelineFor(key, caster.material) : 0;
            if (!drawable || !pipelines_[pipeline].pipeline.IsValid())
            {
                ++stats_.refused;
                refused_tiles_.Push(r);
                continue;
            }
            draw.key = MakeDrawSortKey(pipeline, holes.CutOut() ? caster.material.index : 0, object.mesh->SortId());
            draw.slot = caster.slot;
            draw.record = caster.record;
            draw.pipeline = pipeline;
            draw.morph_job = caster.morph_job;
            stats_.skinned += skinned ? 1u : 0u;
            stats_.morphed += morphed ? 1u : 0u;
            stats_.cut_out += holes.CutOut() ? 1u : 0u;
            draws_.Push(draw);
        }
        for (const ShadowInstances& set : casters.InstancesInView(tile.view))
        {
            const ShadowShaders holes = materials_->ShadowShadersOf(set.material);
            const VertexModule& opaque = opaque_[2];
            const GpuMesh* mesh = set.MeshIn(scene);
            if (!instance_group_.IsValid())
            {
                instance_group_ = materials_->InstanceBindGroup(frame_->InstanceRegion());
            }
            Draw draw;
            if (holes.CutOut())
            {
                draw.material = materials_->MaterialBindGroup(set.material);
            }
            const VertexLayoutData& layout = mesh->Layout();
            PipelineKey key;
            key.vertex = holes.CutOut() ? holes.vertex : opaque.vertex;
            key.fragment = holes.fragment;
            key.stride = layout.stride;
            key.topology = mesh->Topology();
            key.restart = mesh->HasPrimitiveRestart();
            key.cull = materials_->CullModeOf(set.material);
            key.clamp = out.clamp;
            key.instanced = true;
            const bool drawable = instance_group_.IsValid() && object_group_.IsValid() &&
                                  (!holes.CutOut() || draw.material.IsValid()) &&
                                  TakeInputs(holes.CutOut() ? *holes.reflection : opaque.reflection, layout, &key);
            const u32 pipeline = drawable ? PipelineFor(key, set.material) : 0;
            if (!drawable || !pipelines_[pipeline].pipeline.IsValid())
            {
                ++stats_.refused;
                refused_tiles_.Push(r);
                continue;
            }
            draw.key = MakeDrawSortKey(pipeline, holes.CutOut() ? set.material.index : 0, mesh->SortId());
            draw.record = set.first;
            draw.pipeline = pipeline;
            draw.slot = set.slot;
            draw.tree_mesh = set.tree_mesh;
            draw.instances = set.count;
            ++stats_.instanced;
            stats_.cut_out += holes.CutOut() ? 1u : 0u;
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
    if (stats_.morphed != 0)
    {
        pass.Read(gbuffer->MorphedVertices(), GraphUsage::VertexBuffer);
    }
}

void ShadowPass::Record(const PassExecuteContext& context, void* user)
{
    ShadowPass* self = static_cast<ShadowPass*>(user);
    ++self->recordings_;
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
    const rhi::BufferHandle morphed = self->stats_.morphed != 0
                                          ? context.graph->ResolvedBuffer(self->gbuffer_->MorphedVertices())
                                          : rhi::BufferHandle{};
    u32 bound = 0xffffffffu;
    u32 index_slot = 0;  // where the object index stream is bound (0: nowhere)
    rhi::BindGroupHandle material;
    for (const TileDraws& tile : self->tiles_)
    {
        const bool ground = self->terrain_ != nullptr && self->terrain_->HasShadow(tile.view);
        if (tile.count == 0 && !ground)
        {
            continue;
        }
        place(tile.rect, 0.0f);
        for (u32 i = tile.first; i < tile.first + tile.count; ++i)
        {
            const Draw& draw = self->draws_[i];
            const PipelineKey& key = self->pipelines_[draw.pipeline].key;
            const bool changed = draw.pipeline != bound;
            if (changed)
            {
                list->SetPipeline(self->pipelines_[draw.pipeline].pipeline);
                if (bound == 0xffffffffu)  // the objects are at set 0 of every pipeline
                {
                    list->SetBindGroup(kShadowObjectSet, self->object_group_);
                }
                if (key.skin_stride != 0 || key.instanced)
                {
                    list->SetBindGroup(key.fragment.IsValid() ? kShadowMaterialSet + 1 : kShadowMaterialSet,
                                       key.instanced ? self->instance_group_ : self->joint_group_);
                }
                material = {};
                bound = draw.pipeline;
            }
            if (changed || i == tile.first)
            {
                list->SetPushConstants(0, &tile.view_projection, sizeof(Mat4));  // they go with the bound pipeline
            }
            if (draw.material.IsValid() && draw.material != material)
            {
                list->SetBindGroup(kShadowMaterialSet, draw.material);
                material = draw.material;
            }
            const u32 slot = MaterialSystem::ObjectIndexSlotFor(key.skin_stride != 0);
            if (index_stream.IsValid() && index_slot != slot)
            {
                list->SetVertexBuffer(slot, index_stream, 0);
                index_slot = slot;
            }
            if (draw.instances != 0)
            {
                const ShadowInstances set{draw.slot, draw.tree_mesh, MaterialId{}, draw.record, draw.instances};
                set.MeshIn(*self->scene_)->Draw(list, draw.instances, draw.record, 0, 0);
                continue;
            }
            const RenderObject& object = self->scene_->ObjectAt(draw.slot);
            if (draw.morph_job != kNoMorphJob)
            {
                object.mesh->DrawWithVertices(list, morphed, self->gbuffer_->MorphedOffset(draw.morph_job), 1,
                                              draw.record, object.first_index, object.index_count);
            }
            else
            {
                object.mesh->Draw(list, 1, draw.record, object.first_index, object.index_count);
            }
        }
        if (ground)
        {
            self->terrain_->RecordShadow(list, tile.view, tile.view_projection, tile.clamp, self->terrain_pipelines_);
            // Its pipeline and groups replaced ours.
            bound = 0xffffffffu;
            index_slot = 0;
        }
    }
    list->EndRendering();
}

}  // namespace vse::renderer
