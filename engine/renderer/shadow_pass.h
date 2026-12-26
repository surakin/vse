#pragma once

//! The depth pass of shadows: draws the casters of a list of shadow views into tiles of one depth texture.

#include "containers/span.h"
#include "containers/vector.h"
#include "math/matrix.h"
#include "renderer/device_resources.h"
#include "renderer/material.h"
#include "renderer/mesh.h"
#include "renderer/render_graph.h"
#include "renderer/render_scene.h"
#include "renderer/shadow_casters.h"
#include "renderer/shadow_views.h"
#include "rhi/rhi.h"
#include "types.h"

namespace vse::renderer
{

class TerrainPass;

/// Returns the depth format shadow maps have on a device: 16-bit where it can be drawn to and sampled, else 32-bit.
///
/// - Param device: the device.
/// - Returns: the format, or `Format::Undefined` when the device has neither.
/// - Fails: never.
rhi::Format ShadowMapFormat(const rhi::Device& device);

/// Makes the sampler the shaders compare shadow maps with: less or equal, bilinear, clamped to the edge.
///
/// - Param device: the device.
/// - Returns: the sampler; the caller destroys it.
/// - Fails: returns an invalid handle, with the device's own message, if the device refuses.
/// - Aborts: `device` is null.
/// - Ownership: the device is borrowed for the call.
rhi::SamplerHandle CreateShadowSampler(rhi::Device* device);

/// Makes the map that is bound where there is no shadow map: one texel of depth 1, behind which nothing lies.
///
/// - Param device: the device.
/// - Param name: the texture's debug name.
/// - Returns: the texture, ready to be sampled; the caller destroys it.
/// - Fails: returns an invalid handle if the device refuses the texture or its upload.
/// - Aborts: `device` is null.
/// - Ownership: the device is borrowed for the call.
rhi::TextureHandle CreateShadowStandIn(rhi::Device* device, const char* name);

/// One shadow view's place in a depth texture.
///
/// - Thread-safety: thread-compatible plain data.
struct ShadowTile
{
    /// The view's index in the list given to [[renderer::ShadowCasters::Gather]].
    u32 view = 0;
    /// The texels it is drawn into, inside the texture and not empty. Tiles of one pass do not overlap.
    rhi::ScissorRect rect;
};

/// The depth texture a [[renderer::ShadowPass]] draws into, and how.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: `name` is borrowed until the graph is executed.
struct ShadowTarget
{
    /// The texture.
    GraphResource depth;
    /// Its format, a depth format ([[renderer::ShadowMapFormat]]).
    rhi::Format format = rhi::Format::Undefined;
    /// Its width in texels.
    u32 width = 0;
    /// Its height in texels.
    u32 height = 0;
    /// True keeps every texel outside the tiles as it is, so the texture must have contents already; false makes them
    /// all depth 1.
    bool keep_contents = false;
    /// The constant depth bias ([[renderer::ShadowPreset::depth_bias]]).
    i32 depth_bias = 0;
    /// The slope depth bias ([[renderer::ShadowPreset::depth_bias_slope]]).
    f32 depth_bias_slope = 0.0f;
    /// The graph pass's name, which is also its name in the GPU timings.
    const char* name = "shadows";
};

/// What the last [[renderer::ShadowPass::AddToGraph]] will draw.
///
/// - Thread-safety: thread-compatible plain data.
struct ShadowPassStats
{
    /// Tiles drawn, those without a caster included.
    u32 tiles = 0;
    /// Draw calls of casters, over all tiles.
    u32 draws = 0;
    /// Of those, the ones of skinned meshes.
    u32 skinned = 0;
    /// Of those, the ones with morphed vertices.
    u32 morphed = 0;
    /// Of those, the ones whose material has holes ([[renderer::MaterialSystem::ShadowShadersOf]]).
    u32 cut_out = 0;
    /// Of those, the instanced ones.
    u32 instanced = 0;
    /// Casters left out, over all tiles, because the device made no pipeline or no bind group for them, or their mesh
    /// lacks something their vertex shader reads.
    u32 refused = 0;
};

/// Draws shadow casters, depth only, into tiles of one texture.
///
/// Each tile is set to depth 1 and then holds the depth of the nearest caster, in the shape the G-buffer pass draws it:
/// skinned, morphed, instanced, and with the holes of an alpha-tested material
/// ([[renderer::MaterialTemplateDesc::shadow_vertex]]), and the terrain tiles a [[renderer::TerrainPass]] has for it. A
/// sun view (`ShadowView::open_near`) flattens casters in front of its picture onto depth 0 where the device has
/// `DeviceCaps::depth_clamp`.
///
/// One object draws into one texture per graph execution; a program with two shadow textures has two passes.
///
/// - Thread-safety: thread-compatible.
/// - Ownership: borrows the device, the material system and the frame resources; owns its shaders and pipelines.
class ShadowPass final : public Recreatable
{
public:
    /// Creates the shaders. Pipelines are made when a mesh first needs one.
    ///
    /// - Param device: the device.
    /// - Param materials: the material system the casters' materials live in.
    /// - Param frame: the frame resources the casters' records are in.
    /// - Ownership: all three are borrowed and must outlive this object.
    /// - Aborts: an argument is null.
    ShadowPass(rhi::Device* device, MaterialSystem* materials, FrameResources* frame);
    /// Destroys the pipelines and shaders.
    ~ShadowPass() override;
    ShadowPass(const ShadowPass&) = delete;
    ShadowPass& operator=(const ShadowPass&) = delete;

