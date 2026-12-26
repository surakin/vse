// A caster's shadow has the shape the G-buffer draws: for skinned, morphed and cut-out meshes the shadow map seen from
// a light holds the depths the G-buffer pass draws from the same place, also for casters the camera does not see. Then
// the same in the lit picture: holes let the sun through, and a pose or a morph weight moves the shadow.
#include <catch2/catch_test_macros.hpp>

#include "gbuffer.frag.perm.inc"
#include "gbuffer.vert.perm.inc"
#include "shadow.frag.perm.inc"
#include "shadow.vert.perm.inc"

#include "containers/shared_ptr.h"
#include "lang/initializer_list.h"
#include "renderer/shadow_casters.h"
#include "renderer/shadow_pass.h"
#include "renderer/shadows.h"
#include "sun_rig.h"

using namespace vse;
using namespace vse::renderer;
using namespace gbuffer_rig;

namespace
{

constexpr f32 kShapeDegrees = 0.017453293f;

// A 4 by 4 plane whose far half (z < 0) follows joint 1.
void Skin(MeshData* mesh)
{
    Vector<u8> skin;
    skin.Resize(static_cast<usize>(mesh->VertexCount()) * kSkinVertexBytes);
    MemSet(skin.Data(), 0, skin.Size());
    for (u32 v = 0; v < mesh->VertexCount(); ++v)
    {
        u8* e = skin.Data() + static_cast<usize>(v) * kSkinVertexBytes;
        const f32 z = mesh->PositionAt(v)[2];
        e[1] = 1;
        e[5] = z < -0.1f ? 255 : z > 0.1f ? 0 : 127;
        e[4] = static_cast<u8>(255 - e[5]);
    }
    REQUIRE(mesh->SetSkin(skin.Data(), 2) == nullptr);
}

// Joint 0 stays; joint 1 turns about the X axis, which lifts the far half.
struct Pose
{
    f32 rows[24] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};

    explicit Pose(f32 degrees)
    {
        const f32 c = Cos(degrees * kShapeDegrees);
        const f32 s = Sin(degrees * kShapeDegrees);
        const f32 turned[12] = {1, 0, 0, 0, 0, c, -s, 0, 0, s, c, 0};
        MemCopy(rows + 12, turned, sizeof(turned));
    }
};

// Uploads the mesh, with one morph target that moves each vertex by `delta(position)` if there is one.
template <typename Delta> void Upload(rhi::Device* device, const MeshData& data, bool morphs, Delta delta, GpuMesh* out)
{
    if (!morphs)
    {
        REQUIRE(out->Create(device, data, "caster"));
        return;
    }
    MeshGeometry geometry = data.CopyGeometry();
    REQUIRE(geometry.bytes.Get() != nullptr);
    const ByteSpan region = geometry.bytes->Bytes();
    const usize at = (region.Size() + 15) / 16 * 16;
    Vector<byte> bytes;
    bytes.Resize(at + static_cast<usize>(geometry.vertex_count) * kMorphDeltaBytes);
    MemSet(bytes.Data(), 0, bytes.Size());
    MemCopy(bytes.Data(), region.Data(), region.Size());
    for (u32 v = 0; v < geometry.vertex_count; ++v)
    {
        const f32* p = data.PositionAt(v);
        const Vec3 move = delta(Vec3(p[0], p[1], p[2]));
        const f32 moved[3] = {move.x, move.y, move.z};
        byte* record = bytes.Data() + at + static_cast<usize>(v) * kMorphDeltaBytes;
        MemCopy(record, &v, 4);
        MemCopy(record + 4, moved, 12);
    }
    geometry.bytes = MakeShared<OwnedBytes>(Move(bytes));
    geometry.morph_delta_offset = at;
    geometry.morph_delta_count = geometry.vertex_count;
    geometry.morph_target_count = 1;
    geometry.morph_targets[0].delta_count = geometry.vertex_count;
    geometry.bounds.box.min = geometry.bounds.box.min - Vec3(2, 2, 2);
    geometry.bounds.box.max = geometry.bounds.box.max + Vec3(2, 2, 2);
    geometry.bounds.sphere.radius += 4.0f;
    REQUIRE(geometry.Validate() == nullptr);
    REQUIRE(out->CreateFromGeometry(device, geometry, nullptr, "morphing caster"));
}

