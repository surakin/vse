#include "containers/vector.h"

#include <catch2/catch_test_macros.hpp>

#include "backend_fixture.h"
#include "mem/arena_allocator.h"
#include "renderer/render_graph.h"
#include "renderer/scale_pass.h"
#include "renderer/transient_pool.h"

using namespace vse;
using namespace vse::renderer;

namespace
{

constexpr u32 kChecker = 32;

struct ScaleShot
{
    ScalePass* pass = nullptr;
    rhi::TextureHandle source;
    rhi::TextureHandle target;
    u32 size = 0;
};

// Draws a one-texel checkerboard of black and white through the pass into a target of `size` and returns its pixels.
Vector<byte> Scaled(rhi::Device* device, u32 size)
{
    Vector<byte> checker;
    checker.Resize(static_cast<usize>(kChecker) * kChecker * 4);
    for (u32 y = 0; y < kChecker; ++y)
    {
        for (u32 x = 0; x < kChecker; ++x)
        {
            byte* p = checker.Data() + (static_cast<usize>(y) * kChecker + x) * 4;
            const byte v = static_cast<byte>((x + y) % 2 == 0 ? 255 : 0);
            p[0] = p[1] = p[2] = v;
            p[3] = static_cast<byte>(255);
        }
    }
    rhi::TextureDesc sd;
    sd.width = kChecker;
    sd.height = kChecker;
    sd.format = rhi::Format::RGBA8_SRGB;
    sd.usage = rhi::TextureUsage::Sampled | rhi::TextureUsage::CopyDst;
    const rhi::TextureHandle source = device->CreateTexture(sd);
    REQUIRE(source.IsValid());
    device->UploadTexture(source, 0, 0, checker.Data(), kChecker * 4);
    rhi::TextureDesc td = sd;
    td.width = size;
    td.height = size;
    td.usage = rhi::TextureUsage::ColorAttachment | rhi::TextureUsage::CopySrc;
    const rhi::TextureHandle target = device->CreateTexture(td);
    REQUIRE(target.IsValid());
    {
        ScalePass pass(device);
        REQUIRE(pass.Valid());
        TransientPool pool(device, TransientPoolDesc{});
        ArenaAllocator arena(1u << 20);
        RenderGraph graph(&arena, RenderGraphDesc{});
        pool.BeginFrame(0);
        const GraphResource in = graph.ImportTexture("source", source, rhi::ResourceState::ShaderRead,
                                                     rhi::ResourceState::ShaderRead, false);
        const GraphResource out = graph.ImportTexture("target", target, rhi::ResourceState::Undefined,
                                                      rhi::ResourceState::CopySrc, false);
        pass.AddToGraph(&graph, in, kChecker, kChecker, out, size, size, rhi::Format::RGBA8_SRGB);
        device->BeginFrame();
        rhi::CommandList* list = device->CreateCommandList();
        list->Begin();
        REQUIRE(graph.Execute(&pool, list));
        list->End();
        rhi::CommandList* lists[] = {list};
        REQUIRE(device->Submit(lists, 1) != 0);
        device->EndFrame();
        device->WaitIdle();
        pool.EndFrame();
    }
    Vector<byte> pixels;
    pixels.Resize(static_cast<usize>(size) * size * 4);
    REQUIRE(device->ReadbackTexture(target, 0, 0, pixels.Data(), pixels.Size(), rhi::ResourceState::CopySrc));
    device->DestroyTexture(target);
    device->DestroyTexture(source);
    return pixels;
}

}  // namespace

TEST_CASE("Drawn at twice the size a checkerboard comes out grey, and at the same size unchanged",
          "[rhi][gpu][antialiasing]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        if (backend != rhi::Backend::Vulkan)
        {
            continue;  // the shader has no DXIL or Metal build yet
        }
        gpu_test::BackendValidation validation(backend);
        rhi::DevicePtr device = gpu_test::CreateTestDevice(backend);
        const Vector<byte> half = Scaled(device.Get(), kChecker / 2);
        const u32 mid = kChecker / 4;
        const int grey = static_cast<int>(half[(static_cast<usize>(mid) * (kChecker / 2) + mid) * 4]);
        CHECK(grey >= 180);  // half the light is 188 in sRGB
        CHECK(grey <= 196);
        const Vector<byte> same = Scaled(device.Get(), kChecker);
        CHECK(static_cast<int>(same[0]) == 255);
        CHECK(static_cast<int>(same[4]) == 0);
    }
}