    /// Registers the pass with a registry so it survives a device reset.
    ///
    /// - Param resources: the registry; null does nothing.
    /// - Returns: true if registered or `resources` is null.
    /// - Fails: returns false if the registry refused.
    /// - Ownership: the registry is borrowed.
    bool RegisterWith(DeviceResources* resources) { return registration_.Attach(resources, this, tiers::kPasses); }

    void Release() override;
    bool Recreate(rhi::Device* device) override;
    bool Live() const override { return device_ != nullptr && clear_vertex_.IsValid(); }
    const char* RecreatableName() const override { return "shadow pass"; }

    /// Returns whether the shaders were created: false on a device without [[renderer::HasShadowShaders]].
    /// - Fails: never.
    bool Valid() const
    {
        return clear_vertex_.IsValid() && opaque_[0].vertex.IsValid() && opaque_[1].vertex.IsValid() &&
               opaque_[2].vertex.IsValid();
    }

    /// Declares the pass that draws the tiles, and makes the pipelines it needs. Call it once a frame, after
    /// `ShadowCasters::Gather`.
    ///
    /// - Param graph: the frame's graph.
    /// - Param target: the texture.
    /// - Param scene: the scene the casters were gathered from.
    /// - Param casters: the frame's casters.
    /// - Param views: the views given to `Gather`.
    /// - Param gbuffer: the pass given to `Gather`, already added to this graph, which morphs the casters; null when
    ///   none was given.
    /// - Param tiles: the views to draw and where; a view may be left out. With none, a pass that keeps the contents
    ///   is not declared at all.
    /// - Param terrain: the pass whose shadow tiles ([[renderer::TerrainPass::AddShadow]]) are drawn too, by view
    ///   index; null for none. Its pipeline is made here.
    /// - Aborts: `graph` is null, the pass is not `Valid()`, the format is not a depth format, or a tile is empty,
    ///   leaves the texture or names a view that does not exist, or a caster morphs and `gbuffer` is null or not in the
    ///   graph.
    /// - Ownership: the graph keeps a pointer to this object, and this object one to `scene`, until the graph is
    ///   executed; the rest is borrowed for the call.
    void AddToGraph(RenderGraph* graph, const ShadowTarget& target, const RenderScene& scene,
                    const ShadowCasters& casters, const GBufferPass* gbuffer, Span<const ShadowView> views,
                    Span<const ShadowTile> tiles, TerrainPass* terrain = nullptr);

    /// Returns how many times the pass was recorded since it was made: a caller that keeps what was drawn checks that
    /// the pass it declared ran.
    /// - Fails: never.
    u64 Recordings() const { return recordings_; }

    /// Returns the tiles of the last `AddToGraph` that lack a caster the device or a material refused.
    /// - Fails: never.
    /// - Ownership: valid until the next `AddToGraph`.
    Span<const rhi::ScissorRect> RefusedTiles() const { return {refused_tiles_.Data(), refused_tiles_.Size()}; }

    /// Returns whether tiles of a map of this format can be drawn over kept contents; without it the caller draws
    /// every tile and clears the whole texture.
    ///
    /// - Param format: a depth format.
    /// - Param depth_bias: as the `ShadowTarget` of the `AddToGraph` to come has it.
    /// - Param depth_bias_slope: likewise.
    /// - Fails: returns false, and logs once, if the device makes no pipeline to clear a tile.
    bool CanKeepContents(rhi::Format format, i32 depth_bias, f32 depth_bias_slope);

