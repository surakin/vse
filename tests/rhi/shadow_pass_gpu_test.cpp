// The depth pass of shadows on a real device: the depths in a tile are the ones the CPU computes, for every kind of
// rigid mesh, nothing is written outside a tile, and it all survives a device reset.
#include <catch2/catch_test_macros.hpp>

#include "backend_fixture.h"
#include "lang/utility.h"
#include "rhi/device_host.h"
#include "shadow_rig.h"

using namespace vse;
using namespace vse::renderer;
using namespace shadow_rig;

namespace
{

const rhi::ScissorRect kLeft{8, 16, 96, 96};
const rhi::ScissorRect kRight{136, 4, 112, 112};

// Meshes of every kind the pass draws, and the triangle lists the reference uses for them.
struct Meshes
{
    MeshData cube, tinted, floor, strip;
    GpuMesh gpu_cube, gpu_tinted, gpu_strip;

    void Create(rhi::Device* device, DeviceResources* resources)
    {
        const u8 red[4] = {255, 0, 0, 255};
        REQUIRE(MakeCubeMesh(1.0f, &cube) == nullptr);
        REQUIRE(MakeUniformColoredMesh(cube, red, &tinted) == nullptr);
        REQUIRE(MakePlaneMesh(6.0f, 6.0f, 3, 3, &floor) == nullptr);
        REQUIRE(MakePlaneStripMesh(6.0f, 6.0f, 3, 3, &strip) == nullptr);
        REQUIRE(strip.HasPrimitiveRestart());
        REQUIRE(gpu_cube.Create(device, cube, "cube"));
        REQUIRE(gpu_tinted.Create(device, tinted, "tinted"));
        REQUIRE(gpu_strip.Create(device, strip, "strip"));
        REQUIRE(gpu_cube.MakeRecreatable(resources, cube, "cube"));
        REQUIRE(gpu_tinted.MakeRecreatable(resources, tinted, "tinted"));
        REQUIRE(gpu_strip.MakeRecreatable(resources, strip, "strip"));
    }
};

// One object of each kind over a floor of strips, for the pass and for the reference.
void Fill(RenderScene* scene, const ShadowRig& rig, const Meshes& m, Vector<Shape>* shapes)
{
    const Mat4 box = ModelMatrix(Vec3(-1.5f, 0.8f, 0.4f), 1.0f, 0.5f);
    const Mat4 tint = ModelMatrix(Vec3(1.2f, 1.0f, -0.8f), 0.7f, 1.1f);
    const Mat4 part = ModelMatrix(Vec3(0.3f, 1.4f, 1.5f), 1.0f, 0.2f);
    const Mat4 ground = ModelMatrix(Vec3(0, -0.5f, 0), 1.0f, 0.0f);
    scene->AddObject(Object(m.gpu_cube, rig.plain, box));
    scene->AddObject(Object(m.gpu_tinted, rig.colored, tint));
    scene->AddObject(Object(m.gpu_strip, rig.plain, ground));
    // Two of the cube's faces, both sides of them.
    RenderObjectDesc range = Object(m.gpu_cube, rig.two_sided, part);
    range.first_index = 12;
    range.index_count = 12;
    scene->AddObject(range);
    shapes->Push(Shape{&m.cube, box});
    shapes->Push(Shape{&m.tinted, tint});
    shapes->Push(Shape{&m.floor, ground});
    shapes->Push(Shape{&m.cube, part, 12, 12});
}

void CheckTile(const Vector<f32>& map, const Vector<Shape>& shapes, const ShadowView& view,
               const rhi::ScissorRect& tile)
{
    const Difference d = Compare(map, vse::Span<const Shape>(shapes.Data(), shapes.Size()), view, tile);
    INFO("compared " << d.compared << " covered " << d.covered << " skipped " << d.skipped << " wrong " << d.wrong
                     << " worst " << d.worst);
    CHECK(d.wrong == 0);
    CHECK(d.covered > 500);
    CHECK(d.skipped * 20 < d.compared);
}

bool Inside(const rhi::ScissorRect& r, u32 x, u32 y)
{
    return static_cast<i32>(x) >= r.x && static_cast<i32>(y) >= r.y && x < static_cast<u32>(r.x) + r.width &&
           y < static_cast<u32>(r.y) + r.height;
}

// The sun, and a lamp above to one side, which sees in perspective.
void Views(ShadowView (*out)[2])
{
    (*out)[0] = SunOver(Vec3(0.4f, 1.0f, 0.3f), 4.0f);
    Light lamp;
    lamp.type = LightType::Spot;
    lamp.position = Vec3(1.0f, 7.0f, 2.0f);
    lamp.direction = Vec3(1.0f, 7.0f, 2.0f).Normalized();
    lamp.radius = 12.0f;
    lamp.outer_cone = 0.5f;
    (*out)[1] = SpotShadowView(lamp, 112, 2);
}

}  // namespace

