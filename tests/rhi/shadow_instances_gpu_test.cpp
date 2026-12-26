// The shadows of instanced sets, trees and terrain on a real device: the map seen from a light holds the depths the
// G-buffer draws from the same place, instances cast the shadows the same boxes cast as plain objects, a ridge shadows
// the ground behind it, flat ground does not shadow itself, and the picture does not depend on the thread count.
#include <catch2/catch_test_macros.hpp>

#include "asset/gpu_loaders.h"
#include "asset/height_map.h"
#include "containers/shared_bytes.h"
#include "jobs/scheduler.h"
#include "lang/scalar.h"
#include "renderer/instance_set.h"
#include "renderer/instance_tree.h"
#include "renderer/shadow_casters.h"
#include "renderer/shadow_pass.h"
#include "renderer/shadows.h"
#include "renderer/terrain_pass.h"
#include "sun_rig.h"

using namespace vse;
using namespace vse::renderer;
using namespace gbuffer_rig;
using namespace sun_rig;

namespace shadow_instances
{

// A square height map of `n` samples a side whose sample value is `f(x, z)`.
TerrainSourcePtr MakeSource(rhi::Device* device, u32 n, f32 cell_size, f32 range_max, u32 (*f)(u32, u32))
{
    Vector<byte> samples;
    samples.Resize(static_cast<usize>(n) * n * 2);
    for (u32 z = 0; z < n; ++z)
    {
        for (u32 x = 0; x < n; ++x)
        {
            const u32 s = f(x, z);
            samples[(static_cast<usize>(z) * n + x) * 2] = static_cast<byte>(s & 0xFF);
            samples[(static_cast<usize>(z) * n + x) * 2 + 1] = static_cast<byte>(s >> 8);
        }
    }
    asset::TypeRegistry types;
    asset::HeightMapHeader header;
    header.width = n;
    header.height = n;
    header.range_min = 0.0f;
    header.range_max = range_max;
    header.cell_size = cell_size;
    Vector<byte> blob;
    asset::HeightMapView view;
    REQUIRE(asset::BuildHeightMapBlob(types, asset::ResourceId::FromValue(9), header,
                                      ByteSpan(samples.Data(), samples.Size()), &blob)
                .Ok());
    REQUIRE(view.Open(CopyShared(blob), types).Ok());
    TerrainSourcePtr source = MakeShared<TerrainSource>();
    TerrainTilesDesc desc;
    view.MakeTilesDesc(&desc);
    REQUIRE(source->tiles.Build(desc));
    REQUIRE(asset::MakeHeightTexture(device, view, nullptr, &source->height));
    source->samples_x = source->samples_z = n;
    source->cell_size = cell_size;
    source->range_max = range_max;
    return source;
}

u32 Rough(u32 x, u32 z)
{
    u32 v = x * 73856093u ^ z * 19349663u;
    v ^= v >> 13;
    v *= 0x5bd1e995u;
    v ^= v >> 15;
    return (v & 0x3fffu) + ((x / 16 + z / 16) % 3) * 9000u;
}

u32 Flat(u32, u32)
{
    return 0;
}

struct Depths
{
    Vector<f32> drawn;  // the G-buffer's depth from the light
    Vector<f32> map;    // the shadow map from the same place
    ShadowCasterStats casters;
    ShadowPassStats pass;
};

// One frame: the G-buffer (with a terrain, if any) seen through `eye`, and the shadow map seen through `light`.
Depths Both(Rig* rig, ShadowPass* pass, ShadowCasters* casters, TerrainPass* terrain, const TerrainSource* ground,
            const RenderScene& scene, const Camera& light, const Camera& eye)
{
    rhi::Device* device = rig->device;
    rhi::TextureDesc td;
    td.width = kW;
    td.height = kH;
    td.format = rhi::Format::D32_Float;
    td.usage = rhi::TextureUsage::DepthAttachment | rhi::TextureUsage::Sampled | rhi::TextureUsage::CopySrc;
    const rhi::TextureHandle map = device->CreateTexture(td);
    REQUIRE(map.IsValid());
    rhi::BufferDesc bd;
    bd.size = kW * kH * sizeof(f32);
    bd.location = rhi::MemoryLocation::GpuOnly;
    bd.usage = rhi::BufferUsage::CopyDst | rhi::BufferUsage::CopySrc;
    const rhi::BufferHandle drawn = device->CreateBuffer(bd);
    REQUIRE(drawn.IsValid());
    ShadowView view;
    view.view_projection = light.ViewProjection();
    view.frustum = Frustum::FromViewProjection(view.view_projection);
    view.texel_size = 0.1f;
    const u64 f = rig->frame_index++;
    device->BeginFrame();
    rig->sys->BeginFrame(f);
    rig->sys->FlushMaterials();
    rig->frame->BeginFrame(f);
    rig->pool->BeginFrame(f);
    rig->frame->WriteFrameData(MakeFrameData(eye, kW, kH, 0, 0, f));
    GBufferPass gbuffer(device, rig->sys, rig->frame);
    gbuffer.SetExtraTargetUsage(rhi::TextureUsage::CopySrc);
    gbuffer.SetViewPosition(eye.position);
    REQUIRE(gbuffer.Prepare(scene, Frustum::FromViewProjection(eye.ViewProjection())));
    casters->Gather(scene, vse::Span<const ShadowView>(&view, 1), &gbuffer);
    if (ground != nullptr)
    {
        TerrainDraw draw;
        draw.height = ground->height;
        draw.samples_x = ground->samples_x;
        draw.samples_z = ground->samples_z;
        draw.cell_size = ground->cell_size;
        draw.range_min = ground->range_min;
        draw.range_max = ground->range_max;
        draw.select.first_range = 3.0f * static_cast<f32>(kTerrainTileCells) * ground->cell_size;
        draw.select.morph_fraction = TerrainMaxMorphFraction(draw.select.first_range, ground->cell_size);
        Vector<TerrainTile> tiles;
        const Frustum frustum = Frustum::FromViewProjection(eye.ViewProjection());
        ground->tiles.Select(eye.position, &frustum, draw.select, &tiles);
        const vse::Span<const TerrainTile> span(tiles.Data(), tiles.Size());
        terrain->Prepare(draw, span, f);
        REQUIRE(terrain->AddShadow(0, draw, span, eye.position));
    }
    rig->frame->Flush();
    ArenaAllocator arena(1u << 20);
    {
        RenderGraph graph(&arena, RenderGraphDesc{});
        Rig::CopyJob job;
        job.targets = gbuffer.AddToGraph(&graph, kW, kH);
        if (ground != nullptr)
        {
            REQUIRE(terrain->AddToGraph(&graph, job.targets));
        }
        ShadowTarget target;
        target.depth = graph.ImportTexture("map", map, rhi::ResourceState::Undefined, rhi::ResourceState::ShaderRead,
                                           false);
        target.format = td.format;
        target.width = kW;
        target.height = kH;
        const ShadowTile tile{0, rhi::ScissorRect{0, 0, kW, kH}};
        pass->AddToGraph(&graph, target, scene, *casters, &gbuffer, vse::Span<const ShadowView>(&view, 1),
                         vse::Span<const ShadowTile>(&tile, 1), ground != nullptr ? terrain : nullptr);
        struct Copy
        {
            GraphResource texture;
            GraphResource buffer;
        } copy_job{job.targets.depth, graph.ImportBuffer("drawn", drawn, rhi::ResourceState::Undefined,
                                                         rhi::ResourceState::CopySrc, false)};
        PassBuilder copy = graph.AddPass(
            "readback",
            [](const PassExecuteContext& ctx, void* user)
            {
                const Copy* c = static_cast<const Copy*>(user);
                ctx.list->CopyTextureToBuffer(ctx.graph->ResolvedTexture(c->texture),
                                              ctx.graph->ImportedBuffer(c->buffer), rhi::BufferTextureCopy{});
            },
            &copy_job, PassFlags::SideEffects);
        copy.Read(copy_job.texture, GraphUsage::CopySrc).Write(copy_job.buffer, GraphUsage::CopyDst);
        rhi::CommandList* list = device->CreateCommandList();
        list->Begin();
        REQUIRE(graph.Execute(rig->pool, list));
        list->End();
        rhi::CommandList* lists[] = {list};
        REQUIRE(device->Submit(lists, 1) != 0);
    }
    rig->pool->EndFrame();
    device->EndFrame();
    device->WaitIdle();
    Depths out;
    out.casters = casters->Stats();
    out.pass = pass->Stats();
    out.drawn.Resize(static_cast<usize>(kW) * kH);
    out.map.Resize(static_cast<usize>(kW) * kH);
    REQUIRE(device->ReadbackBuffer(drawn, 0, reinterpret_cast<byte*>(out.drawn.Data()), bd.size));
    REQUIRE(device->ReadbackTexture(map, 0, 0, reinterpret_cast<byte*>(out.map.Data()), bd.size,
                                    rhi::ResourceState::ShaderRead));
    device->DestroyTexture(map);
    device->DestroyBuffer(drawn);
    return out;
}

void CheckSameDepths(const Depths& d, f32 tolerance)
{
    u32 wrong = 0;
    u32 covered = 0;
    for (usize i = 0; i < d.map.Size(); ++i)
    {
        wrong += Abs(d.map[i] - d.drawn[i]) > tolerance ? 1u : 0u;
        covered += d.drawn[i] < 1.0f ? 1u : 0u;
    }
    INFO("covered " << covered << " wrong " << wrong);
    CHECK(wrong == 0);
    CHECK(covered > 100);
}

Camera AboveLight()
{
    Camera light = MakeLookAtCamera(Vec3(1.5f, 7.0f, 2.0f), Vec3(0, 0.3f, 0), Vec3(0, 0, -1));
    light.aspect = 1.0f;
    light.near_plane = 1.0f;
    light.far_plane = 20.0f;
    return light;
}

Camera LookingAway(const Camera& light)
{
    Camera away = light;
    away.SetLookAt(light.position, light.position * 2.0f, Vec3(0, 0, -1));
    return away;
}

InstanceSetPtr Ring()
{
    InstanceSetDesc desc;
    desc.has_data = true;
    InstanceSetPtr set = InstanceSet::Create(desc);
    REQUIRE(set.Get() != nullptr);
    for (u32 i = 0; i < 9; ++i)
    {
        InstanceTransform t;
        t.position = Vec3d(static_cast<f64>(i % 3) * 1.4 - 1.4, static_cast<f64>(i) * 0.15,
                           static_cast<f64>(i / 3) * 1.4 - 1.4);
        const f32 a = static_cast<f32>(i) * 0.6f;
        t.rotation = Quaternion(0.0f, Sin(a * 0.5f), 0.0f, Cos(a * 0.5f));
        const f32 s = 0.6f + 0.05f * static_cast<f32>(i);
        t.scale = Vec3(s, s, s * 0.7f);
        InstanceExtra extra;
        extra.tint = Vec4(1, 1, 1, i % 2 == 0 ? 1.0f : 0.3f);  // every other one is below the cutoff
        REQUIRE(set->Add(t, &extra, nullptr) == InstanceStatus::Ok);
    }
    return set;
}

InstanceTreePtr Cluster(const GpuMesh& mesh)
{
    TreeMeshInfo info;
    info.bounds = mesh.GetBounds().box;
    InstanceTreeBuilder builder(vse::Span<const TreeMeshInfo>(&info, 1));
    TreeNodeDesc root_desc;
    root_desc.mesh = 0;
    TreeNodeId root;
    REQUIRE(builder.AddRoot(root_desc, &root) == TreeStatus::Ok);
    for (u32 i = 0; i < 6; ++i)
    {
        TreeNodeDesc child;
        child.mesh = 0;
        const f32 a = static_cast<f32>(i) * 1.05f;
        child.position = Vec3d(Cos(a) * 1.5f, 0.4 + 0.1 * static_cast<f64>(i), Sin(a) * 1.5f);
        child.rotation = Quaternion(0.0f, Sin(a * 0.5f), 0.0f, Cos(a * 0.5f));
        child.scale = Vec3(0.5f, 0.5f, 0.5f);
        REQUIRE(builder.AddChild(root, child, nullptr) == TreeStatus::Ok);
    }
    InstanceTreePtr tree = builder.Finish(nullptr);
    REQUIRE(tree.Get() != nullptr);
    return tree;
}

bool HasShadows(const rhi::Device& device)
{
    return HasShadowShaders(device.Caps().shader_format);
}

TEST_CASE("The shadow map holds what the G-buffer draws of instanced sets and trees", "[rhi][gpu][shadows]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        gpu_test::BackendValidation validation(backend);
        rhi::DevicePtr device = MakeDevice(backend);
        if (!HasShadows(*device))
        {
            continue;
        }
        {
            Rig rig;
            REQUIRE(rig.Create(device.Get()));
            REQUIRE(rig.templates.instanced.IsValid());
            ShadowCasters casters(rig.sys, rig.frame);
            ShadowPass pass(device.Get(), rig.sys, rig.frame);
            REQUIRE(pass.Valid());
            MeshData data;
            REQUIRE(MakePlaneMesh(1.2f, 1.2f, 2, 2, &data) == nullptr);
            GpuMesh mesh;
            REQUIRE(mesh.Create(device.Get(), data, "quad"));
            rig.Prepare(&mesh);
            GBufferOptions options;
            options.instanced = true;
            const MaterialId solid = CreateGBufferMaterial(rig.sys, rig.templates, options, "instanced");
            options.alpha_test = true;
            const MaterialId holes = CreateGBufferMaterial(rig.sys, rig.templates, options, "instanced holes");
            REQUIRE(solid.IsValid());
            REQUIRE(holes.IsValid());
            ApplyGBufferDefaults(rig.sys, holes);
            const InstanceSetPtr set = Ring();
            const InstanceTreePtr tree = Cluster(mesh);
            const Camera light = AboveLight();
            for (const bool is_tree : {false, true})
            {
                for (const MaterialId material : {solid, holes})
                {
                    INFO((is_tree ? "tree" : "set") << (material.index == holes.index ? " with holes" : ""));
                    InstancedObject object;
                    if (is_tree)
                    {
                        object.tree = tree;
                        object.tree_meshes[0] = &mesh;
                        object.tree_materials[0] = material.index;
                    }
                    else
                    {
                        object.set = set;
                        object.mesh = &mesh;
                        object.material = material.index;
                    }
                    object.position = Vec3(0.2f, 0.1f, -0.3f);
                    object.scale = 0.9f;
                    object.rotation = Quaternion(0.0f, Sin(0.2f), 0.0f, Cos(0.2f));
                    RenderScene scene(RenderSceneDesc{});
                    REQUIRE(scene.AddInstanced(object).IsValid());
                    for (const bool seen : {true, false})
                    {
                        INFO((seen ? "seen" : "behind the camera"));
                        const Depths d = Both(&rig, &pass, &casters, nullptr, nullptr, scene, light,
                                              seen ? light : LookingAway(light));
                        CHECK(d.pass.instanced == 1);
                        CHECK(d.pass.refused == 0);
                        CHECK(d.pass.cut_out == (material.index == holes.index ? 1u : 0u));
                        CHECK(d.casters.instances == (is_tree ? 7u : 9u));
                        CHECK(d.casters.instances_dropped == 0);
                        if (seen)
                        {
                            CheckSameDepths(d, 1e-5f);
                        }
                        else
                        {
                            // Nothing is drawn behind the camera: the map is that of the seen case.
                            const Depths same = Both(&rig, &pass, &casters, nullptr, nullptr, scene, light, light);
                            u32 wrong = 0;
                            for (usize i = 0; i < d.map.Size(); ++i)
                            {
                                wrong += Abs(d.map[i] - same.drawn[i]) > 1e-5f ? 1u : 0u;
                            }
                            CHECK(wrong == 0);
                        }
                    }
                }
            }
            device->WaitIdle();
        }
        device->WaitIdle();
    }
}