// White, opaque and clear by turns, in squares of two texels.
rhi::TextureHandle Checker(rhi::Device* device)
{
    rhi::TextureDesc td;
    td.width = 8;
    td.height = 8;
    td.format = rhi::Format::RGBA8_SRGB;
    td.usage = rhi::TextureUsage::Sampled | rhi::TextureUsage::CopyDst;
    td.debug_name = "checker";
    const rhi::TextureHandle texture = device->CreateTexture(td);
    REQUIRE(texture.IsValid());
    Array<u8, 8 * 8 * 4> texels;
    for (u32 i = 0; i < 64; ++i)
    {
        const bool solid = ((i % 8 / 2) + (i / 16)) % 2 == 0;
        texels[i * 4] = texels[i * 4 + 1] = texels[i * 4 + 2] = 255;
        texels[i * 4 + 3] = solid ? 255 : 0;
    }
    REQUIRE(device->UploadTexture(texture, 0, 0, texels.Data(), 0).ok);
    return texture;
}

// A material with holes, of a template of a program's own that draws both sides; it may bring shadow modules.
MaterialId TwoSided(MaterialSystem* sys, bool shadow_modules)
{
    ReflectionError error;
    PermutationKey plain;
    PermutationKey cut;
    PermutationKey casting;
    const char* const alpha_test = "ALPHA_TEST";
    REQUIRE(MakePermutationKey(shaders::kGbufferVertPermutations, nullptr, 0, &plain, &error));
    REQUIRE(MakePermutationKey(shaders::kGbufferFragPermutations, &alpha_test, 1, &cut, &error));
    REQUIRE(MakePermutationKey(shaders::kShadowVertPermutations, &alpha_test, 1, &casting, &error));
    MaterialTemplateDesc desc;
    desc.name = "two sides";
    desc.vertex = *FindPermutation(shaders::kGbufferVertPermutations, plain, &error);
    desc.fragment_permutations = &shaders::kGbufferFragPermutations;
    if (shadow_modules)
    {
        desc.shadow_vertex = *FindPermutation(shaders::kShadowVertPermutations, casting, &error);
        desc.shadow_fragment_permutations = &shaders::kShadowFragPermutations;
    }
    desc.state.cull = rhi::CullMode::None;
    return sys->CreateMaterial(sys->CreateTemplate(desc), cut, "two sides");
}

struct Kind
{
    const char* name;
    bool skinned = false;
    bool morphed = false;
    bool colored = false;  // with a vertex alpha of 0.6
    bool holes = false;
    Vec4 uv{1, 1, 0, 0};
    f32 outside = 0.0f;  // albedo_uv_outside's alpha
    f32 cutoff = 0.5f;
    f32 base_alpha = 1.0f;
    bool two_sided = false;
    bool from_behind = false;  // seen from below
};

