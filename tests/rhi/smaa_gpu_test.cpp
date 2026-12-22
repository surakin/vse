#include "containers/vector.h"

#include <catch2/catch_test_macros.hpp>

#include "backend_fixture.h"
#include "lang/scalar.h"
#include "mem/arena_allocator.h"
#include "renderer/render_graph.h"
#include "renderer/smaa_pass.h"
#include "renderer/transient_pool.h"

using namespace vse;
using namespace vse::renderer;

namespace
{

constexpr u32 kSmaaSize = 64;

using Grey = u8 (*)(u32 x, u32 y);

// Slanted bright lines on black, one pixel wide steps, and a flat grey.
u8 Lines(u32 x, u32 y)
{
    return (y + x / 5) % 16 < 6 ? 255 : 0;
}
u8 Flat(u32, u32)
{
    return 90;
}

// Puts the picture through the SMAA passes and returns the red channel of the result.
Vector<u8> Smoothed(rhi::Device* device, Grey picture)
{
    Vector<byte> texels;
    texels.Resize(static_cast<usize>(kSmaaSize) * kSmaaSize * 4);
    for (u32 y = 0; y < kSmaaSize; ++y)
    {
        for (u32 x = 0; x < kSmaaSize; ++x)
        {
            byte* p = texels.Data() + (static_cast<usize>(y) * kSmaaSize + x) * 4;
            p[0] = p[1] = p[2] = static_cast<byte>(picture(x, y));
            p[3] = static_cast<byte>(255);
        }
    }
    rhi::TextureDesc sd;
    sd.width = kSmaaSize;
    sd.height = kSmaaSize;
    sd.format = rhi::Format::RGBA8_SRGB;
    sd.usage = rhi::TextureUsage::Sampled | rhi::TextureUsage::CopyDst;
    const rhi::TextureHandle source = device->CreateTexture(sd);
    REQUIRE(source.IsValid());
    device->UploadTexture(source, 0, 0, texels.Data(), kSmaaSize * 4);
    rhi::TextureDesc td = sd;
    td.usage = rhi::TextureUsage::ColorAttachment | rhi::TextureUsage::CopySrc;
    const rhi::TextureHandle target = device->CreateTexture(td);
    REQUIRE(target.IsValid());
    {
        SmaaPass pass(device);
        REQUIRE(pass.Valid());
        TransientPool pool(device, TransientPoolDesc{});
        ArenaAllocator arena(1u << 20);
        RenderGraph graph(&arena, RenderGraphDesc{});
        pool.BeginFrame(0);
        const GraphResource in = graph.ImportTexture("source", source, rhi::ResourceState::ShaderRead,
                                                     rhi::ResourceState::ShaderRead, false);
        const GraphResource out = graph.ImportTexture("target", target, rhi::ResourceState::Undefined,
                                                      rhi::ResourceState::CopySrc, false);
        pass.AddToGraph(&graph, in, out, kSmaaSize, kSmaaSize, rhi::Format::RGBA8_SRGB);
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
    pixels.Resize(static_cast<usize>(kSmaaSize) * kSmaaSize * 4);
    REQUIRE(device->ReadbackTexture(target, 0, 0, pixels.Data(), pixels.Size(), rhi::ResourceState::CopySrc));
    device->DestroyTexture(target);
    device->DestroyTexture(source);
    Vector<u8> red;
    for (usize i = 0; i < pixels.Size(); i += 4)
    {
        red.Push(static_cast<u8>(pixels[i]));
    }
    return red;
}

// Neighbouring pixels (down a column) that differ by more than 200.
u32 HardSteps(const Vector<u8>& red)
{
    u32 count = 0;
    for (u32 y = 0; y + 1 < kSmaaSize; ++y)
    {
        for (u32 x = 8; x + 8 < kSmaaSize; ++x)  // not the ends of the lines at the picture's sides
        {
            const i32 a = red[static_cast<usize>(y) * kSmaaSize + x];
            const i32 b = red[static_cast<usize>(y + 1) * kSmaaSize + x];
            count += Abs(a - b) > 200 ? 1u : 0u;
        }
    }
    return count;
}

}  // namespace

TEST_CASE("SMAA softens the steps of slanted lines and leaves a flat picture alone", "[rhi][gpu][antialiasing]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        if (backend != rhi::Backend::Vulkan)
        {
            continue;  // the shaders have no DXIL or Metal build yet
        }
        gpu_test::BackendValidation validation(backend);
        rhi::DevicePtr device = gpu_test::CreateTestDevice(backend);
        Vector<u8> original;
        for (u32 y = 0; y < kSmaaSize; ++y)
        {
            for (u32 x = 0; x < kSmaaSize; ++x)
            {
                original.Push(Lines(x, y));
            }
        }
        const Vector<u8> lines = Smoothed(device.Get(), &Lines);
        CHECK(HardSteps(original) > 100);
        CHECK(HardSteps(lines) * 2 <= HardSteps(original));
        const Vector<u8> flat = Smoothed(device.Get(), &Flat);
        u32 changed = 0;
        for (usize i = 0; i < flat.Size(); ++i)
        {
            changed += flat[i] != 90 ? 1u : 0u;
        }
        CHECK(changed == 0);
    }
}
