#include <catch2/catch_test_macros.hpp>

#include "fill.comp.spv.inc"
#include "gpu_fixture.h"
#include "rhi/rhi.h"
#include "rhi/rhi_log.h"
#include "rhi/vulkan/vulkan_device.h"
#include "triangle.vert.spv.inc"

using namespace vse;
using namespace vse::rhi;
using namespace vse::rhi::vulkan;

namespace
{

struct VulkanComputeTestQuietLog
{
    bool saved = LogRhi.Enabled();
    VulkanComputeTestQuietLog() { LogRhi.SetEnabled(false); }
    ~VulkanComputeTestQuietLog() { LogRhi.SetEnabled(saved); }
};

struct ComputeDevice
{
    gpu_test::GpuFixture fx;
    VulkanDevicePtr device;

    ComputeDevice()
    {
        fx.RequireValidation();
        DeviceCreateInfo info;
        info.validation = ValidationSetting::On;
        info.sync_validation = true;
        info.pipeline_cache = false;
        device = VulkanDevice::Create(info);  // no window: compute and offscreen only
        if (device == nullptr)
        {
            SKIP("no suitable Vulkan device");
        }
    }
    ~ComputeDevice()
    {
        if (device != nullptr)
        {
            device->WaitIdle();
            device.Reset();
        }
    }

    ShaderHandle Shader(const u32* words, usize count)
    {
        ShaderDesc d;
        d.stage = ShaderStage::Compute;
        d.SetCode(SpirvBlob(words, count));
        return device->CreateShader(d);
    }

    BindGroupLayoutHandle StorageLayout(u32 buffers)
    {
        BindingDesc entries[2] = {{0, BindingType::StorageBuffer, ShaderStage::Compute, 1},
                                  {1, BindingType::StorageBuffer, ShaderStage::Compute, 1}};
        BindGroupLayoutDesc ld;
        ld.entries = rhi::Span<BindingDesc>(entries, buffers);
        return device->CreateBindGroupLayout(ld);
    }
};

}  // namespace

TEST_CASE("Compute pipeline creation refuses bad input", "[rhi][vulkan][gpu][compute]")
{
    ComputeDevice t;
    t.fx.ExpectErrors(0);
    VulkanComputeTestQuietLog quiet;
    const ShaderHandle cs = t.Shader(shaders::kFillCompSpv, shaders::kFillCompSpvWordCount);
    const BindGroupLayoutHandle one = t.StorageLayout(1);

    ComputePipelineDesc cp;
    CHECK_FALSE(t.device->CreateComputePipeline(cp).IsValid());  // no shader

    ShaderDesc vd;
    vd.stage = ShaderStage::Vertex;  // a compute module declared as a vertex shader is refused by the module check
    vd.SetCode(SpirvBlob(shaders::kFillCompSpv, shaders::kFillCompSpvWordCount));
    CHECK_FALSE(t.device->CreateShader(vd).IsValid());

    // A shader of another stage is not a compute shader.
    ShaderDesc vertex;
    vertex.stage = ShaderStage::Vertex;
    vertex.SetCode(SpirvBlob(shaders::kTriangleVertSpv, shaders::kTriangleVertSpvWordCount));
    const ShaderHandle vs = t.device->CreateShader(vertex);
    REQUIRE(vs.IsValid());
    cp.shader = vs;
    CHECK_FALSE(t.device->CreateComputePipeline(cp).IsValid());
    t.device->DestroyShader(vs);

    cp.shader = cs;
    cp.bind_group_layouts[0] = one;
    cp.bind_group_layout_count = 1;
    cp.push_constant_bytes = 6;  // not a multiple of 4
    CHECK_FALSE(t.device->CreateComputePipeline(cp).IsValid());
    cp.push_constant_bytes = 8;  // fill.comp's {k, count} (Phase 21 Day 299)

    t.device->DestroyBindGroupLayout(one);
    t.device->WaitIdle();
    t.device->BeginFrame();
    t.device->EndFrame();
    t.device->WaitIdle();
    CHECK_FALSE(t.device->CreateComputePipeline(cp).IsValid());  // the layout is gone
    t.device->DestroyShader(cs);
}

TEST_CASE("Timestamps written around work read back in order", "[rhi][vulkan][gpu][query]")
{
    ComputeDevice c;
    if (!(c.device->Caps().timestamp_period_ns > 0.0f))
    {
        SKIP("the device writes no timestamps");
    }
    const QueryPoolHandle pool = c.device->CreateQueryPool(QueryPoolDesc{2, "test"});
    REQUIRE(pool.IsValid());
    BufferDesc bd;
    bd.size = 16u << 20;
    bd.usage = BufferUsage::CopySrc | BufferUsage::CopyDst;
    const BufferHandle a = c.device->CreateBuffer(bd);
    const BufferHandle b = c.device->CreateBuffer(bd);
    c.device->BeginFrame();
    CommandList* list = c.device->CreateCommandList();
    list->Begin();
    list->ResetQueries(pool, 0, 2);
    list->WriteTimestamp(pool, 0);
    list->Barrier(a, ResourceState::Undefined, ResourceState::CopySrc);
    list->Barrier(b, ResourceState::Undefined, ResourceState::CopyDst);
    list->CopyBuffer(a, b, 0, 0, bd.size);
    list->WriteTimestamp(pool, 1);
    list->ResolveQueries(pool, 0, 2);
    list->End();
    const FenceValue fence = c.device->Submit(&list, 1);
    c.device->EndFrame();
    REQUIRE(c.device->WaitFence(fence, 2'000'000'000ull));
    u64 ticks[2] = {};
    REQUIRE(c.device->ReadTimestamps(pool, 0, 2, ticks));
    CHECK(ticks[1] > ticks[0]);
    c.device->DestroyQueryPool(pool);
    c.device->DestroyBuffer(a);
    c.device->DestroyBuffer(b);
}
