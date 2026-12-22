// The temporal filter on a real device, through the scene frame: a still scene's edges are smoothed over 16 frames, a
// camera cut gives the picture of a fresh start, two views give what each gives alone, and a reset or a change of
// method keeps the device's object counts.
#include <catch2/catch_test_macros.hpp>

#include "edge_rig.h"

using namespace vse;
using namespace vse::renderer;
using namespace gbuffer_rig;
using namespace edge_rig;

namespace
{

// Neighbours along a row or a column that differ by more than half of what the cube and the background do.
u32 Steps(const Vector<u8>& red)
{
    u8 high = 0;
    for (const u8 v : red)
    {
        high = v > high ? v : high;
    }
    const i32 limit = static_cast<i32>(high) * 7 / 10;
    u32 count = 0;
    for (u32 y = 0; y + 1 < kEdgeSize; ++y)
    {
        for (u32 x = 0; x + 1 < kEdgeSize; ++x)
        {
            const i32 a = red[static_cast<usize>(y) * kEdgeSize + x];
            count += Abs(a - red[static_cast<usize>(y) * kEdgeSize + x + 1]) > limit ? 1u : 0u;
            count += Abs(a - red[static_cast<usize>(y + 1) * kEdgeSize + x]) > limit ? 1u : 0u;
        }
    }
    return count;
}

}  // namespace

TEST_CASE("The temporal filter smooths a still scene and starts again after a cut", "[rhi][gpu][antialiasing]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        if (backend == rhi::Backend::Metal)
        {
            continue;  // the Metal libraries are not minted yet
        }
        gpu_test::BackendValidation validation(backend);
        rhi::DevicePtr device = MakeDevice(backend);
        {
            EdgeScene off;
            REQUIRE(off.Create(device.Get(), AntiAliasing::Off));
            EdgeScene taa;
            REQUIRE(taa.Create(device.Get(), AntiAliasing::Taa));
            const Vector<u8> plain = off.Draw();
            const Vector<u8> first = taa.Draw();
            Vector<u8> still;
            for (int i = 0; i < 15; ++i)
            {
                still = taa.Draw();
            }
            CHECK(Steps(plain) > 20);
            CHECK(Steps(still) * 2 <= Steps(plain));
            taa.frame.CutHistory();
            CHECK(Same(taa.Draw(), first));
        }
        {
            // Two views of one scene frame, one of them from elsewhere.
            EdgeScene both;
            REQUIRE(both.Create(device.Get(), AntiAliasing::Taa));
            EdgeScene alone;
            REQUIRE(alone.Create(device.Get(), AntiAliasing::Taa));
            const Camera near = both.camera;
            const Camera far = MakeLookAtCamera(Vec3(1, 1, 5), Vec3(0, 0, 0), Vec3(0, 1, 0));
            for (int i = 0; i < 4; ++i)
            {
                both.camera = near;
                const Vector<u8> a = both.Draw(0);
                both.camera = far;
                both.Draw(1);
                CHECK(Same(a, alone.Draw(0)));
            }
            const rhi::ResourceCounts before = device->Resources();
            both.resources.OnDeviceReleasing(0);
            REQUIRE(both.resources.OnDeviceCreated(device.Get(), 1));
            both.camera = near;
            both.Draw(0);
            both.camera = far;
            both.Draw(1);
            CHECK(device->Resources().pipelines == before.pipelines);
            CHECK(device->Resources().textures == before.textures);
        }
    }
}

TEST_CASE("The temporal filter leaves no trail behind a moving object", "[rhi][gpu][antialiasing]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        if (backend == rhi::Backend::Metal)
        {
            continue;  // the Metal libraries are not minted yet
        }
        gpu_test::BackendValidation validation(backend);
        rhi::DevicePtr device = MakeDevice(backend);
        EdgeScene taa;
        REQUIRE(taa.Create(device.Get(), AntiAliasing::Taa));
        // Far enough to the left and the right that the two places do not overlap.
        const Mat4 left = ModelMatrix(Vec3(-1.2f, 0, 0), 0.6f, 0.4f);
        const Mat4 right = ModelMatrix(Vec3(1.2f, 0, 0), 0.6f, 0.4f);
        taa.scene.SetTransform(taa.object, left);
        Vector<u8> before;
        for (int i = 0; i < 8; ++i)
        {
            before = taa.Draw();
        }
        taa.scene.SetTransform(taa.object, right);
        Vector<u8> after;
        for (int i = 0; i < 4; ++i)
        {
            after = taa.Draw();
        }
        u32 was_bright = 0;
        for (usize i = 0; i < before.Size(); ++i)
        {
            if (before[i] > 128)
            {
                ++was_bright;
                CHECK(after[i] <= 8);
            }
        }
        CHECK(was_bright > 20);
    }
}