TEST_CASE("The shadow map holds the terrain the G-buffer draws, over several levels of detail", "[rhi][gpu][shadows]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        gpu_test::BackendValidation validation(backend);
        rhi::DevicePtr device = MakeDevice(backend);
        if (!HasShadows(*device))
        {
            continue;
        }
        {
            Rig rig;
            REQUIRE(rig.Create(device.Get()));
            ShadowCasters casters(rig.sys, rig.frame);
            ShadowPass pass(device.Get(), rig.sys, rig.frame);
            TerrainPass terrain(device.Get(), rig.sys, rig.frame);
            REQUIRE(terrain.CanCastShadows());
            const TerrainSourcePtr ground = MakeSource(device.Get(), 257, 0.5f, 6.0f, &Rough);
            const RenderScene scene(RenderSceneDesc{});
            Camera light = MakeLookAtCamera(Vec3(10.0f, 40.0f, 12.0f), Vec3(60.0f, 0.0f, 62.0f), Vec3(0, 1, 0));
            light.aspect = 1.0f;
            light.near_plane = 1.0f;
            light.far_plane = 250.0f;
            const Depths d = Both(&rig, &pass, &casters, &terrain, ground.Get(), scene, light, light);
            CHECK(terrain.ShadowTiles() == terrain.DrawnTiles());
            CheckSameDepths(d, 1e-5f);
            device->WaitIdle();
        }
        device->WaitIdle();
    }
}

