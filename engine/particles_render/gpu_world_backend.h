#pragma once

//! The GPU simulator as a `particles::ParticleWorld` uses it: one ring per emitter, the steps the world planned kept
//! until a command list takes them, and the rings replayed after a device reset.

#include "containers/vector.h"
#include "containers/unique_ptr.h"
#include "particles/particle_gpu_backend.h"
#include "particles_render/gpu_particle_buffer.h"
#include "particles_render/gpu_particle_simulator.h"
#include "renderer/device_resources.h"
#include "rhi/command_list.h"
#include "rhi/device.h"
#include "types.h"

namespace vse::particles_render
{

/// Runs a world's emitters on the GPU.
///
/// Give it to `ParticleWorld::SetGpuBackend`, update the world, then call `Record` once per frame in the command list
/// that is submitted before the particles are drawn. A device that runs no compute shaders (the null device, a headless
/// run) is refused emitter by emitter, so the world keeps them on the CPU. The depth image is not used: an emitter
/// simulated here does not collide with what the camera saw.
///
/// - Thread-safety: owner-thread-only.
/// - Ownership: owns the simulator and the rings; borrows the device and the reset registry, which must outlive it. It
///   must outlive the world's emitters.
class GpuWorldBackend final : public particles::ParticleGpuBackend
{
public:
    GpuWorldBackend() = default;
    ~GpuWorldBackend() override = default;
    GpuWorldBackend(const GpuWorldBackend&) = delete;
    GpuWorldBackend& operator=(const GpuWorldBackend&) = delete;

    /// Sets the device up. Without compute shaders nothing is made and every emitter is refused.
    ///
    /// - Param registry: the reset registry; null for a backend that does not survive a reset.
    /// - Param device: the device.
    /// - Returns: `Ok` (also for a device without compute), else what the simulator reported.
    /// - Ownership: all are borrowed.
    /// - Aborts: `device` is null, or the backend was set up already.
    /// - Fails: as returned; every emitter is then refused.
    particles::Status Init(renderer::DeviceResources* registry, rhi::Device* device);

    /// Records the steps the world planned since the last call and leaves the rings ready for a vertex shader.
    ///
    /// - Param list: a command list that is recording; the one submitted next.
    /// - Returns: how many steps were recorded.
    /// - Ownership: borrowed for the call.
    /// - Aborts: `list` is null.
    /// - Fails: a step that cannot be recorded (a released simulator or ring) is kept for the next call.
    u32 Record(rhi::CommandList* list);

    /// Returns the ring of a slot, or null. Valid until the slot's emitter is destroyed or made again.
    ///
    /// - Ownership: borrowed from the backend.
    /// - Fails: null for a slot without an emitter.
    const GpuParticleBuffer* Buffer(u32 slot) const;

    /// Returns the record of a slot's newest recorded step: the window to draw (empty before the first).
    ///
    /// - Fails: an empty record for a slot without an emitter.
    SpawnRecord Drawn(u32 slot) const;

    /// Returns where the state of a slot's ring is kept (`ParticleDraw::ring_state`), or null.
    ///
    /// - Ownership: borrowed from the backend, as long as `Buffer`.
    /// - Fails: null for a slot without an emitter.
    rhi::ResourceState* RingState(u32 slot);

    /// Returns how many planned steps wait for a `Record`.
    ///
    /// - Fails: never.
    u32 PendingSteps() const;

    particles::SimulatorReason Supports(const particles::EmitterDesc& desc,
                                        const particles::AnalyticCollision* planes) const override;
    bool Create(u32 slot, const particles::EmitterDesc& desc, const particles::ParticleConfig& config,
                const particles::AnalyticCollision* planes) override;
    bool Update(u32 slot, const particles::EmitterDesc& desc, const particles::AnalyticCollision* planes) override;
    void Destroy(u32 slot) override;
    void Restart(u32 slot, u32 next_index) override;
    u32 Step(u32 slot, const particles::GpuStepRequest& request) override;
    u32 WindowCount(u32 slot) const override;
    bool Alive(u32 slot) const override;
    bool TakeReplayRequest(u32 slot) override;

private:
    struct Planned
    {
        SpawnRecord record;
        GpuStepInputs inputs;
    };
    struct Emitter
    {
        GpuParticleBuffer buffer;
        Vector<Planned> pending;
        usize most_pending = 1;
        SpawnRecord drawn;
        GpuSimParams params;
        u32 generation = 0;  // of the buffer `state` is about
        bool lost = false;   // steps were thrown away: the ring is to be replayed
        rhi::ResourceState state = rhi::ResourceState::Undefined;
    };
    Emitter* Find(u32 slot) const;
    static void NoticeNewRing(Emitter* e);

    rhi::Device* device_ = nullptr;
    renderer::DeviceResources* registry_ = nullptr;
    GpuParticleSimulator sim_;  // before the rings, which hold groups made with its layout
    Vector<UniquePtr<Emitter>> emitters_;
};

}  // namespace vse::particles_render
