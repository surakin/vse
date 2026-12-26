#pragma once

//! Drawing the particles: one billboard per particle, blended into the light accumulation target.
//!
//! [[particles_render::ParticlePass]] draws after the lighting and the sky and before the tone map, testing against the
//! G-buffer's depth without writing it. An emitter is drawn from either simulator through one vertex shader that pulls
//! the particle out of a storage buffer in the `GpuParticleArray` layout: the GPU simulator's ring directly (through
//! the sorted indices of [[particles_render::GpuParticleSort]] when the look wants an order), or, for the CPU
//! simulator, a per-frame upload of its live particles in the same layout, already in drawing order. The fragment
//! shader tests each pixel against the G-buffer's depth (sampled, because the graph has no read-only depth
//! attachment), fades a particle out near the surface behind it, and samples the sprite texture's flipbook frame.
//!
//! An emitter whose look is `lit` is drawn by the lit variants (`particle_lit.vert`/`.frag`): each pixel of the quad
//! takes the normal of a ball of its size and is lit by `ParticleView::lighting`, with the light wrapped past the
//! terminator. Meshes and trails are unlit.
//!
//! An emitter with a trail (`EmitterDesc::trail`) draws a ribbon through each particle's sampled positions instead of
//! its quad (`particle_trail.vert`): it faces the camera about its own direction, narrows and fades towards the tail by
//! the look's tail factors, and runs the texture's v along its length. A trail with a mesh, or a simulator's buffer
//! made for another number of samples, skips the draw.
//!
//! An emitter with a mesh draws that mesh for every particle in one instanced indexed draw (`particle_mesh.vert`): the
//! particle's position, size, rotation and colour place and tint it, unlit, through the same fragment shader and blend
//! modes. The mesh is turned about the world's Y axis by the particle's rotation, or, for the velocity alignment,
//! points its +Z along the velocity. There is no depth buffer of the pass's own: the meshes of an emitter are drawn in
//! the sort order with back faces culled, which is right for convex shapes that do not interpenetrate.

#include "containers/vector.h"
#include "math/matrix.h"
#include "math/vector.h"
#include "particles/emitter_desc.h"
#include "particles/particle_blob.h"
#include "particles/particle_look.h"
#include "particles/particle_buffer.h"
#include "particles/particle_sort.h"
#include "particles/particle_status.h"
#include "particles_render/gpu_look_params.h"
#include "particles_render/gpu_particle_buffer.h"
#include "particles_render/gpu_particle_sort.h"
#include "renderer/camera.h"
#include "renderer/render_scene.h"
#include "renderer/device_resources.h"
#include "renderer/gbuffer.h"
#include "renderer/mesh.h"
#include "renderer/render_graph.h"
#include "renderer/texture.h"
#include "rhi/device.h"
#include "types.h"

