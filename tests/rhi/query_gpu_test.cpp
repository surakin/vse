// Timestamp queries on every GPU backend: written around a copy, read after the submission's fence, and reused.
#include <catch2/catch_test_macros.hpp>

#include "backend_fixture.h"
#include "rhi/rhi.h"

using namespace vse;
using namespace vse::rhi;

TEST_CASE("Timestamps read back in order on every backend and a query can be written again", "[rhi][gpu][query]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        gpu_test::BackendValidation validation(backend);
        DevicePtr device = gpu_test::CreateTestDevice(backend);
        if (!(device->Caps().timestamp_period_ns > 0.0f))
        {
            continue;
        }
        const QueryPoolHandle pool = device->CreateQueryPool(QueryPoolDesc{4, "test"});
        REQUIRE(pool.IsValid());
        CHECK(device->Resources().query_pools == 1);
        BufferDesc bd;
        bd.size = 16u << 20;
        bd.usage = BufferUsage::CopySrc | BufferUsage::CopyDst;
        const BufferHandle a = device->CreateBuffer(bd);
        const BufferHandle b = device->CreateBuffer(bd);
        u64 ticks[2] = {};
        CHECK_FALSE(device->ReadTimestamps(pool, 0, 2, ticks));  // nothing written yet
        for (u32 round = 0; round < 2; ++round)
        {
            device->BeginFrame();
            CommandList* list = device->CreateCommandList();
            list->Begin();
            list->ResetQueries(pool, 2, 2);
            list->WriteTimestamp(pool, 2);
            list->Barrier(a, ResourceState::Undefined, ResourceState::CopySrc);
            list->Barrier(b, ResourceState::Undefined, ResourceState::CopyDst);
            list->CopyBuffer(a, b, 0, 0, bd.size);
            list->WriteTimestamp(pool, 3);
            list->ResolveQueries(pool, 2, 2);
            list->End();
            CHECK_FALSE(device->ReadTimestamps(pool, 2, 2, ticks));  // recorded, not submitted
            const FenceValue fence = device->Submit(&list, 1);
            device->EndFrame();
            REQUIRE(device->WaitFence(fence, 2'000'000'000ull));
            REQUIRE(device->ReadTimestamps(pool, 2, 2, ticks));
            CHECK(ticks[1] > ticks[0]);
        }
        CHECK_FALSE(device->ReadTimestamps(pool, 0, 4, ticks));  // half of the range was never written
        CHECK_FALSE(device->ReadTimestamps(pool, 3, 2, ticks));  // outside the pool
        device->DestroyQueryPool(pool);
        CHECK_FALSE(device->ReadTimestamps(pool, 2, 2, ticks));
        device->DestroyBuffer(b);
        device->DestroyBuffer(a);
    }
}
