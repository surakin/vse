#pragma once

//! The compute sort that puts one emitter's particles back to front on the GPU.
//!
//! A bitonic sort of (key, spawn index) pairs on a key and an index buffer, never on the particle data: the draw reads
//! the particles through the sorted indices (the slot of an index is the index modulo the capacity). The keys are the
//! CPU's (`particles::SortKeyOfDepth`) and the spawn index breaks ties, so the order is exactly the CPU's.

#include "particles/particle_sort.h"
#include "particles/particle_status.h"
#include "particles_render/gpu_particle_buffer.h"
#include "renderer/device_resources.h"
#include "rhi/command_list.h"
#include "rhi/device.h"
#include "types.h"

namespace vse::particles_render
{

/// The sort objects of one emitter's buffer, rebuilt on a device reset.
///
/// The key and index buffers hold nothing between frames (every `Record` makes them again from the particles), so a
/// reset needs no CPU copy of them.
///
/// - Thread-safety: owner-thread-only.
/// - Ownership: owns its shader, layout, pipeline, buffers and bind group; borrows the device (until `Release`), the
///   registry (until destroyed) and the particle buffer, which must outlive it.
class GpuParticleSort final : public renderer::Recreatable
{
public:
    GpuParticleSort() = default;
    /// Releases the objects and leaves the registry.
    ~GpuParticleSort() override;
    GpuParticleSort(const GpuParticleSort&) = delete;
    GpuParticleSort& operator=(const GpuParticleSort&) = delete;

    /// Creates the objects for a buffer and registers the owner.
    ///
    /// - Param registry: the reset registry; null for an owner that does not survive a reset.
    /// - Param device: a device that takes SPIR-V compute shaders.
    /// - Param buffer: the particles to sort; must be live, and outlive this object.
    /// - Returns: `Ok`, `Unsupported` when the device takes no SPIR-V, or `Budget` when it refuses an object.
    /// - Ownership: all three are borrowed.
    /// - Aborts: `device` or `buffer` is null.
    /// - Fails: as returned; nothing stays allocated or registered.
    particles::Status Init(renderer::DeviceResources* registry, rhi::Device* device, const GpuParticleBuffer* buffer);

    /// Records the key pass and the sort passes for the window of a record.
    ///
    /// Leaves the key and index buffers in `ShaderWrite` and the ring in `ShaderRead`; the draw (or a test's readback)
    /// moves them on.
    ///
    /// - Param list: a command list that is recording.
    /// - Param record: the latest step's record (the window to sort).
    /// - Param view: the camera.
    /// - Param ring_from: the state the particle ring is in now.
    /// - Param sorted_from: the state the key and index buffers are in (`Undefined` the first time).
    /// - Returns: false when released or when the window is empty; nothing is recorded then.
    /// - Ownership: borrowed for the call.
    /// - Aborts: `list` is null.
    /// - Fails: as returned.
    bool Record(rhi::CommandList* list, const SpawnRecord& record, const particles::SortView& view,
                rhi::ResourceState ring_from, rhi::ResourceState sorted_from) const;

    /// Returns the buffer of sorted spawn indices; the first live-count entries are the live particles, back to front.
    ///
    /// - Fails: returns an invalid handle while released.
    rhi::BufferHandle Indices() const { return indices_; }

    /// Returns the buffer of keys.
    ///
    /// - Fails: returns an invalid handle while released.
    rhi::BufferHandle Keys() const { return keys_; }

    void Release() override;
    bool Recreate(rhi::Device* device) override;
    bool Live() const override { return group_.IsValid(); }
    const char* RecreatableName() const override { return "particle sort"; }

private:
    bool Build(rhi::Device* device);

    rhi::Device* device_ = nullptr;
    const GpuParticleBuffer* buffer_ = nullptr;
    rhi::ShaderHandle shader_;
    rhi::BindGroupLayoutHandle layout_;
    rhi::PipelineHandle pipeline_;
    rhi::BufferHandle keys_;
    rhi::BufferHandle indices_;
    rhi::BindGroupHandle group_;
    u32 padded_capacity_ = 0;
    bool made_ = false;
    renderer::ScopedRegistration registration_;  // last: destroyed first
};

}  // namespace vse::particles_render