// The sun rig without its box and floor.
struct Field
{
    SunScene s;
    bool Create(rhi::Device* device, ShadowQuality quality, jobs::Scheduler* scheduler = nullptr)
    {
        s.scheduler = scheduler;
        if (!s.Create(device, quality, AntiAliasing::Off))
        {
            return false;
        }
        s.scene.RemoveObject(s.box);
        s.scene.RemoveObject(s.ground);
        return true;
    }
    // A terrain of `size` metres a side, centred on the origin.
    void AddGround(const TerrainSourcePtr& source)
    {
        TerrainObject object;
        object.source = source;
        const f32 half = 0.5f * static_cast<f32>(source->samples_x - 1) * source->cell_size;
        object.world.col[3] = Vec4(-half, 0.0f, -half, 1.0f);
        REQUIRE(s.scene.AddTerrain(object).IsValid());
    }
};

// Where the posts of the forest stand.
Vec3 PostAt(u32 i)
{
    return Vec3(static_cast<f32>(i % 3) * 2.6f - 2.6f, 1.0f, static_cast<f32>(i / 3) * 2.6f - 2.6f);
}

InstanceSetPtr Posts()
{
    InstanceSetDesc desc;
    InstanceSetPtr set = InstanceSet::Create(desc);
    REQUIRE(set.Get() != nullptr);
    for (u32 i = 0; i < 9; ++i)
    {
        InstanceTransform t;
        const Vec3 at = PostAt(i);
        t.position = Vec3d(at.x, at.y, at.z);
        t.scale = Vec3(0.5f, 2.0f, 0.5f);
        REQUIRE(set->Add(t, nullptr, nullptr) == InstanceStatus::Ok);
    }
    return set;
}