// Draws the scene's casters into a map seen through `light`, while the G-buffer's camera is `eye`.
Vector<f32> ShadowMap(Rig* rig, ShadowPass* pass, ShadowCasters* casters, const RenderScene& scene, const Camera& light,
                      const Camera& eye)
{
    rhi::Device* device = rig->device;
    rhi::TextureDesc td;
    td.width = kW;
    td.height = kH;
    td.format = rhi::Format::D32_Float;
    td.usage = rhi::TextureUsage::DepthAttachment | rhi::TextureUsage::Sampled | rhi::TextureUsage::CopySrc;
    const rhi::TextureHandle map = device->CreateTexture(td);
    REQUIRE(map.IsValid());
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
    REQUIRE(gbuffer.Prepare(scene, Frustum::FromViewProjection(eye.ViewProjection())));
    casters->Gather(scene, vse::Span<const ShadowView>(&view, 1), &gbuffer);
    rig->frame->Flush();
    ArenaAllocator arena(1u << 20);
    {
        RenderGraph graph(&arena, RenderGraphDesc{});
        (void)gbuffer.AddToGraph(&graph, kW, kH);
        ShadowTarget target;
        target.depth = graph.ImportTexture("map", map, rhi::ResourceState::Undefined, rhi::ResourceState::ShaderRead,
                                           false);
        target.format = td.format;
        target.width = kW;
        target.height = kH;
        const ShadowTile tile{0, rhi::ScissorRect{0, 0, kW, kH}};
        pass->AddToGraph(&graph, target, scene, *casters, &gbuffer, vse::Span<const ShadowView>(&view, 1),
                         vse::Span<const ShadowTile>(&tile, 1));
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
    Vector<f32> out;
    out.Resize(static_cast<usize>(kW) * kH);
    REQUIRE(device->ReadbackTexture(map, 0, 0, reinterpret_cast<byte*>(out.Data()), out.Size() * sizeof(f32),
                                    rhi::ResourceState::ShaderRead));
    device->DestroyTexture(map);
    return out;
}

}  // namespace

