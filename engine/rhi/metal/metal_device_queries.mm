// MetalDevice: timestamp queries.
//
// A pool is one MTLCounterSampleBuffer of the timestamp counter set. Apple GPUs sample counters at the boundaries of an
// encoder only, so a command list writes a timestamp with a blit encoder of its own that fills a scratch buffer and
// samples at its end, between fences that order it after the encoder before and before the one after
// (metal_command_list.mm). A timestamp is readable when the list that wrote it has finished: the device keeps,
// per query, whether a list recorded it (not readable), or which fence of the timeline wrote it.

#include "sync/mutex.h"

#include "log/assert.h"
#include "os/os.h"
#include "rhi/metal/metal_device.h"
#include "rhi/rhi_log.h"

#import <Foundation/Foundation.h>

namespace vse::rhi::metal
{

namespace
{

f32 MeasureTimestampPeriodNs(id<MTLDevice> device)
{
    @autoreleasepool
    {
        if (![device supportsCounterSampling:MTLCounterSamplingPointAtStageBoundary])
        {
            return 0.0f;
        }
        id<MTLCounterSet> timestamps = nil;
        for (id<MTLCounterSet> set in device.counterSets)
        {
            if ([set.name isEqualToString:MTLCommonCounterSetTimestamp])
            {
                timestamps = set;
            }
        }
        if (timestamps == nil)
        {
            return 0.0f;
        }
        // The GPU's clock against the CPU's, which counts nanoseconds: two samples a millisecond or two apart.
        MTLTimestamp cpu0 = 0;
        MTLTimestamp gpu0 = 0;
        MTLTimestamp cpu1 = 0;
        MTLTimestamp gpu1 = 0;
        [device sampleTimestamps:&cpu0 gpuTimestamp:&gpu0];
        os::SleepNanos(2'000'000);
        [device sampleTimestamps:&cpu1 gpuTimestamp:&gpu1];
        if (gpu1 <= gpu0 || cpu1 <= cpu0)
        {
            return 0.0f;
        }
        const double period = static_cast<double>(cpu1 - cpu0) / static_cast<double>(gpu1 - gpu0);
        return period > 0.001 && period < 1000.0 ? static_cast<f32>(period) : 0.0f;
    }
}

}  // namespace

f32 TimestampPeriodNs(id<MTLDevice> device)
{
    // Measured once for each GPU: a device is made many times in a process (tests, resets).
    static Mutex cache_mutex;
    struct Entry
    {
        u64 id = 0;
        f32 period = 0.0f;
    };
    static Entry cache[8];
    static usize cached = 0;
    {
        LockGuard<Mutex> lock(cache_mutex);
        for (usize i = 0; i < cached; ++i)
        {
            if (cache[i].id == device.registryID)
            {
                return cache[i].period;
            }
        }
    }
    const f32 measured = MeasureTimestampPeriodNs(device);
    LockGuard<Mutex> lock(cache_mutex);
    if (cached < 8)
    {
        cache[cached++] = Entry{device.registryID, measured};
    }
    return measured;
}

QueryPoolHandle MetalDevice::CreateQueryPool(const QueryPoolDesc& desc)
{
    if (const char* why = desc.Validate())
    {
        RhiLog(LogVerbosity::Error, "CreateQueryPool: %s", why);
        return QueryPoolHandle{};
    }
    if (!(caps_.timestamp_period_ns > 0.0f))
    {
        return QueryPoolHandle{};  // this GPU cannot sample timestamps: not logged
    }
    QueryPoolRes res;
    @autoreleasepool
    {
        id<MTLCounterSet> timestamps = nil;
        for (id<MTLCounterSet> set in device_.counterSets)
        {
            if ([set.name isEqualToString:MTLCommonCounterSetTimestamp])
            {
                timestamps = set;
            }
        }
        MTLCounterSampleBufferDescriptor* d = [[MTLCounterSampleBufferDescriptor alloc] init];
        d.counterSet = timestamps;
        d.storageMode = MTLStorageModeShared;
        d.sampleCount = desc.count;
        d.label = desc.debug_name != nullptr ? [NSString stringWithUTF8String:desc.debug_name] : @"query pool";
        NSError* error = nil;
        res.buffer = [device_ newCounterSampleBufferWithDescriptor:d error:&error];
        if (res.buffer == nil)
        {
            RhiLog(LogVerbosity::Error, "CreateQueryPool: Metal could not make the sample buffer (%s)",
                   error != nil ? error.localizedDescription.UTF8String : "no reason given");
            return QueryPoolHandle{};
        }
    }
    res.scratch = [device_ newBufferWithLength:16 options:MTLResourceStorageModePrivate];
    if (res.scratch == nil)
    {
        RhiLog(LogVerbosity::Error, "CreateQueryPool: Metal could not make the scratch buffer");
        return QueryPoolHandle{};
    }
    res.scratch.label = @"timestamp scratch";
    res.states.Resize(desc.count);
    LockGuard<Mutex> lock(resource_mutex_);
    const QueryPoolHandle handle = query_pools_.Allocate(static_cast<QueryPoolRes&&>(res));
    if (!handle.IsValid())
    {
        RhiLog(LogVerbosity::Error, "CreateQueryPool: out of query pool slots");
    }
    return handle;
}

void MetalDevice::DestroyQueryPool(QueryPoolHandle pool)
{
    LockGuard<Mutex> lock(resource_mutex_);
    ENGINE_ASSERT(query_pools_.Get(pool) != nullptr, "DestroyQueryPool: handle is invalid or already destroyed");
    if (query_pools_.Get(pool) != nullptr)
    {
        query_pools_.Retire(pool, frame_open_.Load(MemoryOrder::Relaxed) ? frame_number_ : frame_number_ + 1);
    }
}

id<MTLCounterSampleBuffer> MetalDevice::RecordQueries(QueryPoolHandle pool, u32 first, u32 count,
                                                      id<MTLBuffer> __strong* scratch)
{
    LockGuard<Mutex> lock(resource_mutex_);
    QueryPoolRes* r = query_pools_.Get(pool);
    if (r == nullptr || first > r->states.Size() || count > r->states.Size() - first)
    {
        return nil;
    }
    for (u32 i = 0; i < count; ++i)
    {
        r->states[first + i] = QueryState{QueryState::Kind::Recorded, 0};
    }
    if (scratch != nullptr)
    {
        *scratch = r->scratch;
    }
    return r->buffer;
}

void MetalDevice::NoteQueriesSubmitted(const Vector<QueryTouch>& touches, u64 fence)
{
    LockGuard<Mutex> lock(resource_mutex_);
    for (const QueryTouch& t : touches)
    {
        QueryPoolRes* r = query_pools_.Get(t.pool);
        if (r != nullptr && t.index < r->states.Size())
        {
            r->states[t.index] = t.write ? QueryState{QueryState::Kind::Written, fence} : QueryState{};
        }
    }
}

bool MetalDevice::ReadTimestamps(QueryPoolHandle pool, u32 first, u32 count, u64* ticks)
{
    id<MTLCounterSampleBuffer> buffer = nil;
    {
        const u64 completed = CompletedFence();
        LockGuard<Mutex> lock(resource_mutex_);
        const QueryPoolRes* r = query_pools_.Get(pool);
        if (r == nullptr || first > r->states.Size() || count > r->states.Size() - first)
        {
            return false;
        }
        for (u32 i = 0; i < count; ++i)
        {
            const QueryState& q = r->states[first + i];
            if (q.kind != QueryState::Kind::Written || q.fence > completed)
            {
                return false;
            }
        }
        buffer = r->buffer;
    }
    @autoreleasepool
    {
        NSData* data = [buffer resolveCounterRange:NSMakeRange(first, count)];
        if (data == nil || data.length < sizeof(MTLCounterResultTimestamp) * count)
        {
            return false;
        }
        const MTLCounterResultTimestamp* values = static_cast<const MTLCounterResultTimestamp*>(data.bytes);
        for (u32 i = 0; i < count; ++i)
        {
            if (values[i].timestamp == MTLCounterErrorValue)
            {
                return false;
            }
            ticks[i] = values[i].timestamp;
        }
    }
    return true;
}

}  // namespace vse::rhi::metal