namespace vse::particles_render
{

/// The most point lights a lit particle reads.
inline constexpr u32 kParticlePointLights = 4;

/// No light of the scene: a light of a `ParticleLighting` that is given by hand has no shadow.
inline constexpr u32 kNoParticleLightSlot = 0xffffffffu;

/// One point light of a `ParticleLighting`.
///
/// - Thread-safety: thread-compatible plain data.
struct ParticlePointLight
{
    Vec3 position = Vec3(0.0f, 0.0f, 0.0f);  ///< Where it is.
    f32 radius = 1.0f;                       ///< Where its light reaches zero, above 0.
    Vec3 radiance = Vec3(0.0f, 0.0f, 0.0f);  ///< Its colour times its intensity (linear).
    u32 slot = kNoParticleLightSlot;         ///< Its slot in the scene, by which the frame's shadow of it is found.
};

/// The frame's lights as a lit particle sees them. The default is white ambient light alone, under which a lit particle
/// looks like an unlit one.
///
/// - Thread-safety: thread-compatible plain data.
struct ParticleLighting
{
    Vec3 ambient = Vec3(1.0f, 1.0f, 1.0f);            ///< Light from every direction (linear).
    Vec3 sun_direction = Vec3(0.0f, 1.0f, 0.0f);      ///< Unit, from the surface toward the directional light.
    Vec3 sun_radiance = Vec3(0.0f, 0.0f, 0.0f);       ///< Its colour times its intensity; zero for none.
    ParticlePointLight points[kParticlePointLights];  ///< The first `point_count` are used.
    u32 point_count = 0;                              ///< At most `kParticlePointLights`.
    u32 sun_slot = kNoParticleLightSlot;              ///< The directional light's slot in the scene, for its shadow.
};

/// Takes the lights of a scene: the ambient lights summed, the first directional light, and the point lights nearest to
/// `eye` (at most `kParticlePointLights`). A light that gives nothing is skipped. Spot lights are left out, and so is a
/// sky's ambient light: a host that draws a sky sets `ambient` itself. Each light's slot is kept, so that the pass
/// finds its shadow in the targets it draws over ([[renderer::SceneShadows]]).
///
/// - Param scene: the scene.
/// - Param eye: the camera's position.
/// - Fails: never.
ParticleLighting MakeParticleLighting(const renderer::RenderScene& scene, const Vec3& eye);

/// The camera as the pass needs it.
///
/// - Thread-safety: thread-compatible plain data.
struct ParticleView
{
    Mat4 view_projection = Mat4::Identity();  ///< World space to clip space.
    Vec3 right = Vec3(1.0f, 0.0f, 0.0f);      ///< The camera's right direction (unit).
    Vec3 up = Vec3(0.0f, 1.0f, 0.0f);         ///< The camera's up direction (unit).
    Vec3 eye = Vec3(0.0f, 0.0f, 0.0f);        ///< The camera's position.
    Vec3 forward = Vec3(0.0f, 0.0f, -1.0f);   ///< The direction it looks along (unit).
    f32 near_plane = 0.1f;      ///< The projection's near plane (a perspective camera: the soft fade needs it).
    f32 far_plane = 1000.0f;    ///< The projection's far plane.
    ParticleLighting lighting;  ///< What lit emitters are lit by.
};

/// Takes the view of a camera.
///
/// - Param camera: a camera with valid projection parameters.
/// - Aborts: the projection parameters are out of range.
/// - Fails: never.
ParticleView MakeParticleView(const renderer::Camera& camera);

/// The order an emitter is drawn in when the host does not choose one.
///
/// Back to front for the looks that blend by alpha, none for the additive look (its sum does not depend on the order).
///
/// - Fails: never.
particles::SortMode DefaultSortMode(particles::BlendMode blend);

/// One emitter to draw this frame, from one of the two simulators (exactly one of `gpu` and `cpu` is set).
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: borrows everything it points to until the frame's graph has been executed.
struct ParticleDraw
{
    const particles::EmitterDesc* desc = nullptr;              ///< The description (its look curves are drawn).
    particles::BlendMode blend = particles::BlendMode::Alpha;  ///< How the particles are blended.
    particles::SortMode sort = particles::SortMode::None;      ///< The order, when `sort_by_blend` is false.
    bool sort_by_blend = true;  ///< Take the order from `DefaultSortMode(blend)` rather than `sort`.
    u32 priority = 0;           ///< Emitters are drawn by priority (lowest first), then in the order they are given.

    Vec3 origin = Vec3(0.0f, 0.0f, 0.0f);  ///< Added to every position: where a local-space emitter is, else zero.
    particles::LookDesc look;              ///< The flipbook, the soft fade, the alignment and the tint.
    renderer::GpuTexturePtr texture;       ///< The sprite texture (read through its current handle), or null for plain
                                      ///< white; a texture that is not loaded draws white too. A mesh's uv samples it.
    renderer::GpuMeshPtr mesh;  ///< The mesh drawn for each particle instead of a quad, or null. Triangle list,
                                ///< the standard vertex layout (position and uv are read), not skinned. The host
                                ///< prepares it like any drawn mesh (`GpuMesh::RecordPrepare` in a list, then
                                ///< `MarkReady` after the submit); a mesh that is not valid, not ready or of
                                ///< another kind skips the draw.

    const GpuParticleBuffer* gpu = nullptr;  ///< The GPU simulator's ring, or null.
    SpawnRecord record;                      ///< The latest step's record of the GPU emitter (the window to draw).
    GpuParticleSort* sorter = nullptr;       ///< The sort of the GPU emitter, or null for the ring's own order.
    ///< One emitter each: a sorter shared by two draws sorts for the first only.
    rhi::ResourceState* ring_state = nullptr;  ///< The state the ring is in; set to `ShaderRead` by the pass. Null
                                               ///< counts as `ShaderRead`.