TEST_CASE("A shadow tile holds the depths of every kind of rigid mesh, also after a device reset",
          "[rhi][gpu][shadows]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        gpu_test::BackendValidation validation(backend);
        for (const rhi::Format format : {rhi::Format::D16_UNorm, rhi::Format::D32_Float})
        {
            INFO(rhi::FormatInfo(format).name);
            {
                rhi::DevicePtr probe = gpu_test::CreateTestDevice(backend);  // skips without a device
                if (!HasShadowShaders(probe->Caps().shader_format))
                {
                    SKIP("the shadow shaders are not minted for this backend");
                }
                REQUIRE(probe->FormatSupport(format, rhi::TextureUsage::DepthAttachment | rhi::TextureUsage::Sampled));
                CHECK(ShadowMapFormat(*probe) == rhi::Format::D16_UNorm);
            }
            DeviceResources registry;
            rhi::DeviceHost host;
            rhi::DeviceCreateInfo info;
            info.backend = backend;
            info.validation = rhi::ValidationSetting::On;
            info.sync_validation = true;
            info.pipeline_cache = false;
            host.AddObserver(&registry, 0);
            REQUIRE(host.Create(info, rhi::SwapchainDesc{}));
            {
                ShadowRig rig;
                rig.Create(host.GetDevice(), format, &registry);
                Meshes meshes;
                meshes.Create(host.GetDevice(), &registry);
                rig.Ready({&meshes.gpu_cube, &meshes.gpu_tinted, &meshes.gpu_strip});
                RenderScene scene(RenderSceneDesc{});
                Vector<Shape> shapes;
                Fill(&scene, rig, meshes, &shapes);
                ShadowView views[2];
                Views(&views);
                const ShadowTile tiles[] = {{0, kLeft}, {1, kRight}};

                Vector<f32> first;
                rhi::ResourceCounts counts;
                for (u32 round = 0; round < 2; ++round)
                {
                    INFO("round " << round);
                    for (u32 i = 0; i < 4; ++i)  // the frame's regions have all been used
                    {
                        rig.Draw(scene, Of(views), Of(tiles), false);
                    }
                    CHECK(rig.pass->Stats().tiles == 2);
                    CHECK(rig.pass->Stats().draws == 8);
                    CHECK(rig.pass->Stats().refused == 0);
                    Vector<f32> map = rig.Read();
                    CheckTile(map, shapes, views[0], kLeft);
                    CheckTile(map, shapes, views[1], kRight);
                    u32 outside = 0;
                    for (u32 y = 0; y < kMapH; ++y)
                    {
                        for (u32 x = 0; x < kMapW; ++x)
                        {
                            const bool in = Inside(kLeft, x, y) || Inside(kRight, x, y);
                            outside += !in && map[static_cast<usize>(y) * kMapW + x] != 1.0f ? 1u : 0u;
                        }
                    }
                    CHECK(outside == 0);
                    host.GetDevice()->Quiesce();
                    if (round == 0)
                    {
                        first = Move(map);
                        counts = host.GetDevice()->Resources();
                        rig.DropMap();
                        REQUIRE(host.Recreate(info, rhi::SwapchainDesc{}));
                        rig.device = host.GetDevice();
                        rig.MakeMap();
                        rig.Ready({&meshes.gpu_cube, &meshes.gpu_tinted, &meshes.gpu_strip});
                    }
                    else
                    {
                        CHECK(MemCompare(map.Data(), first.Data(), map.Size() * sizeof(f32)) == 0);
                        const rhi::ResourceCounts now = host.GetDevice()->Resources();
                        CHECK(now.shaders == counts.shaders);
                        CHECK(now.pipelines == counts.pipelines);
                        CHECK(now.bind_groups == counts.bind_groups);
                        CHECK(now.bind_group_layouts == counts.bind_group_layouts);
                        CHECK(now.buffers == counts.buffers);
                        CHECK(now.textures == counts.textures);
                    }
                }
            }
            host.Destroy();
            CHECK(host.LeakedObjects() == 0);
        }
    }
}

