#pragma once

//! GPU time of each pass of a render graph, from timestamp queries: a pool per frame slot, read back without waiting
//! when the slot comes round again.

#include "containers/array.h"
#include "containers/span.h"
#include "renderer/device_resources.h"
#include "rhi/rhi.h"
#include "types.h"

namespace vse::renderer
{

class RenderGraph;

/// The GPU time of one pass.
///
/// - Thread-safety: thread-compatible plain data.
struct PassTiming
{
    char name[48] = {};      ///< The pass's name, cut to fit.
    f64 milliseconds = 0.0;  ///< Its GPU time.
};

/// Times the passes of the graphs a renderer records.
///
/// Call [[renderer::GpuTimer::BeginFrame]] after the device's `BeginFrame`, before the graph executes: it reads the
/// times the slot's earlier frame wrote and gives the graph its queries.
///
/// - Thread-safety: thread-compatible; the thread that renders.
/// - Ownership: owns its query pools; they are released and made again with the device.
class GpuTimer final : public Recreatable
{
public:
    /// The most passes of one frame that are timed; later passes are not.
    static constexpr u32 kMaxPasses = 128;

    /// Makes a timer for a device; the pools are made on first use.
    ///
    /// - Param device: the device.
    /// - Ownership: `device` is borrowed.
    explicit GpuTimer(rhi::Device* device) : device_(device) {}
    /// Releases the pools.
    ~GpuTimer() override;
    GpuTimer(const GpuTimer&) = delete;
    GpuTimer& operator=(const GpuTimer&) = delete;

    /// Releases and rebuilds the pools with a device reset.
    ///
    /// - Param resources: the registry, or null for none.
    /// - Returns: true when registered, or when there is no registry.
    /// - Fails: returns false when the registry is full.
    /// - Ownership: `resources` is borrowed and must outlive the timer.
    bool RegisterWith(DeviceResources* resources) { return registration_.Attach(resources, this, tiers::kPasses); }

    /// Reads what this frame's slot holds and gives the graph the slot's queries.
    ///
    /// - Param graph: the graph about to execute.
    /// - Param frame: the frame number.
    /// - Fails: on a device without timestamps the graph is left untimed.
    /// - Ownership: `graph` is borrowed for the call.
    void BeginFrame(RenderGraph* graph, u64 frame);

    /// Remembers which passes the executed graph timed; call after it executed.
    ///
    /// - Param graph: the graph given to [[renderer::GpuTimer::BeginFrame]].
    /// - Param frame: the same frame number.
    void EndFrame(const RenderGraph& graph, u64 frame);

    /// Returns the passes of the newest frame whose times have been read, in the order they ran.
    ///
    /// - Returns: empty before any were read.
    Span<const PassTiming> Latest() const { return Span<const PassTiming>(latest_.Data(), latest_count_); }

    void Release() override;
    bool Recreate(rhi::Device* device) override;
    bool Live() const override { return !released_; }
    const char* RecreatableName() const override { return "gpu timer"; }

private:
    // More than the most frames in flight (3), so a slot's frame is over when the slot comes round.
    static constexpr u32 kSlots = 4;

    struct Slot
    {
        rhi::QueryPoolHandle pool;
        Array<PassTiming, kMaxPasses> passes;
        Array<u32, kMaxPasses> position = {};  // each pass's place in the schedule: its queries are 2p and 2p+1
        u32 count = 0;
    };

    rhi::Device* device_;
    Array<Slot, kSlots> slots_;
    Array<PassTiming, kMaxPasses> latest_;
    u32 latest_count_ = 0;
    bool released_ = false;
    ScopedRegistration registration_;
};

}  // namespace vse::renderer
