#pragma once

//! The compute pass that runs one fixed step of one emitter on the GPU.
//!
//! The shader is the CPU reference written again: the same operations in the same order, minted without fused
//! multiply-adds, so the results made of `+ - *` are the reference's bits and the ones with a square root or a division
//! agree within a few units in the last place.

#include "particles/particle_status.h"
#include "particles_render/gpu_particle_buffer.h"
#include "renderer/device_resources.h"
#include "rhi/command_list.h"
#include "rhi/device.h"
#include "math/matrix.h"
#include "math/vector.h"
#include "types.h"

namespace vse::particles_render
{

/// The camera of a depth image, as the shader reads it (column-major, the layout of `Mat4`).
///
/// - Thread-safety: thread-compatible plain data.
struct GpuDepthView
{
    f32 view_projection[16] = {};          ///< World to clip.
    f32 inverse_view_projection[16] = {};  ///< Clip to world.
    f32 eye[3] = {};                       ///< The camera's position.
    f32 forward[3] = {0.0f, 0.0f, -1.0f};  ///< The direction it looks along (unit).
    f32 width = 1.0f;                      ///< The depth image's width in pixels.
    f32 height = 1.0f;                     ///< The depth image's height in pixels.
    f32 reserved[2] = {};                  ///< Padding of the shader's block.
};

/// Makes the depth view of a camera.
///
/// - Param view_projection: world to clip, with depth in 0 to 1.
/// - Param eye: the camera's position.
/// - Param forward: the direction it looks along (unit).
/// - Param width: the image's width in pixels, 1 or more.
/// - Param height: the image's height in pixels, 1 or more.
/// - Param out: receives the view; not null.
/// - Returns: false when the matrix cannot be inverted (the view is then left empty).
/// - Ownership: `out` is the caller's.
/// - Aborts: `out` is null.
/// - Fails: as returned.
bool MakeGpuDepthView(const Mat4& view_projection, const Vec3& eye, const Vec3& forward, u32 width, u32 height,
                      GpuDepthView* out);

/// What a step needs besides the spawn record: the stepper's gravity and where the emitter is and how fast it moves.
///
/// - Thread-safety: thread-compatible plain data.
struct GpuStepInputs
{
    f32 gravity[3] = {};           ///< An acceleration added to every velocity, metres per second squared.
    f32 emitter_position[3] = {};  ///< Where the emitter is.
    f32 emitter_velocity[3] = {};  ///< How fast it moves.
    /// The depth image an emitter with `GpuSimParams::depth` hits: the previous frame's depth, in the `ShaderRead`
    /// state (invalid: nothing is hit by depth this step).
    rhi::TextureHandle depth;
    GpuDepthView depth_view;  ///< The camera that drew `depth`.
    u64 frame_index = 0;  ///< The frame number; it must rise from one frame to the next (the views rotate over three).
};

/// What a child's spawn takes from a link.
///
/// - Thread-safety: thread-compatible plain data.
struct GpuSpawnLink
{
    bool collision = false;              ///< The parent's collisions; false is its deaths.
    u32 count = 1;                       ///< Particles per event.
    f32 probability = 1.0f;              ///< The chance of each.
    f32 inherit = 0.0f;                  ///< The part of the event's velocity added.
    bool inherit_colour = false;         ///< Takes the event's colour.
    f32 offset[3] = {0.0f, 0.0f, 0.0f};  ///< From the parent's space to the child's.
};

/// The shader, the layout and the pipeline of the particle step, rebuilt on a device reset.
///
/// It sits at the lowest tier, so that on a reset the buffers that hold bind groups made with its layout are released
/// before it and recreated after it.
///
/// - Thread-safety: owner-thread-only.
/// - Ownership: owns its shader, layout and pipeline; borrows the device (until `Release`) and the registry (until
///   destroyed). It must outlive every [[particles_render::GpuParticleBuffer]] simulated with it.
class GpuParticleSimulator final : public renderer::Recreatable
{
public:
    GpuParticleSimulator() = default;
    /// Releases the objects and leaves the registry.
    ~GpuParticleSimulator() override;
    GpuParticleSimulator(const GpuParticleSimulator&) = delete;
    GpuParticleSimulator& operator=(const GpuParticleSimulator&) = delete;

    /// Creates the shader, the layout and the pipeline, and registers the owner.
    ///
    /// - Param registry: the reset registry; null for an owner that does not survive a reset.
    /// - Param device: a device that takes SPIR-V or DXIL compute shaders.
    /// - Returns: `Ok`, `Unsupported` when the device takes Metal libraries (none is minted), or `Budget` when it
    /// refuses an object.
    /// - Ownership: the registry and the device are borrowed.
    /// - Aborts: `device` is null.
    /// - Fails: as returned; nothing stays allocated or registered.
    particles::Status Init(renderer::DeviceResources* registry, rhi::Device* device);