TEST_CASE("The shadow map holds the shape the G-buffer draws, for casters in and out of the picture",
          "[rhi][gpu][shadows]")
{
    const Kind kinds[] = {
        {.name = "rigid"},
        {.name = "skinned", .skinned = true},
        {.name = "morphed", .morphed = true},
        {.name = "skinned and morphed", .skinned = true, .morphed = true},
        {.name = "holes", .holes = true},
        {.name = "two pictures across", .holes = true, .uv = Vec4(2, 1.5f, 0.25f, 0.1f)},
        {.name = "a picture inside bars", .holes = true, .uv = Vec4(2, 2, -0.5f, -0.4f), .outside = 1.0f},
        {.name = "vertex colors", .colored = true},
        {.name = "holes and vertex colors", .colored = true, .holes = true},
        {.name = "clear vertex colors", .colored = true, .holes = true, .cutoff = 0.7f},
        {.name = "a base color's alpha", .holes = true, .base_alpha = 0.7f},
        {.name = "holes, skinned", .skinned = true, .holes = true},
        {.name = "holes, skinned, vertex colors", .skinned = true, .colored = true, .holes = true},
        {.name = "everything", .skinned = true, .morphed = true, .colored = true, .holes = true},
        {.name = "from behind", .from_behind = true},
        {.name = "two sides, from behind", .holes = true, .two_sided = true, .from_behind = true},
    };
    FOR_EACH_GPU_BACKEND(backend)
    {
        gpu_test::BackendValidation validation(backend);
        rhi::DevicePtr device = MakeDevice(backend);
        if (!HasShadowShaders(device->Caps().shader_format))
        {
            continue;
        }
        const rhi::TextureHandle checker = Checker(device.Get());
        {
            Rig rig;
            REQUIRE(rig.Create(device.Get()));
            rig.frame_owner = MakeUnique<FrameResources>(device.Get(), 16u, 4u, 16u, kDefaultFrameInstances, 16u, 16u);
            rig.frame = rig.frame_owner.Get();
            ShadowCasters casters(rig.sys, rig.frame);
            ShadowPass pass(device.Get(), rig.sys, rig.frame);
            REQUIRE(pass.Valid());
            for (const Kind& kind : kinds)
            {
                INFO(kind.name);
                MeshData data;
                REQUIRE(MakePlaneMesh(4.0f, 4.0f, 8, 8, &data) == nullptr);
                if (kind.colored)
                {
                    MeshData plain = Move(data);
                    const u8 rgba[4] = {255, 128, 0, 153};
                    REQUIRE(MakeUniformColoredMesh(plain, rgba, &data) == nullptr);
                }
                if (kind.skinned)
                {
                    Skin(&data);
                }
                GpuMesh mesh;
                Upload(
                    device.Get(), data, kind.morphed,
                    [](const Vec3& p) { return Vec3(0.4f * p.z, 1.5f - 0.3f * p.x * p.x, 0.0f); }, &mesh);
                rig.Prepare(&mesh);
                GBufferOptions options;
                options.alpha_test = kind.holes;
                options.skinned = kind.skinned;
                options.vertex_color = kind.colored;
                const MaterialId material = kind.two_sided
                                                ? TwoSided(rig.sys, true)
                                                : CreateGBufferMaterial(rig.sys, rig.templates, options, "caster");
                REQUIRE(material.IsValid());
                ApplyGBufferDefaults(rig.sys, material);
                rig.sys->SetFloat(material, "alpha_cutoff", kind.cutoff);
                rig.sys->SetVec4(material, "base_color", Vec4(1, 1, 1, kind.base_alpha));
                rig.sys->SetVec4(material, "albedo_uv", kind.uv);
                rig.sys->SetVec4(material, "albedo_uv_outside", Vec4(0.1f, 0.1f, 0.1f, kind.outside));
                if (kind.holes)
                {
                    REQUIRE(rig.sys->SetTexture(material, "albedo_tex", checker));
                }
                const Pose pose(35.0f);
                const f32 weight = 0.8f;
                RenderScene scene(RenderSceneDesc{});
                RenderObjectDesc od;
                od.mesh = &mesh;
                od.material = material.index;
                od.transform = ModelMatrix(Vec3(0.2f, 0.1f, -0.3f), 1.0f, 0.3f);
                od.joint_matrices = kind.skinned ? pose.rows : nullptr;
                od.joint_count = kind.skinned ? 2 : 0;
                od.morph_weights = kind.morphed ? &weight : nullptr;
                od.morph_weight_count = kind.morphed ? 1 : 0;
                scene.AddObject(od);

                Camera light = MakeLookAtCamera(Vec3(1.5f, kind.from_behind ? -7.0f : 7.0f, 2.0f), Vec3(0, 0.3f, 0),
                                                Vec3(0, 0, -1));
                light.aspect = 1.0f;
                light.near_plane = 1.0f;
                light.far_plane = 20.0f;
                Camera away = light;
                away.SetLookAt(light.position, light.position * 2.0f, Vec3(0, 0, -1));
                const Layers want = rig.Render(scene, light);
                REQUIRE(want.ok);
                u32 covered = 0;
                for (const f32 depth : want.depth)
                {
                    covered += depth < 1.0f ? 1u : 0u;
                }
                for (Camera* eye : {&light, &away})
                {
                    const Vector<f32> map = ShadowMap(&rig, &pass, &casters, scene, light, *eye);
                    CHECK(casters.Stats().casters == 1);
                    CHECK(casters.Stats().shared == (eye == &light ? 1u : 0u));
                    CHECK(pass.Stats().draws == 1);
                    CHECK(pass.Stats().refused == 0);
                    CHECK(pass.Stats().skinned == (kind.skinned ? 1u : 0u));
                    CHECK(pass.Stats().morphed == (kind.morphed ? 1u : 0u));
                    CHECK(pass.Stats().cut_out == (kind.holes ? 1u : 0u));
                    u32 wrong = 0;
                    f32 worst = 0.0f;
                    for (usize i = 0; i < map.Size(); ++i)
                    {
                        const f32 error_here = Abs(map[i] - want.depth[i]);
                        wrong += error_here > 1e-5f ? 1u : 0u;
                        worst = Max(worst, error_here);
                    }
                    INFO((eye == &light ? "seen" : "behind the camera")
                         << ": covered " << covered << " wrong " << wrong << " worst " << worst);
                    CHECK(wrong == 0);
                }
                INFO("covered " << covered);
                const bool empty = (kind.from_behind && !kind.two_sided) || kind.cutoff > 0.6f;
                CHECK((empty ? covered == 0 : covered > 150));
                CHECK((!kind.holes || covered < 1100));
                device->WaitIdle();
            }
        }
        device->WaitIdle();
        device->DestroyTexture(checker);
    }
}

