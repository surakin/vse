// Timestamp queries of the Vulkan device.
#include "rhi/vulkan/vulkan_device.h"

#include "rhi/rhi_log.h"

namespace vse::rhi::vulkan
{

QueryPoolHandle VulkanDevice::CreateQueryPool(const QueryPoolDesc& desc)
{
    const char* why = desc.Validate();
    if (why != nullptr)
    {
        RhiLog(LogVerbosity::Error, "Vulkan: CreateQueryPool: %s", why);
        return QueryPoolHandle{};
    }
    if (!(caps_.timestamp_period_ns > 0.0f))
    {
        return QueryPoolHandle{};
    }
    VkQueryPoolCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
    info.queryType = VK_QUERY_TYPE_TIMESTAMP;
    info.queryCount = desc.count;
    QueryPoolRes res;
    const VkResult result = fns_.CreateQueryPool(device_, &info, nullptr, &res.pool);
    if (result != VK_SUCCESS)
    {
        RhiLog(LogVerbosity::Error, "Vulkan: vkCreateQueryPool failed (%d)", static_cast<int>(result));
        return QueryPoolHandle{};
    }
    for (u32 i = 0; i < desc.count; ++i)
    {
        res.written.Push(0);
    }
    const VkQueryPool created = res.pool;
    LockGuard<Mutex> lock(resource_mutex_);
    const QueryPoolHandle handle = query_pools_.Allocate(Move(res));
    if (!handle.IsValid())
    {
        fns_.DestroyQueryPool(device_, created, nullptr);
    }
    return handle;
}

void VulkanDevice::DestroyQueryPool(QueryPoolHandle pool)
{
    LockGuard<Mutex> lock(resource_mutex_);
    const u64 current = frame_number_.Load(MemoryOrder::Relaxed);
    const bool live = query_pools_.Retire(pool, frame_open_ ? current : current + 1);
    ENGINE_ASSERT(live, "DestroyQueryPool: handle is invalid or already destroyed");
}

bool VulkanDevice::MarkQueries(QueryPoolHandle pool, u32 first, u32 count, QueryState state, VkQueryPool* vk_pool)
{
    LockGuard<Mutex> lock(resource_mutex_);
    QueryPoolRes* res = query_pools_.Get(pool);
    if (res == nullptr || first > res->written.Size() || count > res->written.Size() - first)
    {
        return false;
    }
    for (u32 i = 0; i < count; ++i)
    {
        if (state == QueryState::Written && res->written[first + i] != static_cast<u8>(QueryState::Reset))
        {
            return false;
        }
    }
    for (u32 i = 0; i < count; ++i)
    {
        res->written[first + i] = static_cast<u8>(state);
    }
    *vk_pool = res->pool;
    return true;
}

void VulkanDevice::NoteSubmitted(QueryPoolHandle pool, u32 index)
{
    LockGuard<Mutex> lock(resource_mutex_);
    QueryPoolRes* res = query_pools_.Get(pool);
    if (res != nullptr && index < res->written.Size() && res->written[index] == static_cast<u8>(QueryState::Written))
    {
        res->written[index] = static_cast<u8>(QueryState::Submitted);
    }
}

bool VulkanDevice::QueriesInRange(QueryPoolHandle pool, u32 first, u32 count)
{
    LockGuard<Mutex> lock(resource_mutex_);
    const QueryPoolRes* res = query_pools_.Get(pool);
    return res != nullptr && first <= res->written.Size() && count <= res->written.Size() - first;
}

bool VulkanDevice::ReadTimestamps(QueryPoolHandle pool, u32 first, u32 count, u64* ticks)
{
    LockGuard<Mutex> lock(resource_mutex_);
    const QueryPoolRes* res = query_pools_.Get(pool);
    if (res == nullptr || ticks == nullptr || count == 0 || first > res->written.Size() ||
        count > res->written.Size() - first)
    {
        return false;
    }
    for (u32 i = 0; i < count; ++i)
    {
        if (res->written[first + i] != static_cast<u8>(QueryState::Submitted))
        {
            return false;  // asking Vulkan about a query no submission writes is an error
        }
    }
    // No wait: VK_NOT_READY until the GPU has written every one.
    return fns_.GetQueryPoolResults(device_, res->pool, first, count, static_cast<usize>(count) * sizeof(u64), ticks,
                                    sizeof(u64), VK_QUERY_RESULT_64_BIT) == VK_SUCCESS;
}

}  // namespace vse::rhi::vulkan
