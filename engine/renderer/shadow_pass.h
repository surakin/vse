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
    /// Casters left out, over all tiles, because they are skinned or morphed: only rigid meshes are drawn.
    u32 deformed = 0;
    /// Casters left out, over all tiles, because the device made no pipeline or no bind group for them, or their mesh
    /// has no usable position.
    u32 refused = 0;
};

/// Draws shadow casters, depth only, into tiles of one texture.
///
/// Each tile is set to depth 1 and then holds the depth of the nearest caster. Alpha-tested materials cast as opaque
/// ones. A sun view (`ShadowView::open_near`) flattens casters in front of its picture onto depth 0 where the device
/// has `DeviceCaps::depth_clamp`.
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
    bool Valid() const { return clear_vertex_.IsValid() && vertex_.IsValid(); }

    /// Declares the pass that draws the tiles, and makes the pipelines it needs. Call it once a frame, after
    /// `ShadowCasters::Gather`.
    ///
    /// - Param graph: the frame's graph.
    /// - Param target: the texture.
    /// - Param scene: the scene the casters were gathered from.
    /// - Param casters: the frame's casters.
    /// - Param views: the views given to `Gather`.
    /// - Param tiles: the views to draw and where; a view may be left out. With none, a pass that keeps the contents
    ///   is not declared at all.
    /// - Aborts: `graph` is null, the pass is not `Valid()`, the format is not a depth format, or a tile is empty,
    ///   leaves the texture or names a view that does not exist.
    /// - Ownership: the graph keeps a pointer to this object, and this object one to `scene`, until the graph is
    ///   executed; the rest is borrowed for the call.
    void AddToGraph(RenderGraph* graph, const ShadowTarget& target, const RenderScene& scene,
                    const ShadowCasters& casters, Span<const ShadowView> views, Span<const ShadowTile> tiles);

    /// Returns the counts of the last `AddToGraph`.
    /// - Fails: never.
    const ShadowPassStats& Stats() const { return stats_; }
    /// Returns the number of pipelines alive, the one that clears a tile included.
    /// - Fails: never.
    u32 PipelineCount() const;

private:
    // What two casters must share to be drawn with one pipeline. The rest of a mesh's layout does not matter: only the
    // position is read.
    struct PipelineKey
    {
        u32 stride = 0;
        u32 position_offset = 0;
        rhi::VertexFormat position_format = rhi::VertexFormat::Float3;
        rhi::PrimitiveTopology topology = rhi::PrimitiveTopology::TriangleList;
        rhi::CullMode cull = rhi::CullMode::Back;
        bool restart = false;
        bool clamp = false;
        bool operator==(const PipelineKey& other) const = default;
    };
    struct PipelineEntry
    {
        PipelineKey key;
        rhi::PipelineHandle pipeline;  // invalid: the device refused it (logged once)
    };
    struct Draw
    {
        u64 key = 0;       // pipeline, then mesh
        u32 slot = 0;      // the scene's object
        u32 record = 0;    // first_instance
        u32 pipeline = 0;  // index in pipelines_
    };
    struct TileDraws
    {
        Mat4 view_projection;
        rhi::ScissorRect rect;
        u32 first = 0;  // in draws_
        u32 count = 0;
    };
    static void Record(const PassExecuteContext& context, void* user);
    void Build();
    void DestroyPipelines();
    u32 PipelineFor(const PipelineKey& key);
    rhi::PipelineHandle MakePipeline(const PipelineKey& key) const;
    rhi::PipelineHandle MakeClearPipeline() const;

    ScopedRegistration registration_;
    rhi::Device* device_ = nullptr;
    MaterialSystem* materials_ = nullptr;
    FrameResources* frame_ = nullptr;
    rhi::ShaderHandle clear_vertex_;
    rhi::ShaderHandle vertex_;
    rhi::PipelineHandle clear_pipeline_;
    Vector<PipelineEntry> pipelines_;
    // What every pipeline above was made for; a change makes them all again.
    rhi::Format format_ = rhi::Format::Undefined;
    i32 depth_bias_ = 0;
    f32 depth_bias_slope_ = 0.0f;

    GraphResource depth_;
    bool keep_contents_ = false;
    const RenderScene* scene_ = nullptr;
    rhi::BindGroupHandle object_group_;
    Vector<Draw> draws_;
    Vector<TileDraws> tiles_;
    ShadowPassStats stats_;
};

}  // namespace vse::renderer