namespace
{

// Makes the meshes drawable.
void Prepare(rhi::Device* device, vse::InitializerList<GpuMesh*> meshes)
{
    device->BeginFrame();
    rhi::CommandList* list = device->CreateCommandList();
    list->Begin();
    for (GpuMesh* mesh : meshes)
    {
        mesh->RecordPrepare(list);
    }
    list->End();
    rhi::CommandList* lists[] = {list};
    REQUIRE(device->Submit(lists, 1) != 0);
    device->EndFrame();
    device->WaitIdle();
    for (GpuMesh* mesh : meshes)
    {
        mesh->MarkReady();
    }
}

struct Dark
{
    u32 pixels = 0;
    f32 x = 0.0f;  // the middle of them, in pixels
    f32 y = 0.0f;
};

Dark DarkOf(const Vector<u8>& picture)
{
    using namespace sun_rig;
    Dark out;
    for (u32 i = 0; i < picture.Size(); ++i)
    {
        if (picture[i] < 60)
        {
            ++out.pixels;
            out.x += static_cast<f32>(i % kSunSize);
            out.y += static_cast<f32>(i / kSunSize);
        }
    }
    if (out.pixels != 0)
    {
        out.x /= static_cast<f32>(out.pixels);
        out.y /= static_cast<f32>(out.pixels);
    }
    return out;
}

}  // namespace

TEST_CASE("Casters of one kind keep their own holes, poses and morph weights", "[rhi][gpu][shadows]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        gpu_test::BackendValidation validation(backend);
        rhi::DevicePtr device = MakeDevice(backend);
        if (!HasShadowShaders(device->Caps().shader_format))
        {
            continue;
        }
        const rhi::TextureHandle checker = Checker(device.Get());
        {
            Rig rig;
            REQUIRE(rig.Create(device.Get()));
            rig.frame_owner = MakeUnique<FrameResources>(device.Get(), 16u, 4u, 16u, kDefaultFrameInstances, 16u, 16u);
            rig.frame = rig.frame_owner.Get();
            ShadowCasters casters(rig.sys, rig.frame);
            ShadowPass pass(device.Get(), rig.sys, rig.frame);
            MeshData data;
            REQUIRE(MakePlaneMesh(4.0f, 4.0f, 8, 8, &data) == nullptr);
            Skin(&data);
            GpuMesh mesh;
            Upload(
                device.Get(), data, true, [](const Vec3& p) { return Vec3(0.4f * p.z, 1.5f - 0.3f * p.x * p.x, 0); },
                &mesh);
            rig.Prepare(&mesh);
            GBufferOptions options;
            options.alpha_test = true;
            options.skinned = true;
            constexpr u32 kCount = 4;
            const Pose poses[kCount] = {Pose(0.0f), Pose(35.0f), Pose(60.0f), Pose(20.0f)};
            const f32 weights[kCount] = {0.2f, 1.0f, 0.5f, 0.8f};
            const f32 cutoffs[kCount] = {0.2f, 0.8f, 0.5f, 0.4f};
            RenderScene scene(RenderSceneDesc{});
            for (u32 i = 0; i < kCount; ++i)
            {
                const MaterialId material = CreateGBufferMaterial(rig.sys, rig.templates, options, "caster");
                REQUIRE(rig.sys->SetTexture(material, "albedo_tex", checker));
                rig.sys->SetFloat(material, "alpha_cutoff", cutoffs[i]);
                rig.sys->SetVec4(material, "albedo_uv", Vec4(1.0f + 0.5f * static_cast<f32>(i), 1, 0, 0));
                RenderObjectDesc od;
                od.mesh = &mesh;
                od.material = material.index;
                od.transform = ModelMatrix(Vec3(i % 2 == 0 ? -1.6f : 1.6f, 0, i < 2 ? -1.6f : 1.6f), 0.7f, 0.0f);
                od.joint_matrices = poses[i].rows;
                od.joint_count = 2;
                od.morph_weights = &weights[i];
                od.morph_weight_count = 1;
                scene.AddObject(od);
            }
            Camera light = TopDownCamera();
            Camera away = light;
            away.SetLookAt(light.position, light.position * 2.0f, Vec3(0, 0, -1));
            const Layers want = rig.Render(scene, light);
            REQUIRE(want.ok);
            for (Camera* eye : {&light, &away})
            {
                const Vector<f32> map = ShadowMap(&rig, &pass, &casters, scene, light, *eye);
                CHECK(pass.Stats().draws == kCount);
                CHECK(pass.Stats().cut_out == kCount);
                CHECK(pass.Stats().morphed == kCount);
                CHECK(pass.PipelineCount() == 1);
                u32 wrong = 0;
                u32 covered = 0;
                for (usize i = 0; i < map.Size(); ++i)
                {
                    wrong += Abs(map[i] - want.depth[i]) > 1e-5f ? 1u : 0u;
                    covered += map[i] < 1.0f ? 1u : 0u;
                }
                INFO("covered " << covered << " wrong " << wrong);
                CHECK(wrong == 0);
                CHECK(covered > 200);
            }
            device->WaitIdle();
        }
        device->DestroyTexture(checker);
    }
}

