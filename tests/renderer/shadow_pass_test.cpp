// The depth pass of shadows on the null device: what it draws and leaves out, its pipelines, its name in the timings,
// and that a reset leaves nothing behind.
#include <catch2/catch_test_macros.hpp>

#include "rhi/null/null_device.h"
#include "shadow_rig.h"
#include "string_view.h"

using namespace vse;
using namespace vse::renderer;
using namespace shadow_rig;

namespace
{

struct NullShadow
{
    DeviceResources registry;
    rhi::NullDevicePtr device;
    MeshData cube_data;
    MeshData strip_data;
    GpuMesh cube;
    GpuMesh cube2;
    GpuMesh strip;
    ShadowRig rig;
    ShadowView views[2] = {SunOver(Vec3(0, 1, 0), 4.0f), SunOver(Vec3(0.5f, 1, 0), 4.0f)};
    ShadowTile tiles[2] = {{0, {0, 0, 128, 128}}, {1, {128, 0, 128, 128}}};

    explicit NullShadow(const rhi::NullDeviceOptions& options = rhi::NullDeviceOptions())
        : device(rhi::CreateNullDevice(options))
    {
        rig.Create(device.Get(), ShadowMapFormat(*device), &registry);
        REQUIRE(MakeCubeMesh(1.0f, &cube_data) == nullptr);
        REQUIRE(MakePlaneStripMesh(2.0f, 2.0f, 2, 2, &strip_data) == nullptr);
        REQUIRE(cube.Create(device.Get(), cube_data, "cube"));
        REQUIRE(cube2.Create(device.Get(), cube_data, "cube2"));
        REQUIRE(strip.Create(device.Get(), strip_data, "strip"));
        REQUIRE(cube.MakeRecreatable(&registry, cube_data, "cube"));
        REQUIRE(cube2.MakeRecreatable(&registry, cube_data, "cube2"));
        REQUIRE(strip.MakeRecreatable(&registry, strip_data, "strip"));
        rig.Ready({&cube, &cube2, &strip});
    }
};

Mat4 At(f32 x, f32 z)
{
    return ModelMatrix(Vec3(x, 0, z), 1.0f, 0.0f);
}

}  // namespace

TEST_CASE("Shadow maps are 16-bit where the device can draw and sample them", "[renderer][shadows]")
{
    const rhi::NullDevicePtr device = rhi::CreateNullDevice(rhi::NullDeviceOptions{});
    CHECK(ShadowMapFormat(*device) == rhi::Format::D16_UNorm);
}

TEST_CASE("Casters share shadow pipelines by what the depth of a mesh depends on", "[renderer][shadows]")
{
    NullShadow s;
    RenderScene scene(RenderSceneDesc{});
    scene.AddObject(Object(s.cube, s.rig.plain, At(0, 0)));
    scene.AddObject(Object(s.cube2, s.rig.plain, At(1, 0)));
    s.rig.Draw(scene, Of(s.views), Of(s.tiles), false);
    CHECK(s.rig.pass->Stats().tiles == 2);
    CHECK(s.rig.pass->Stats().draws == 4);
    CHECK(s.rig.pass->PipelineCount() == 1);  // two meshes of one layout; no tile needs a clear

    scene.AddObject(Object(s.strip, s.rig.plain, At(0, 1)));
    scene.AddObject(Object(s.cube, s.rig.two_sided, At(1, 1)));
    s.rig.Draw(scene, Of(s.views), Of(s.tiles), true);
    CHECK(s.rig.pass->Stats().draws == 8);
    CHECK(s.rig.pass->PipelineCount() == 4);  // the strip's, the two-sided one and the clear
    s.rig.Draw(scene, Of(s.views), Of(s.tiles), true);
    CHECK(s.rig.pass->PipelineCount() == 4);

    // Another bias makes them again and leaves none of the old ones behind.
    s.device->Quiesce();
    const usize pipelines = s.device->Resources().pipelines;
    s.rig.bias = 2;
    s.rig.Draw(scene, Of(s.views), Of(s.tiles), true);
    s.device->Quiesce();
    CHECK(s.rig.pass->PipelineCount() == 4);
    CHECK(s.device->Resources().pipelines == pipelines);
    CHECK(s.device->ErrorCount() == 0);
}

