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
    /// - Param device: a device that takes SPIR-V or DXIL compute shaders.
    /// - Param buffer: the particles to sort; must be live, and outlive this object.
    /// - Returns: `Ok`, `Unsupported` when the device takes Metal libraries (none is minted), or `Budget` when it
    /// refuses an object.
    /// - Ownership: all three are borrowed.
    /// - Aborts: `device` or `buffer` is null.
    /// - Fails: as returned; nothing stays allocated or registered.
    particles::Status Init(renderer::DeviceResources* registry, rhi::Device* device, const GpuParticleBuffer* buffer);

    /// Records the key pass and the sort passes for the window of a record.
    ///
    /// Leaves the key and index buffers in `ShaderWrite` and the ring in `ShaderRead`. The object keeps track of the
    /// state of its two buffers: a caller that moves them on by itself (a readback) must move the index buffer back to
    /// `ShaderWrite`, or not sort again.
    ///
    /// - Param list: a command list that is recording.
    /// - Param record: the latest step's record (the window to sort).
    /// - Param view: the camera.
    /// - Param ring_from: the state the particle ring is in now.
    /// - Returns: false when released, when the window is empty, or when the buffer was initialised again since the
    /// sorter
    ///   was (see [[particles_render::GpuParticleSort::Usable]]); nothing is recorded then.
    /// - Ownership: borrowed for the call.
    /// - Aborts: `list` is null.
    /// - Fails: as returned.
    bool Record(rhi::CommandList* list, const SpawnRecord& record, const particles::SortView& view,
                rhi::ResourceState ring_from);

    /// Tells the sorter that a caller moved the index buffer to a state by itself (a readback), so that the next
    /// `Record` barriers from the right one.
    ///
    /// - Param state: the state the index buffer is in now.
    /// - Fails: never.
    void NoteIndicesState(rhi::ResourceState state) { indices_state_ = state; }

    /// Records the barrier that lets a vertex shader read the sorted indices.
    ///
    /// - Param list: a command list that is recording.
    /// - Ownership: the list is borrowed for the call.
    /// - Aborts: `list` is null.
    /// - Fails: records nothing when released or when the indices are not in `ShaderWrite`.
    void IndicesToRead(rhi::CommandList* list);

    /// Records the barrier that gives the sorted indices back to the next sort.
    ///
    /// - Param list: a command list that is recording.
    /// - Ownership: the list is borrowed for the call.
    /// - Aborts: `list` is null.
    /// - Fails: records nothing when released or when the indices are not in `ShaderRead`.
    void IndicesToWrite(rhi::CommandList* list);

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

    /// Returns whether a `Record` can sort: the sorter is live and its buffer still has the storage it was built for.
    ///
    /// - Fails: false while released, or after the buffer was initialised again without initialising the sorter.
    bool Usable() const { return group_.IsValid() && buffer_->Storage() == buffer_storage_at_build_; }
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
    // The buffer's storage handle when Build() ran. Record() checks it: a
    // re-Init of the buffer replaces the storage and invalidates the bind
    // group, so the sorter must be rebuilt too.
    rhi::BufferHandle buffer_storage_at_build_;
    rhi::ResourceState indices_state_ = rhi::ResourceState::Undefined;
    rhi::ResourceState keys_state_ = rhi::ResourceState::Undefined;
    bool made_ = false;
    renderer::ScopedRegistration registration_;  // last: destroyed first
};

}  // namespace vse::particles_render