    const particles::ParticleBuffer* cpu = nullptr;  ///< The CPU simulator's particles, or null.
};

/// What the pass did in a frame.
///
/// - Thread-safety: thread-compatible plain data.
struct ParticleFrameStats
{
    u32 draws = 0;         ///< Emitters drawn.
    u32 instances = 0;     ///< Quads submitted (the window sizes of the GPU emitters, the live count of the CPU ones).
    u32 sorted_draws = 0;  ///< Emitters whose order was made this frame.
    u64 sorted_instances = 0;  ///< Particles in them.
    u64 bytes_uploaded = 0;    ///< Bytes the CPU wrote for the GPU: the CPU emitters' particles and the look blocks.
    u32 skipped = 0;           ///< Draws left out (a bad source, a full pass, no particles).
    u32 mesh_draws = 0;        ///< Of the emitters drawn, the ones drawn as meshes.
    u32 lit_draws = 0;         ///< Of the emitters drawn, the ones drawn lit.
    u32 trail_draws = 0;       ///< Of the emitters drawn, the ones drawn as ribbons.
};

/// Draws the particles of the frame's emitters.
///
/// - Thread-safety: owner-thread-only.
/// - Ownership: owns its shaders, layout, pipelines and upload buffers; borrows the device (until `Release`) and the
///   registry.
class ParticlePass final : public renderer::Recreatable
{
public:
    /// The most emitters one frame draws.
    static constexpr u32 kMaxDraws = 32;

    ParticlePass() = default;
    /// Releases the objects and leaves the registry.
    ~ParticlePass() override;
    ParticlePass(const ParticlePass&) = delete;
    ParticlePass& operator=(const ParticlePass&) = delete;

    /// Creates the shaders, the layout and a pipeline per blend mode, and registers the owner.
    ///
    /// - Param registry: the reset registry, or null.
    /// - Param device: a device that takes SPIR-V or DXIL shaders.
    /// - Returns: `Ok`, `Unsupported` when the device takes Metal libraries (none is minted), or `Budget` when it
    /// refuses an object.
    /// - Ownership: both are borrowed.
    /// - Aborts: `device` is null.
    /// - Fails: as returned; nothing stays allocated or registered.
    particles::Status Init(renderer::DeviceResources* registry, rhi::Device* device);

    /// Takes the frame's emitters: sorts the CPU ones and uploads them, and uploads every emitter's look block.
    ///
    /// Call before the graph is executed, once a frame.
    ///
    /// - Param view: the camera.
    /// - Param draws: the emitters; at most `kMaxDraws` are used (the rest are counted as skipped).
    /// - Param frame_index: the frame number; the upload buffers are used round-robin over three frames.
    /// - Ownership: the draws' sources are borrowed until the graph has been executed.
    /// - Fails: a draw with a bad source or no live particle is skipped and counted.
    void Prepare(const ParticleView& view, const ParticleDraw* draws, u32 draw_count, u64 frame_index);

    /// Declares the pass: it reads and tests the depth and blends into the accumulation target. Does nothing when no
    /// emitter was prepared for drawing.
    ///
    /// - Param graph: the frame's graph.
    /// - Param targets: the G-buffer targets (the depth is tested).
    /// - Param accum: the light accumulation target.
    /// - Returns: true if a pass was added.
    /// - Aborts: `graph` is null.
    /// - Ownership: the pass keeps a pointer to this object until the graph is executed.
    bool AddToGraph(renderer::RenderGraph* graph, const renderer::GBufferTargets& targets,
                    renderer::GraphResource accum);

    /// Returns what the last `Prepare` did.
    ///
    /// - Fails: never.
    const ParticleFrameStats& Stats() const { return stats_; }

    /// Draws every quad as its outline over a sum of how often each pixel is shaded (dim red, then yellow, then white),
    /// for finding a fill-rate problem. Meshes and ribbons are drawn as usual.
    ///
    /// - Param on: whether to; off when the pass is made.
    /// - Fails: a device that could not make the debug pipeline draws as usual.
    void SetDebugView(bool on) { debug_view_ = on; }

    /// Returns whether the pipelines exist.
    ///
    /// - Fails: never.
    bool Valid() const { return pipeline_[0].IsValid(); }