TEST_CASE("Holes of a template without shadow modules cast as if they were filled", "[rhi][gpu][shadows]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        gpu_test::BackendValidation validation(backend);
        rhi::DevicePtr device = MakeDevice(backend);
        if (!HasShadowShaders(device->Caps().shader_format))
        {
            continue;
        }
        const rhi::TextureHandle checker = Checker(device.Get());
        {
            Rig rig;
            REQUIRE(rig.Create(device.Get()));
            rig.frame_owner = MakeUnique<FrameResources>(device.Get(), 16u, 4u, 16u, kDefaultFrameInstances, 16u, 16u);
            rig.frame = rig.frame_owner.Get();
            ShadowCasters casters(rig.sys, rig.frame);
            ShadowPass pass(device.Get(), rig.sys, rig.frame);
            MeshData data;
            REQUIRE(MakePlaneMesh(4.0f, 4.0f, 1, 1, &data) == nullptr);
            GpuMesh mesh;
            REQUIRE(mesh.Create(device.Get(), data, "caster"));
            rig.Prepare(&mesh);
            const Camera light = TopDownCamera();
            u32 covered[2] = {};
            for (u32 with = 0; with < 2; ++with)
            {
                const MaterialId material = TwoSided(rig.sys, with == 1);
                REQUIRE(material.IsValid());
                ApplyGBufferDefaults(rig.sys, material);
                REQUIRE(rig.sys->SetTexture(material, "albedo_tex", checker));
                RenderScene scene(RenderSceneDesc{});
                RenderObjectDesc od;
                od.mesh = &mesh;
                od.material = material.index;
                scene.AddObject(od);
                for (const f32 depth : ShadowMap(&rig, &pass, &casters, scene, light, light))
                {
                    covered[with] += depth < 1.0f ? 1u : 0u;
                }
                CHECK(pass.Stats().draws == 1);
                CHECK(pass.Stats().cut_out == with);
            }
            INFO("without " << covered[0] << ", with " << covered[1]);
            CHECK(covered[0] > 100);
            CHECK(Abs(static_cast<f32>(covered[1]) / static_cast<f32>(covered[0]) - 0.5f) < 0.1f);
            device->WaitIdle();
        }
        device->DestroyTexture(checker);
    }
}