u32 Differing(const Vector<u8>& a, const Vector<u8>& b)
{
    u32 n = 0;
    for (usize i = 0; i < a.Size(); ++i)
    {
        n += Abs(static_cast<i32>(a[i]) - static_cast<i32>(b[i])) > 2 ? 1u : 0u;
    }
    return n;
}

// The posts on flat ground, as one instanced set or as nine plain cubes.
Vector<u8> Forest(rhi::Device* device, ShadowQuality quality, bool instanced, jobs::Scheduler* scheduler)
{
    Field field;
    REQUIRE(field.Create(device, quality, scheduler));
    SunScene& s = field.s;
    field.AddGround(MakeSource(device, 33, 0.5f, 1.0f, &Flat));
    if (instanced)
    {
        GBufferOptions options;
        options.instanced = true;
        const MaterialId material = CreateGBufferMaterial(s.frame.Materials(), s.frame.Templates(), options, "posts");
        REQUIRE(material.IsValid());
        s.frame.Materials()->SetFloat(material, "roughness", 1.0f);
        InstancedObject object;
        object.set = Posts();
        object.mesh = &s.cube;
        object.material = material.index;
        REQUIRE(s.scene.AddInstanced(object).IsValid());
    }
    else
    {
        for (u32 i = 0; i < 9; ++i)
        {
            RenderObjectDesc od;
            od.mesh = &s.cube;
            od.material = s.material.index;
            od.transform = ModelMatrix(PostAt(i), 1.0f, 0.0f);
            od.transform.col[0] = od.transform.col[0] * 0.5f;
            od.transform.col[1] = od.transform.col[1] * 2.0f;
            od.transform.col[2] = od.transform.col[2] * 0.5f;
            s.scene.AddObject(od);
        }
    }
    return s.Draw();
}