    void Release() override;
    bool Recreate(rhi::Device* device) override;
    bool Live() const override { return pipeline_[0].IsValid(); }
    const char* RecreatableName() const override { return "particle pass"; }

private:
    struct MeshPipelineSet
    {
        u32 stride = 0;  // 0: unused
        u32 position_offset = 0;
        u32 uv_offset = 0;
        rhi::PipelineHandle pipeline[3];
        rhi::PipelineHandle reactive[3];
    };
    struct Prepared
    {
        const ParticleDraw* draw = nullptr;
        u32 look_index = 0;
        particles::BlendMode blend = particles::BlendMode::Alpha;
        bool sorted = false;
        bool cpu = false;
        const MeshPipelineSet* mesh_set = nullptr;  // the three blend variants for the mesh's layout
        u32 feed_slot = 0;
        u32 stride_words = 0;
        u32 capacity = 0;
        u32 window_first = 0;
        u32 instances = 0;
        u32 trail_points = 0;  // above 0: ribbons, not quads
        bool lit = false;
    };
    struct Feed
    {
        rhi::BufferHandle buffer;
        u64 bytes = 0;
    };
    static constexpr u32 kFrames = 3;

    bool Build(rhi::Device* device);
    void BuildPipelines();  // the pipelines, their fragment shaders and layout, for `samples_`
    void DestroyPipelines();
    bool PipelinesValid() const;  // the sprite, trail and lit pipelines
    bool EnsureFeed(Feed* feed, u64 bytes);
    const MeshPipelineSet* MeshPipelines(const renderer::GpuMesh& mesh);
    static bool MeshAttributes(const renderer::GpuMesh& mesh, const rhi::VertexAttributeDesc** position,
                               const rhi::VertexAttributeDesc** uv);
    static void Record(const renderer::PassExecuteContext& context, void* user);
    void UploadShadows(const renderer::SceneShadows& shadows);
    void ReleaseBuffers();

    rhi::Device* device_ = nullptr;
    u32 samples_ = 1;  // of the targets the pipelines were made for
    rhi::ShaderHandle vertex_;
    rhi::ShaderHandle fragment_;
    rhi::BindGroupLayoutHandle layout_;
    rhi::SamplerHandle sampler_;
    rhi::TextureHandle white_;  // the sprite of a draw without a texture
    bool shadows_ = false;      // the lit shaders read the frame's shadows (the device's are minted with them)
    rhi::TextureHandle no_shadow_map_;
    rhi::SamplerHandle shadow_sampler_;
    // The scene slots of the lights in this frame's block.
    u32 sun_slot_ = kNoParticleLightSlot;
    u32 point_slots_[kParticlePointLights] = {};
    u32 point_slot_count_ = 0;
    rhi::PipelineHandle pipeline_[3];
    // The same with the reactive mask as a second target; used together or not at all.
    rhi::ShaderHandle reactive_fragment_;
    rhi::ShaderHandle lit_reactive_fragment_;
    rhi::PipelineHandle reactive_pipeline_[3];
    rhi::PipelineHandle reactive_trail_pipeline_[3];
    rhi::PipelineHandle reactive_lit_pipeline_[3];
    bool reactive_ok_ = false;
    Mat4 jitter_ = Mat4::Identity();  // the frame's sub-pixel offset, so that particles meet the depth they test
    bool masked_ = false;             // this frame writes the mask
    rhi::ShaderHandle debug_vertex_;
    rhi::ShaderHandle debug_fragment_;
    rhi::PipelineHandle debug_pipeline_;
    bool debug_view_ = false;
    rhi::ShaderHandle trail_vertex_;
    rhi::PipelineHandle trail_pipeline_[3];
    rhi::ShaderHandle lit_vertex_;
    rhi::ShaderHandle lit_fragment_;
    rhi::PipelineHandle lit_pipeline_[3];
    rhi::BufferHandle lights_[kFrames];
    static constexpr u32 kMeshStrides = 8;
    rhi::ShaderHandle mesh_vertex_;
    MeshPipelineSet mesh_set_[kMeshStrides];
    bool mesh_trouble_logged_ = false;
    rhi::BufferHandle look_[kFrames];
    u64 look_stride_ = 0;
    Feed feed_[kFrames][kMaxDraws];

    ParticleView view_;
    Prepared prepared_[kMaxDraws];
    u32 prepared_count_ = 0;
    u32 frame_slot_ = 0;
    ParticleFrameStats stats_;
    Vector<u32> words_;
    particles::SortScratch sort_scratch_;
    Vector<u32> order_;
    renderer::GBufferTargets targets_;
    renderer::GraphResource accum_;
    bool made_ = false;
    renderer::ScopedRegistration registration_;  // last: destroyed first
};

}  // namespace vse::particles_render
