// Timestamp queries of the Direct3D 12 device: a query heap and a readback buffer the queries are resolved into. A
// resolved value may be read once the fence of the submission that resolved it has been reached.

#include "log/assert.h"
#include "rhi/dx12/dx12_device.h"
#include "rhi/rhi_log.h"

namespace vse::rhi::dx12
{

QueryPoolHandle Dx12Device::CreateQueryPool(const QueryPoolDesc& desc)
{
    if (const char* why = desc.Validate())
    {
        RhiLog(LogVerbosity::Error, "CreateQueryPool: %s", why);
        return {};
    }
    if (!(caps_.timestamp_period_ns > 0.0f))
    {
        return {};
    }
    QueryPoolRes res;
    D3D12_QUERY_HEAP_DESC heap{};
    heap.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
    heap.Count = desc.count;
    if (!Check(device_->CreateQueryHeap(&heap, __uuidof(ID3D12QueryHeap), res.heap.PutVoid()), "CreateQueryHeap"))
    {
        return {};
    }
    D3D12_RESOURCE_DESC rd{};
    rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    rd.Width = static_cast<u64>(desc.count) * sizeof(u64);
    rd.Height = 1;
    rd.DepthOrArraySize = 1;
    rd.MipLevels = 1;
    rd.SampleDesc.Count = 1;
    rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (!CreateCommitted(D3D12_HEAP_TYPE_READBACK, rd, D3D12_RESOURCE_STATE_COPY_DEST, desc.debug_name, &res.readback,
                         &res.bytes))
    {
        return {};
    }
    void* mapped = nullptr;
    if (!Check(res.readback->Map(0, nullptr, &mapped), "Map (timestamps)"))
    {
        ReleaseResourceBytes(res.bytes);
        return {};
    }
    res.ticks = static_cast<const u64*>(mapped);
    res.queries.Resize(desc.count);
    const u64 bytes = res.bytes;
    LockGuard<Mutex> lock(resource_mutex_);
    const QueryPoolHandle handle = query_pools_.Allocate(Move(res));
    if (!handle.IsValid())
    {
        ReleaseResourceBytes(bytes);
    }
    return handle;
}

void Dx12Device::DestroyQueryPool(QueryPoolHandle pool)
{
    LockGuard<Mutex> lock(resource_mutex_);
    const bool live = query_pools_.Retire(pool,
                                          frame_open_.Load(MemoryOrder::Relaxed) ? frame_number_ : frame_number_ + 1);
    ENGINE_ASSERT(live, "DestroyQueryPool: handle is invalid or already destroyed");
}

ID3D12QueryHeap* Dx12Device::MarkQueries(QueryPoolHandle pool, u32 first, u32 count, QueryState state,
                                         ID3D12Resource** readback)
{
    LockGuard<Mutex> lock(resource_mutex_);
    QueryPoolRes* res = query_pools_.Get(pool);
    if (res == nullptr || first > res->queries.Size() || count > res->queries.Size() - first)
    {
        return nullptr;
    }
    if (state == QueryState::Written)
    {
        for (u32 i = 0; i < count; ++i)
        {
            if (res->queries[first + i].state != QueryState::Reset)
            {
                return nullptr;
            }
        }
    }
    if (state != QueryState::None)  // None only asks for the pool
    {
        for (u32 i = 0; i < count; ++i)
        {
            res->queries[first + i] = Query{state, 0};
        }
    }
    if (readback != nullptr)
    {
        *readback = res->readback.Get();
    }
    return res->heap.Get();
}

void Dx12Device::NoteResolved(QueryPoolHandle pool, u32 first, u32 count, u64 fence)
{
    LockGuard<Mutex> lock(resource_mutex_);
    QueryPoolRes* res = query_pools_.Get(pool);
    for (u32 i = 0; res != nullptr && i < count; ++i)
    {
        Query& q = res->queries[first + i];  // the range was checked when the list recorded it
        if (q.state == QueryState::Written)
        {
            q.fence = fence;
        }
    }
}

bool Dx12Device::ReadTimestamps(QueryPoolHandle pool, u32 first, u32 count, u64* ticks)
{
    LockGuard<Mutex> lock(resource_mutex_);
    const QueryPoolRes* res = query_pools_.Get(pool);
    if (res == nullptr || ticks == nullptr || count == 0 || first > res->queries.Size() ||
        count > res->queries.Size() - first)
    {
        return false;
    }
    const u64 completed = fence_->GetCompletedValue();
    if (completed == ~0ull)
    {
        return false;  // the device was removed: the fence says nothing about what the GPU wrote
    }
    for (u32 i = 0; i < count; ++i)
    {
        const Query& q = res->queries[first + i];
        if (q.state != QueryState::Written || q.fence == 0 || q.fence > completed)
        {
            return false;  // not written, not resolved and submitted, or the GPU has not got there
        }
        ticks[i] = res->ticks[first + i];
    }
    return true;
}

}  // namespace vse::rhi::dx12