TEST_CASE("Instances cast on terrain the shadows the same boxes cast, at any thread count", "[rhi][gpu][shadows]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        gpu_test::BackendValidation validation(backend);
        rhi::DevicePtr device = MakeDevice(backend);
        if (!HasShadows(*device))
        {
            continue;
        }
        const Vector<u8> plain = Forest(device.Get(), ShadowQuality::Off, true, nullptr);
        const Vector<u8> boxes = Forest(device.Get(), ShadowQuality::Medium, false, nullptr);
        const Vector<u8> posts = Forest(device.Get(), ShadowQuality::Medium, true, nullptr);
        CHECK(Differing(plain, posts) > 1500);  // the shadows are there
        CHECK(Differing(boxes, posts) < 40);    // and where the boxes put them; edges may differ in the last bits
        jobs::Scheduler::Config config;
        config.participants = 16;
        config.pin = false;
        jobs::Scheduler scheduler(config);
        CHECK(Same(Forest(device.Get(), ShadowQuality::Medium, true, &scheduler), posts));
    }
}

// A ridge along z at the middle of a 32 m field: 4 m high, its sides at 45 degrees.
constexpr f32 kRidge = 4.0f;

u32 Ridge(u32 x, u32)
{
    const f32 h = FMax(0.0f, kRidge - Abs(static_cast<f32>(x) * 0.25f - 16.0f));
    return static_cast<u32>(h / 8.0f * 65535.0f + 0.5f);
}