TEST_CASE("Drawing a shadow tile again clears it and leaves the rest of the texture alone", "[rhi][gpu][shadows]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        gpu_test::BackendValidation validation(backend);
        rhi::DevicePtr device = gpu_test::CreateTestDevice(backend);
        if (!HasShadowShaders(device->Caps().shader_format))
        {
            SKIP("the shadow shaders are not minted for this backend");
        }
        ShadowRig rig;
        rig.Create(device.Get(), rhi::Format::D16_UNorm);
        Meshes meshes;
        meshes.Create(device.Get(), nullptr);
        rig.Ready({&meshes.gpu_cube, &meshes.gpu_tinted, &meshes.gpu_strip});
        RenderScene full(RenderSceneDesc{});
        Vector<Shape> shapes;
        Fill(&full, rig, meshes, &shapes);
        // A floor under everything, so that no texel is left at 1.
        full.AddObject(Object(meshes.gpu_strip, rig.plain, ModelMatrix(Vec3(0, -2.0f, 0), 10.0f, 0.0f)));
        ShadowView views[2];
        Views(&views);
        views[0] = SunOver(Vec3(0, 1, 0), 4.0f);  // straight down: all of the floor is within the picture's depth
        const ShadowTile whole[] = {{0, {0, 0, kMapW, kMapH}}};
        rig.Draw(full, Of(views), Of(whole), false);
        const Vector<f32> before = rig.Read();
        for (const f32 depth : before)
        {
            REQUIRE(depth < 1.0f);
        }

        // One box now: what the tile held before must be gone, and nearer than nothing else.
        RenderScene one(RenderSceneDesc{});
        const Mat4 at = ModelMatrix(Vec3(0, 0, 0), 2.0f, 0.3f);
        one.AddObject(Object(meshes.gpu_cube, rig.plain, at));
        Vector<Shape> box;
        box.Push(Shape{&meshes.cube, at});
        const ShadowTile left[] = {{0, kLeft}};
        rig.Draw(one, Of(views), Of(left), true);
        const Vector<f32> after = rig.Read();
        CheckTile(after, box, views[0], kLeft);
        u32 changed = 0;
        for (u32 y = 0; y < kMapH; ++y)
        {
            for (u32 x = 0; x < kMapW; ++x)
            {
                const usize i = static_cast<usize>(y) * kMapW + x;
                changed += !Inside(kLeft, x, y) && after[i] != before[i] ? 1u : 0u;
            }
        }
        CHECK(changed == 0);

        // A tile without casters is cleared too.
        const RenderScene nothing(RenderSceneDesc{});
        const ShadowTile right[] = {{1, kRight}};
        rig.Draw(nothing, Of(views), Of(right), true);
        const Vector<f32> last = rig.Read();
        u32 dirty = 0;
        for (u32 y = 0; y < kMapH; ++y)
        {
            for (u32 x = 0; x < kMapW; ++x)
            {
                const usize i = static_cast<usize>(y) * kMapW + x;
                dirty += last[i] != (Inside(kRight, x, y) ? 1.0f : after[i]) ? 1u : 0u;
            }
        }
        CHECK(dirty == 0);
    }
}