TEST_CASE("On the floor, holes let the sun through, and a pose or a morph weight moves the shadow",
          "[rhi][gpu][shadows]")
{
    using namespace sun_rig;
    FOR_EACH_GPU_BACKEND(backend)
    {
        gpu_test::BackendValidation validation(backend);
        rhi::DevicePtr device = MakeDevice(backend);
        if (!HasShadowShaders(device->Caps().shader_format))
        {
            continue;
        }
        const rhi::TextureHandle checker = Checker(device.Get());
        {
            SunScene s;
            REQUIRE(s.Create(device.Get(), ShadowQuality::High, AntiAliasing::Off));
            s.scene.RemoveObject(s.box);
            s.SetSun(Vec3(0, 1, 0));
            // Straight down on 8 m of floor; the casters hang above the camera, out of its sight.
            s.camera = MakeLookAtCamera(Vec3(0, 4, 0), Vec3(0, 0, 0), Vec3(0, 0, -1));
            s.camera.aspect = 1.0f;
            s.camera.fov_y = 90.0f * kShapeDegrees;
            const f32 scale = static_cast<f32>(kSunSize) / 8.0f;  // pixels a metre
            const u32 full = static_cast<u32>(16.0f * scale * scale);

            MeshData flat;
            REQUIRE(MakePlaneMesh(4.0f, 4.0f, 8, 8, &flat) == nullptr);
            MeshData posed;
            REQUIRE(MakePlaneMesh(4.0f, 4.0f, 8, 8, &posed) == nullptr);
            Skin(&posed);
            GpuMesh plane;
            GpuMesh morphing;
            GpuMesh skinned;
            const auto none = [](const Vec3&) { return Vec3(0, 0, 0); };
            Upload(device.Get(), flat, false, none, &plane);
            Upload(device.Get(), flat, true, [](const Vec3&) { return Vec3(1, 0, 0); }, &morphing);
            Upload(device.Get(), posed, false, none, &skinned);
            Prepare(device.Get(), {&plane, &morphing, &skinned});
            GBufferOptions options;
            options.alpha_test = true;
            const MaterialId holes = CreateGBufferMaterial(s.frame.Materials(), s.frame.Templates(), options, "holes");
            REQUIRE(s.frame.Materials()->SetTexture(holes, "albedo_tex", checker));
            options = GBufferOptions{};
            options.skinned = true;
            const MaterialId skin = CreateGBufferMaterial(s.frame.Materials(), s.frame.Templates(), options, "skin");

            RenderObjectDesc od;
            od.transform = ModelMatrix(Vec3(0, 5, 0), 1.0f, 0.0f);
            const auto draw = [&](const RenderObjectDesc& desc)
            {
                const ObjectId id = s.scene.AddObject(desc);
                const Dark dark = DarkOf(s.Draw());
                CHECK(s.frame.Shadows().sun.refused == 0);
                s.scene.RemoveObject(id);
                return dark;
            };
            const f32 middle = 0.5f * static_cast<f32>(kSunSize - 1);
            od.mesh = &plane;
            od.material = s.material.index;
            const Dark whole = draw(od);
            INFO("whole " << whole.pixels << " of " << full << " at " << whole.x << ", " << whole.y);
            CHECK(Abs(static_cast<f32>(whole.pixels) / static_cast<f32>(full) - 1.0f) < 0.05f);
            CHECK(Abs(whole.x - middle) < 1.0f);

            od.material = holes.index;
            const Dark half = draw(od);
            INFO("with holes " << half.pixels);
            CHECK(Abs(static_cast<f32>(half.pixels) / static_cast<f32>(full) - 0.5f) < 0.06f);

            od.mesh = &morphing;
            od.material = s.material.index;
            f32 weight = 1.0f;
            od.morph_weights = &weight;
            od.morph_weight_count = 1;
            const Dark moved = draw(od);
            weight = 0.5f;
            const Dark halfway = draw(od);
            INFO("morphed to " << moved.x << " and " << halfway.x);
            CHECK(Abs(moved.x - middle - scale) < 1.0f);
            CHECK(Abs(halfway.x - middle - 0.5f * scale) < 1.0f);

            // The far half stands up: the sun from above sees its edge only.
            const Pose up(90.0f);
            od = RenderObjectDesc{};
            od.transform = ModelMatrix(Vec3(0, 5, 0), 1.0f, 0.0f);
            od.mesh = &skinned;
            od.material = skin.index;
            od.joint_matrices = up.rows;
            od.joint_count = 2;
            const Dark bent = draw(od);
            INFO("bent " << bent.pixels << " at " << bent.y);
            CHECK(Abs(static_cast<f32>(bent.pixels) / static_cast<f32>(full) - 0.5f) < 0.08f);
            CHECK(Abs(bent.y - middle - scale) < 2.5f);
        }
        device->WaitIdle();
        device->DestroyTexture(checker);
    }
}

