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
#include "types.h"

namespace vse::particles_render
{

/// What a step needs besides the spawn record: the stepper's gravity and where the emitter is and how fast it moves.
///
/// - Thread-safety: thread-compatible plain data.
struct GpuStepInputs
{
    f32 gravity[3] = {};           ///< An acceleration added to every velocity, metres per second squared.
    f32 emitter_position[3] = {};  ///< Where the emitter is.
    f32 emitter_velocity[3] = {};  ///< How fast it moves.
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
    /// - Param device: a device that takes SPIR-V compute shaders.
    /// - Returns: `Ok`, `Unsupported` when the device takes no SPIR-V, or `Budget` when it refuses an object.
    /// - Ownership: the registry and the device are borrowed.
    /// - Aborts: `device` is null.
    /// - Fails: as returned; nothing stays allocated or registered.
    particles::Status Init(renderer::DeviceResources* registry, rhi::Device* device);

    /// Returns the bind group layout of a buffer's group: the ring, then the parameters.
    ///
    /// - Fails: returns an invalid handle while released.
    rhi::BindGroupLayoutHandle Layout() const { return layout_; }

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

    void Release() override;
    bool Recreate(rhi::Device* device) override;
    bool Live() const override { return pipeline_.IsValid(); }
    const char* RecreatableName() const override { return "particle simulator"; }

private:
    bool Build(rhi::Device* device);

    rhi::Device* device_ = nullptr;
    rhi::ShaderHandle shader_;
    rhi::BindGroupLayoutHandle layout_;
    rhi::PipelineHandle pipeline_;
    bool made_ = false;
    renderer::ScopedRegistration registration_;  // last: destroyed first
};

}  // namespace vse::particles_render