TEST_CASE("A hill shadows the valley behind it, and flat ground does not shadow itself", "[rhi][gpu][shadows]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        gpu_test::BackendValidation validation(backend);
        rhi::DevicePtr device = MakeDevice(backend);
        if (!HasShadows(*device))
        {
            continue;
        }
        const Vec3 to_sun = Vec3(Cos(0.5236f), Sin(0.5236f), 0.0f);  // 30 degrees, from +x
        Vector<u8> picture[2];
        Camera camera;
        for (u32 with = 0; with < 2; ++with)
        {
            Field field;
            REQUIRE(field.Create(device.Get(), with != 0 ? ShadowQuality::Medium : ShadowQuality::Off));
            field.AddGround(MakeSource(device.Get(), 129, 0.25f, 8.0f, &Ridge));
            field.s.SetSun(to_sun);
            field.s.camera = MakeLookAtCamera(Vec3(-3.0f, 22.0f, 6.0f), Vec3(-3.0f, 0.0f, 0.0f), Vec3(0, 1, 0));
            field.s.camera.aspect = 1.0f;
            field.s.camera.far_plane = 60.0f;
            camera = field.s.camera;
            picture[with] = field.s.Draw();
        }
        // The ridge's top is at x = 0; the sun at 30 degrees throws its shadow to x = -4 cot(30) = -6.9 on the flat.
        const auto at = [&](f32 x, f32 z)
        {
            const Pixel p = Project(camera, Vec3(x, 0.0f, z));
            return static_cast<usize>(p.y * kSunSize / kH) * kSunSize + p.x * kSunSize / kW;
        };
        for (const f32 z : {-4.0f, 0.0f, 3.0f})
        {
            INFO("z " << z);
            CHECK(picture[1][at(-5.0f, z)] + 20 < picture[0][at(-5.0f, z)]);
            CHECK(picture[1][at(-6.0f, z)] + 20 < picture[0][at(-6.0f, z)]);
            CHECK(Abs(static_cast<i32>(picture[1][at(-8.5f, z)]) - static_cast<i32>(picture[0][at(-8.5f, z)])) <= 2);
            CHECK(Abs(static_cast<i32>(picture[1][at(-12.0f, z)]) - static_cast<i32>(picture[0][at(-12.0f, z)])) <= 2);
        }

        // Flat ground over several levels of detail, the sun low: no acne anywhere.
        Vector<u8> flat[2];
        for (u32 with = 0; with < 2; ++with)
        {
            Field field;
            REQUIRE(field.Create(device.Get(), with != 0 ? ShadowQuality::Medium : ShadowQuality::Off));
            field.AddGround(MakeSource(device.Get(), 513, 0.25f, 4.0f, &Flat));
            field.s.SetSun(Vec3(Cos(0.2618f), Sin(0.2618f), 0.0f));  // 15 degrees
            field.s.camera = MakeLookAtCamera(Vec3(-40.0f, 6.0f, 0.0f), Vec3(0.0f, 0.0f, 0.0f), Vec3(0, 1, 0));
            field.s.camera.aspect = 1.0f;
            field.s.camera.far_plane = 120.0f;
            flat[with] = field.s.Draw();
        }
        CHECK(Differing(flat[0], flat[1]) == 0);
    }
}

}  // namespace shadow_instances