TEST_CASE("The shadow of a posed, morphed caster with holes comes back after a device reset", "[rhi][gpu][shadows]")
{
    using namespace sun_rig;
    FOR_EACH_GPU_BACKEND(backend)
    {
        gpu_test::BackendValidation validation(backend);
        DeviceResources registry;
        rhi::DeviceHost host;
        host.AddObserver(&registry, 0);
        rhi::DeviceCreateInfo info;
        info.backend = backend;
        info.validation = rhi::ValidationSetting::On;
        info.pipeline_cache = false;
        if (!host.Create(info, rhi::SwapchainDesc{}))
        {
            if (gpu_test::GpuRequired())
            {
                FAIL("ENGINE_RHI_REQUIRE_GPU=1 but no " << gpu_test::BackendTag(backend) << " device");
            }
            continue;
        }
        rhi::Device* device = host.GetDevice();
        if (HasShadowShaders(device->Caps().shader_format))
        {
            const rhi::TextureHandle checker = Checker(device);
            {
                SunScene s;
                REQUIRE(s.Create(device, ShadowQuality::Medium, AntiAliasing::Off, &host, &info, &registry));
                MeshData data;
                REQUIRE(MakePlaneMesh(4.0f, 4.0f, 8, 8, &data) == nullptr);
                Skin(&data);
                GpuMesh mesh;
                Upload(device, data, true, [](const Vec3& p) { return Vec3(0, 0.2f * p.x, 0); }, &mesh);
                Prepare(device, {&mesh});
                GBufferOptions options;
                options.alpha_test = true;
                options.skinned = true;
                const MaterialId material = CreateGBufferMaterial(s.frame.Materials(), s.frame.Templates(), options,
                                                                  "caster");
                REQUIRE(s.frame.Materials()->SetTexture(material, "albedo_tex", checker));
                const Pose pose(35.0f);
                const f32 weight = 1.0f;
                RenderObjectDesc od;
                od.mesh = &mesh;
                od.material = material.index;
                od.transform = ModelMatrix(Vec3(0, 3, 0), 1.0f, 0.3f);
                od.joint_matrices = pose.rows;
                od.joint_count = 2;
                od.morph_weights = &weight;
                od.morph_weight_count = 1;
                s.scene.AddObject(od);
                const Vector<u8> before = s.Draw();
                const ShadowPassStats& stats = s.frame.Shadows().sun;
                CHECK(stats.cut_out > 0);
                CHECK(stats.skinned == stats.cut_out);
                CHECK(stats.morphed == stats.cut_out);
                const rhi::ResourceCounts counts = device->Resources();
                for (u32 round = 1; round < 3; ++round)
                {
                    registry.OnDeviceReleasing(0);
                    REQUIRE(registry.OnDeviceCreated(device, round));
                    REQUIRE(s.frame.Materials()->SetTexture(material, "albedo_tex", checker));  // bound by its handle
                    const Vector<u8> after = s.Draw();
                    REQUIRE(after.Size() == before.Size());
                    CHECK(MemCompare(after.Data(), before.Data(), before.Size()) == 0);
                    CHECK(stats.cut_out > 0);
                    const rhi::ResourceCounts now = device->Resources();
                    CHECK(now.shaders == counts.shaders);
                    CHECK(now.pipelines == counts.pipelines);
                    CHECK(now.bind_group_layouts == counts.bind_group_layouts);
                    CHECK(now.buffers == counts.buffers);
                }
                device->WaitIdle();
            }
            device->DestroyTexture(checker);
        }
        host.Destroy();
        CHECK(host.LeakedObjects() == 0);
    }
}
