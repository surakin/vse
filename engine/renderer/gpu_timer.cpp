#include "renderer/gpu_timer.h"

#include "cstr/cstr.h"
#include "renderer/render_graph.h"

namespace vse::renderer
{

GpuTimer::~GpuTimer()
{
    Release();
}

void GpuTimer::Release()
{
    for (Slot& slot : slots_)
    {
        if (slot.pool.IsValid())
        {
            device_->DestroyQueryPool(slot.pool);
        }
        slot.pool = rhi::QueryPoolHandle{};
        slot.count = 0;
    }
    latest_count_ = 0;
    released_ = true;
}

bool GpuTimer::Recreate(rhi::Device* device)
{
    device_ = device;
    released_ = false;
    return true;
}

void GpuTimer::BeginFrame(RenderGraph* graph, u64 frame)
{
    released_ = false;
    Slot& slot = slots_[frame % kSlots];
    if (slot.count > 0)
    {
        const f64 period_ms = static_cast<f64>(device_->Caps().timestamp_period_ns) / 1.0e6;
        const u32 bits = device_->Caps().timestamp_valid_bits;
        const u64 valid = bits >= 64 ? ~static_cast<u64>(0) : (static_cast<u64>(1) << bits) - 1;
        u32 read = 0;
        for (u32 i = 0; i < slot.count; ++i)
        {
            Array<u64, 2> ticks = {};
            if (!device_->ReadTimestamps(slot.pool, 2 * slot.position[i], 2, ticks.Data()))
            {
                continue;
            }
            latest_[read] = slot.passes[i];
            latest_[read].milliseconds = static_cast<f64>((ticks[1] - ticks[0]) & valid) *
                                         period_ms;  // the counter wraps
            ++read;
        }
        if (read > 0)
        {
            latest_count_ = read;
        }
        slot.count = 0;
    }
    if (!slot.pool.IsValid())
    {
        rhi::QueryPoolDesc desc;
        desc.count = 2 * kMaxPasses;
        desc.debug_name = "gpu timer";
        slot.pool = device_->CreateQueryPool(desc);
    }
    if (slot.pool.IsValid())
    {
        graph->SetTimestampQueries(slot.pool, kMaxPasses);
    }
}

void GpuTimer::EndFrame(const RenderGraph& graph, u64 frame)
{
    Slot& slot = slots_[frame % kSlots];
    slot.count = 0;
    if (!slot.pool.IsValid())
    {
        return;
    }
    const u32 scheduled = graph.ScheduleCount() < kMaxPasses ? graph.ScheduleCount() : kMaxPasses;
    for (u32 position = 0; position < scheduled; ++position)
    {
        const char* name = graph.TimedPassName(position);
        if (name == nullptr)
        {
            continue;
        }
        PassTiming& pass = slot.passes[slot.count];
        usize n = 0;
        for (; name[n] != 0 && n + 1 < sizeof(pass.name); ++n)
        {
            pass.name[n] = name[n];
        }
        pass.name[n] = 0;
        slot.position[slot.count] = position;
        ++slot.count;
    }
}

}  // namespace vse::renderer