    /// Returns the device the objects are made on: the newest one after a reset, null while they are released.
    ///
    /// - Ownership: borrowed.
    /// - Fails: never.
    rhi::Device* Device() const { return device_; }

    /// Returns the bind group layout of a buffer's group: the ring, then the parameters.
    ///
    /// - Fails: returns an invalid handle while released.
    rhi::BindGroupLayoutHandle Layout() const { return layout_; }

    /// Returns the one-texel height texture bound for an emitter that has no height field.
    ///
    /// - Fails: returns an invalid handle while released.
    rhi::TextureHandle PlaceholderHeight() const { return dummy_height_; }

    /// Records one step: a barrier on the ring, the push constants and the dispatch over the record's window.
    ///
    /// Leaves the ring in `ShaderWrite`; a following step passes `ShaderWrite` as `from`, a reader moves it on.
    ///
    /// - Param list: a command list that is recording.
    /// - Param buffer: a buffer set up with `SetSimulation`; its freshly uploaded parameters are moved to the read
    /// state
    ///   by the first pass recorded (the command list must be the one submitted next).
    /// - Param record: the step's record from `PlanStep`.
    /// - Param inputs: the step's inputs.
    /// - Param from: the state the ring is in now.
    /// - Returns: false when the buffer is not simulated, the simulator is released or the window is empty; nothing is
    ///   recorded then.
    /// - Ownership: borrowed for the call.
    /// - Aborts: `list` is null.
    /// - Fails: as returned.
    bool Record(rhi::CommandList* list, GpuParticleBuffer& buffer, const SpawnRecord& record,
                const GpuStepInputs& inputs, rhi::ResourceState from) const;

    /// Records the emptying of a child's ring, which holds nothing of its own until its parent's events spawn there.
    ///
    /// - Param list: the list, outside a rendering pass.
    /// - Param child: a buffer with `SetLinks(.., true)`.
    /// - Param from: the ring's state; it is left in `ShaderWrite`.
    /// - Aborts: `list` is null, or the simulator or buffer is not made for it.
    /// - Ownership: borrows its arguments; the buffers are the emitters'.
    /// - Thread-safety: owner-thread-only.
    void RecordInit(rhi::CommandList* list, GpuParticleBuffer& child, rhi::ResourceState from) const;

    /// Records the spawn of a child's particles from the events of its parent's last step: a pass that sizes it and an
    /// indirect dispatch that makes them.
    ///
    /// - Param list: the list, outside a rendering pass.
    /// - Param parent: the buffer whose events are read.
    /// - Param child: the buffer that spawns.
    /// - Param record: the child's step (its capacity and seed are used).
    /// - Param link: what an event spawns.
    /// - Param from: the child ring's state; it is left in `ShaderWrite`.
    /// - Returns: false when nothing was recorded.
    /// - Aborts: `list` is null.
    /// - Fails: as returned.
    /// - Ownership: borrows its arguments; the buffers are the emitters'.
    /// - Thread-safety: owner-thread-only.
    bool RecordSpawn(rhi::CommandList* list, GpuParticleBuffer& parent, GpuParticleBuffer& child,
                     const SpawnRecord& record, const GpuSpawnLink& link, rhi::ResourceState from) const;

    /// Returns the buffer the event bindings of an emitter without links point at.
    ///
    /// - Fails: never.
    rhi::BufferHandle PlaceholderEvents() const { return dummy_events_; }

    void Release() override;
    bool Recreate(rhi::Device* device) override;
    bool Live() const override { return pipeline_.IsValid(); }
    const char* RecreatableName() const override { return "particle simulator"; }

private:
    bool Build(rhi::Device* device);

    rhi::Device* device_ = nullptr;
    rhi::ShaderHandle shader_;
    rhi::BindGroupLayoutHandle layout_;
    rhi::TextureHandle dummy_height_;
    rhi::BufferHandle dummy_events_;
    mutable bool dummy_pending_ = false;  // not yet moved to a shader state

    void PrepareDummy(rhi::CommandList* list) const;
    rhi::TextureHandle dummy_depth_;
    rhi::BindGroupLayoutHandle depth_layout_;
    rhi::BufferHandle depth_view_[3];  // kViewsPerFrame views each, one region per Record that uses depth
    rhi::BufferHandle empty_view_;
    rhi::BindGroupHandle empty_group_;  // set 1 of a step without a depth image
    u64 view_stride_ = 0;
    mutable u64 views_frame_ = ~0ull;
    mutable u32 views_used_ = 0;
    rhi::PipelineHandle pipeline_;
    bool made_ = false;
    renderer::ScopedRegistration registration_;  // last: destroyed first
};

}  // namespace vse::particles_render