TEST_CASE("A shadow pass without tiles is only declared to clear the texture", "[renderer][shadows]")
{
    NullShadow s;
    RenderScene scene(RenderSceneDesc{});
    scene.AddObject(Object(s.cube, s.rig.plain, At(0, 0)));
    s.rig.Draw(scene, Of(s.views), vse::Span<const ShadowTile>(), false);
    CHECK(s.rig.pass->Stats().tiles == 0);
    CHECK(s.rig.pass->Stats().draws == 0);
    s.rig.Draw(scene, Of(s.views), vse::Span<const ShadowTile>(), true);
    // A view may be left out.
    s.rig.Draw(scene, Of(s.views), vse::Span<const ShadowTile>(&s.tiles[1], 1), true);
    CHECK(s.rig.pass->Stats().tiles == 1);
    CHECK(s.rig.pass->Stats().draws == 1);
    CHECK(s.device->ErrorCount() == 0);
}

TEST_CASE("A skinned caster is drawn in every tile and counted", "[renderer][shadows][skinning]")
{
    NullShadow s;
    MeshData data;
    REQUIRE(MakeCubeMesh(1.0f, &data) == nullptr);
    Vector<u8> skin;
    skin.Resize(static_cast<usize>(data.VertexCount()) * kSkinVertexBytes);
    MemSet(skin.Data(), 0, skin.Size());
    for (u32 i = 0; i < data.VertexCount(); ++i)
    {
        skin[static_cast<usize>(i) * kSkinVertexBytes + 4] = 255;  // all of the weight on joint 0
    }
    REQUIRE(data.SetSkin(skin.Data(), 1) == nullptr);
    GpuMesh skinned;
    REQUIRE(skinned.Create(s.device.Get(), data, "skinned"));
    s.rig.Ready({&skinned});
    GBufferOptions options;
    options.skinned = true;
    const MaterialId material = CreateGBufferMaterial(s.rig.sys.Get(), CreateGBufferTemplates(s.rig.sys.Get()), options,
                                                      "skinned");
    REQUIRE(material.IsValid());
    const f32 pose[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    RenderScene scene(RenderSceneDesc{});
    RenderObjectDesc od = Object(skinned, material, At(0, 0));
    od.joint_matrices = pose;
    od.joint_count = 1;
    scene.AddObject(od);
    scene.AddObject(Object(s.cube, s.rig.plain, At(1, 0)));
    s.rig.Draw(scene, Of(s.views), Of(s.tiles), false);
    CHECK(s.rig.casters->Stats().casters == 2);
    CHECK(s.rig.pass->Stats().draws == 4);
    CHECK(s.rig.pass->Stats().skinned == 2);  // once a tile
    CHECK(s.rig.pass->Stats().refused == 0);
    CHECK(s.device->ErrorCount() == 0);
}

TEST_CASE("Casters with holes share their pipelines, and one without a uv is refused", "[renderer][shadows]")
{
    NullShadow s;
    const GBufferTemplates templates = CreateGBufferTemplates(s.rig.sys.Get());
    GBufferOptions options;
    options.alpha_test = true;
    const MaterialId first = CreateGBufferMaterial(s.rig.sys.Get(), templates, options, "first");
    const MaterialId second = CreateGBufferMaterial(s.rig.sys.Get(), templates, options, "second");
    options.normal_map = true;  // another variant, with a fragment shader of its own
    const MaterialId third = CreateGBufferMaterial(s.rig.sys.Get(), templates, options, "third");
    REQUIRE(third.IsValid());
    CHECK(s.rig.sys->ShadowShadersOf(first).CutOut());
    CHECK(s.rig.sys->ShadowShadersOf(first).fragment == s.rig.sys->ShadowShadersOf(second).fragment);
    CHECK(s.rig.sys->ShadowShadersOf(third).CutOut());
    options.alpha_test = false;  // options are matched by name, not by place
    CHECK_FALSE(
        s.rig.sys->ShadowShadersOf(CreateGBufferMaterial(s.rig.sys.Get(), templates, options, "bumps")).CutOut());
    CHECK_FALSE(s.rig.sys->ShadowShadersOf(s.rig.plain).CutOut());
    CHECK_FALSE(s.rig.sys->ShadowShadersOf(s.rig.two_sided).CutOut());  // its template has no shadow modules

    RenderScene scene(RenderSceneDesc{});
    scene.AddObject(Object(s.cube, first, At(0, 0)));
    scene.AddObject(Object(s.cube, second, At(1, 0)));
    scene.AddObject(Object(s.cube, s.rig.plain, At(0, 1)));
    s.rig.Draw(scene, Of(s.views), Of(s.tiles), false);
    CHECK(s.rig.pass->Stats().draws == 6);
    CHECK(s.rig.pass->Stats().cut_out == 4);
    CHECK(s.rig.pass->PipelineCount() == 2);

    // Positions only: its shadow is drawn while the material is opaque; the holes need a uv.
    MeshGeometry geometry = s.cube_data.CopyGeometry();
    REQUIRE(geometry.layout.attributes[0].location == 0);
    geometry.layout.attribute_count = 1;
    REQUIRE(geometry.Validate() == nullptr);
    GpuMesh bare;
    REQUIRE(bare.CreateFromGeometry(s.device.Get(), geometry, nullptr, "bare"));
    s.rig.Ready({&bare});
    RenderScene bare_scene(RenderSceneDesc{});
    bare_scene.AddObject(Object(bare, s.rig.plain, At(0, 0)));
    bare_scene.AddObject(Object(bare, first, At(1, 0)));
    s.rig.Draw(bare_scene, Of(s.views), Of(s.tiles), false);
    CHECK(s.rig.pass->Stats().draws == 2);
    CHECK(s.rig.pass->Stats().cut_out == 0);
    CHECK(s.rig.pass->Stats().refused == 2);

    // As many bytes a vertex, and the position elsewhere: a pipeline of its own.
    const u32 made = s.rig.pass->PipelineCount();
    geometry.layout.attributes[0].offset += 4;
    REQUIRE(geometry.Validate() == nullptr);
    GpuMesh moved;
    REQUIRE(moved.CreateFromGeometry(s.device.Get(), geometry, nullptr, "moved"));
    s.rig.Ready({&moved});
    bare_scene.AddObject(Object(moved, s.rig.plain, At(0, 1)));
    s.rig.Draw(bare_scene, Of(s.views), Of(s.tiles), false);
    CHECK(s.rig.pass->PipelineCount() == made + 1);
    CHECK(s.device->ErrorCount() == 0);
}

TEST_CASE("The sun's shadows are drawn on a device without depth clamp", "[renderer][shadows]")
{
    rhi::NullDeviceOptions options;
    options.caps.depth_clamp = false;
    NullShadow s(options);
    RenderScene scene(RenderSceneDesc{});
    scene.AddObject(Object(s.cube, s.rig.plain, At(0, 0)));
    s.rig.Draw(scene, Of(s.views), Of(s.tiles), false);
    CHECK(s.rig.pass->Stats().draws == 2);
    CHECK(s.rig.pass->Stats().refused == 0);
    CHECK(s.device->ErrorCount() == 0);
}

TEST_CASE("Without a bind group for the records the shadow pass draws nothing and goes on", "[renderer][shadows]")
{
    NullShadow s;
    RenderScene scene(RenderSceneDesc{});
    scene.AddObject(Object(s.cube, s.rig.plain, At(0, 0)));
    s.device->BeginFrame();
    s.rig.sys->BeginFrame(0);
    s.rig.sys->FlushMaterials();
    s.rig.frame->BeginFrame(0);
    s.rig.casters->Gather(scene, Of(s.views), nullptr);
    // A buffer that is gone, as after a failed allocation: the device refuses the group.
    const BufferRegion region = s.rig.frame->ObjectRegion();
    s.device->UnmapBuffer(region.buffer);
    s.device->DestroyBuffer(region.buffer);
    s.device->EndFrame();
    s.device->Quiesce();
    ArenaAllocator arena(1u << 20);
    RenderGraph graph(&arena, RenderGraphDesc{});
    ShadowTarget target;
    target.depth = graph.ImportTexture("map", s.rig.map, rhi::ResourceState::Undefined, rhi::ResourceState::ShaderRead,
                                       false);
    target.format = s.rig.format;
    target.width = kMapW;
    target.height = kMapH;
    s.rig.pass->AddToGraph(&graph, target, scene, *s.rig.casters, nullptr, Of(s.views), Of(s.tiles));
    CHECK(s.rig.pass->Stats().tiles == 2);
    CHECK(s.rig.pass->Stats().draws == 0);
    CHECK(s.rig.pass->Stats().refused == 2);
}

TEST_CASE("The shadow pass is timed under its own name", "[renderer][shadows][query]")
{
    NullShadow s;
    RenderScene scene(RenderSceneDesc{});
    scene.AddObject(Object(s.cube, s.rig.plain, At(0, 0)));
    for (u32 i = 0; i < 6; ++i)  // a slot is read when its turn comes again
    {
        s.rig.Draw(scene, Of(s.views), Of(s.tiles), false);
    }
    REQUIRE(s.rig.timer->Latest().Size() == 1);
    CHECK(StringView(s.rig.timer->Latest()[0].name) == StringView("shadows"));
    CHECK(s.device->ErrorCount() == 0);
}

TEST_CASE("A device reset makes the shadow pass again and leaks nothing", "[renderer][shadows][reset]")
{
    NullShadow s;
    RenderScene scene(RenderSceneDesc{});
    scene.AddObject(Object(s.cube, s.rig.plain, At(0, 0)));
    scene.AddObject(Object(s.strip, s.rig.plain, At(0, 1)));
    for (u32 i = 0; i < 4; ++i)
    {
        s.rig.Draw(scene, Of(s.views), Of(s.tiles), true);
    }
    s.device->Quiesce();
    const rhi::ResourceCounts before = s.device->Resources();
    s.rig.DropMap();
    s.registry.OnDeviceReleasing(0);
    CHECK_FALSE(s.rig.pass->Live());
    CHECK_FALSE(s.rig.pass->Valid());
    CHECK(s.rig.pass->PipelineCount() == 0);
    s.device->Quiesce();
    CHECK(s.device->Resources().pipelines == 0);
    CHECK(s.device->Resources().shaders == 0);
    REQUIRE(s.registry.OnDeviceCreated(s.device.Get(), 1));
    s.rig.MakeMap();
    s.rig.Ready({&s.cube, &s.cube2, &s.strip});
    for (u32 i = 0; i < 4; ++i)
    {
        s.rig.Draw(scene, Of(s.views), Of(s.tiles), true);
    }
    CHECK(s.rig.pass->Stats().draws == 4);
    s.device->Quiesce();
    const rhi::ResourceCounts after = s.device->Resources();
    CHECK(after.pipelines == before.pipelines);
    CHECK(after.shaders == before.shaders);
    CHECK(after.bind_groups == before.bind_groups);
    CHECK(after.buffers == before.buffers);
    CHECK(s.device->ErrorCount() == 0);
}