TEST_CASE("The sun's tile keeps casters above it, culls back faces and moves by the bias", "[rhi][gpu][shadows]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        gpu_test::BackendValidation validation(backend);
        rhi::DevicePtr device = gpu_test::CreateTestDevice(backend);
        if (!HasShadowShaders(device->Caps().shader_format))
        {
            SKIP("the shadow shaders are not minted for this backend");
        }
        ShadowRig rig;
        rig.Create(device.Get(), rhi::Format::D16_UNorm);
        Meshes meshes;
        meshes.Create(device.Get(), nullptr);
        rig.Ready({&meshes.gpu_cube, &meshes.gpu_tinted, &meshes.gpu_strip});
        const ShadowView views[] = {SunOver(Vec3(0, 1, 0), 4.0f)};
        const ShadowTile tiles[] = {{0, {0, 0, 128, 128}}};
        const usize middle = static_cast<usize>(64) * kMapW + 64;
        const auto draw = [&](MaterialId material, const Mat4& transform)
        {
            RenderScene scene(RenderSceneDesc{});
            scene.AddObject(Object(meshes.gpu_strip, material, transform));
            rig.Draw(scene, Of(views), Of(tiles), false);
            return rig.Read()[middle];
        };
        const Mat4 level = ModelMatrix(Vec3(0, 0, 0), 1.0f, 0.0f);
        const f32 plain = draw(rig.plain, level);
        CHECK(plain > 0.0f);
        CHECK(plain < 1.0f);

        // 100 m above the picture: on its near side.
        if (device->Caps().depth_clamp)
        {
            CHECK(draw(rig.plain, ModelMatrix(Vec3(0, 100, 0), 1.0f, 0.0f)) == 0.0f);
        }

        // Upside down (a half turn about x), only the two-sided material casts.
        Mat4 turned = Mat4::Identity();
        turned.col[1].y = -1.0f;
        turned.col[2].z = -1.0f;
        CHECK(draw(rig.plain, turned) == 1.0f);
        CHECK(Abs(draw(rig.two_sided, turned) - plain) < 1.5f / 65535.0f);

        // The constant bias counts in steps of the format, which a driver may take twice as large; the slope one does
        // nothing to a level floor.
        rig.bias = 20;
        const f32 biased = draw(rig.plain, level);
        const f32 steps = (biased - plain) * 65535.0f;
        CHECK(steps > 18.5f);
        CHECK(steps < 41.5f);
        rig.slope = 3.0f;
        CHECK(draw(rig.plain, level) == biased);
        rig.bias = 0;
        rig.slope = 0.0f;

        // Two tiles drawn with one pipeline each have their own view.
        const ShadowView pair[] = {SunOver(Vec3(0.4f, 1, 0.3f), 4.0f), SunOver(Vec3(-0.5f, 1, 0.1f), 2.0f)};
        const ShadowTile both[] = {{0, kLeft}, {1, kRight}};
        const Mat4 at = ModelMatrix(Vec3(0.2f, 0, 0.1f), 2.0f, 0.4f);
        RenderScene one(RenderSceneDesc{});
        one.AddObject(Object(meshes.gpu_cube, rig.plain, at));
        Vector<Shape> box;
        box.Push(Shape{&meshes.cube, at});
        rig.Draw(one, Of(pair), Of(both), false);
        const Vector<f32> map = rig.Read();
        CheckTile(map, box, pair[0], kLeft);
        CheckTile(map, box, pair[1], kRight);

        // Two tiles that see different meshes, the second one's sorting before the first one's: each keeps its own.
        const auto over = [](f32 x)
        {
            SunViewDesc d;
            d.to_light = Vec3(0, 1, 0);
            d.sphere.center = Vec3(x, 0, 0);
            d.sphere.radius = 2.0f;
            d.tile_size = 128;
            return SunShadowView(d);
        };
        const ShadowView apart[] = {over(-10.0f), over(10.0f)};
        const Mat4 west = ModelMatrix(Vec3(-10.0f, 0, 0), 1.5f, 0.4f);
        const Mat4 east = ModelMatrix(Vec3(10.0f, 0, 0), 1.5f, 0.4f);
        RenderScene two(RenderSceneDesc{});
        two.AddObject(Object(meshes.gpu_tinted, rig.colored, west));
        two.AddObject(Object(meshes.gpu_cube, rig.plain, east));
        Vector<Shape> in_west;
        in_west.Push(Shape{&meshes.tinted, west});
        Vector<Shape> in_east;
        in_east.Push(Shape{&meshes.cube, east});
        rig.Draw(two, Of(apart), Of(both), false);
        CHECK(rig.pass->Stats().draws == 2);
        const Vector<f32> split = rig.Read();
        CheckTile(split, in_west, apart[0], kLeft);
        CheckTile(split, in_east, apart[1], kRight);
    }
}