    /// Returns the counts of the last `AddToGraph`.
    /// - Fails: never.
    const ShadowPassStats& Stats() const { return stats_; }
    /// Returns the number of pipelines alive, the one that clears a tile included.
    /// - Fails: never.
    u32 PipelineCount() const;

private:
    // A vertex module and what it reads.
    struct VertexModule
    {
        rhi::ShaderHandle vertex;
        ShaderReflection reflection;
    };
    // What two casters must share to be drawn with one pipeline. Of a mesh's layout only the inputs the vertex module
    // reads are here, in its order.
    struct PipelineKey
    {
        rhi::ShaderHandle vertex;
        rhi::ShaderHandle fragment;  // invalid for an opaque caster
        u32 stride = 0;
        u32 skin_stride = 0;  // 0 for a rigid mesh
        u32 attribute_count = 0;
        rhi::PrimitiveTopology topology = rhi::PrimitiveTopology::TriangleList;
        rhi::CullMode cull = rhi::CullMode::Back;
        bool restart = false;
        bool clamp = false;
        bool instanced = false;
        Array<rhi::VertexAttributeDesc, rhi::kMaxVertexAttributes> attributes;
        bool operator==(const PipelineKey& other) const;
    };
    struct PipelineEntry
    {
        PipelineKey key;
        rhi::PipelineHandle pipeline;  // invalid: the device refused it (logged once)
    };
    struct Draw
    {
        u64 key = 0;       // pipeline, then the material of a cut-out caster, then mesh
        u32 slot = 0;      // the scene's object
        u32 record = 0;    // first_instance
        u32 pipeline = 0;  // index in pipelines_
        u32 morph_job = kNoMorphJob;
        u32 instances = 0;  // above 0: an instanced draw, of the instanced object in `slot`
        u32 tree_mesh = kNoTreeMeshSlot;
        rhi::BindGroupHandle material;  // of a cut-out caster
    };
    struct TileDraws
    {
        Mat4 view_projection;
        rhi::ScissorRect rect;
        u32 view = 0;
        bool clamp = false;
        u32 first = 0;  // in draws_
        u32 count = 0;
    };
    static void Record(const PassExecuteContext& context, void* user);
    void Build();
    void DestroyPipelines();
    // Destroys the pipelines if they were made for something else.
    void UseState(rhi::Format format, i32 depth_bias, f32 depth_bias_slope);
    // Takes what the module reads from a mesh's layout; false if something is missing or of another kind.
    static bool TakeInputs(const ShaderReflection& reads, const VertexLayoutData& layout, PipelineKey* key);
    // `material` gives a cut-out caster's bind group layout.
    u32 PipelineFor(const PipelineKey& key, MaterialId material);
    rhi::PipelineHandle MakePipeline(const PipelineKey& key, MaterialId material) const;
    rhi::PipelineHandle MakeClearPipeline() const;

    ScopedRegistration registration_;
    rhi::Device* device_ = nullptr;
    MaterialSystem* materials_ = nullptr;
    FrameResources* frame_ = nullptr;
    rhi::ShaderHandle clear_vertex_;
    VertexModule opaque_[3];  // for rigid meshes, for skinned ones, for instanced ones
    rhi::PipelineHandle clear_pipeline_;
    Vector<PipelineEntry> pipelines_;
    Vector<rhi::ScissorRect> refused_tiles_;
    bool clear_failed_ = false;
    // What every pipeline above was made for; a change makes them all again.
    rhi::Format format_ = rhi::Format::Undefined;
    i32 depth_bias_ = 0;
    f32 depth_bias_slope_ = 0.0f;

    GraphResource depth_;
    bool keep_contents_ = false;
    const RenderScene* scene_ = nullptr;
    const GBufferPass* gbuffer_ = nullptr;
    rhi::BindGroupHandle object_group_;
    rhi::BindGroupHandle joint_group_;
    rhi::BindGroupHandle instance_group_;
    TerrainPass* terrain_ = nullptr;
    u32 terrain_pipelines_ = 0;
    Vector<Draw> draws_;
    Vector<TileDraws> tiles_;
    ShadowPassStats stats_;
    u64 recordings_ = 0;
};

}  // namespace vse::renderer
