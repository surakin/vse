// The casters of a frame's shadow views on the null device: who is one, that each has one record, its palette and its
// morph job, and what gives way when the room is short.
#include <catch2/catch_test_macros.hpp>

#include "gbuffer.frag.perm.inc"
#include "gbuffer.vert.perm.inc"

#include "containers/array.h"
#include "containers/shared_bytes.h"
#include "containers/unique_ptr.h"
#include "containers/vector.h"
#include "cstr/mem_ops.h"
#include "lang/initializer_list.h"
#include "renderer/camera.h"
#include "renderer/frame_data.h"
#include "renderer/gbuffer.h"
#include "renderer/instance_set.h"
#include "renderer/material.h"
#include "renderer/mesh.h"
#include "renderer/render_scene.h"
#include "renderer/renderer_log.h"
#include "renderer/shadow_casters.h"
#include "renderer/shadow_views.h"
#include "rhi/null/null_device.h"

using namespace vse;
using namespace vse::renderer;

namespace
{

struct Room
{
    u32 objects = 32;
    u32 joints = 64;
    u32 casters = 32;
    u32 caster_joints = 64;
    u32 instances = kDefaultFrameInstances;
};

struct CasterRig
{
    rhi::NullDevicePtr device;
    UniquePtr<MaterialSystem> sys;
    UniquePtr<FrameResources> frame;
    UniquePtr<GBufferPass> gbuffer;
    UniquePtr<ShadowCasters> casters;
    GBufferTemplates templates;
    GpuMesh cube;
    MaterialId plain;
    u64 number = 0;

    explicit CasterRig(const Room& room = Room{}, const rhi::NullDeviceOptions& options = rhi::NullDeviceOptions())
        : device(rhi::CreateNullDevice(options))
    {
        sys = MakeUnique<MaterialSystem>(device.Get(), MaterialSystemDesc{});
        frame = MakeUnique<FrameResources>(device.Get(), room.objects, 8, room.joints, room.instances, room.casters,
                                           room.caster_joints);
        templates = CreateGBufferTemplates(sys.Get());
        gbuffer = MakeUnique<GBufferPass>(device.Get(), sys.Get(), frame.Get());
        casters = MakeUnique<ShadowCasters>(sys.Get(), frame.Get());
        MeshData data;
        REQUIRE(MakeCubeMesh(1.0f, &data) == nullptr);
        REQUIRE(cube.Create(device.Get(), data, "cube"));
        MakeReady(&cube);
        plain = CreateGBufferMaterial(sys.Get(), templates, GBufferOptions{}, "plain");
    }
    void MakeReady(GpuMesh* mesh)
    {
        device->BeginFrame();
        rhi::CommandList* list = device->CreateCommandList();
        list->Begin();
        mesh->RecordPrepare(list);
        list->End();
        rhi::CommandList* lists[] = {list};
        device->Submit(lists, 1);
        device->EndFrame();
        mesh->MarkReady();
    }
    // One frame: what the camera sees, then the casters of `views`. The contents stay to be read until the next.
    void Frame(const RenderScene& scene, const Frustum& eye, Span<const ShadowView> views)
    {
        device->BeginFrame();
        sys->BeginFrame(number);
        sys->FlushMaterials();
        frame->BeginFrame(number++);
        gbuffer->Prepare(scene, eye);
        casters->Gather(scene, views, gbuffer.Get());
        frame->Flush();
        device->EndFrame();
    }
    ObjectData Record(u32 record) const
    {
        const BufferRegion region = frame->ObjectRegion();
        REQUIRE((static_cast<u64>(record) + 1) * sizeof(ObjectData) <= region.size);
        ObjectData out;
        REQUIRE(device->PeekBuffer(region.buffer, region.offset + static_cast<u64>(record) * sizeof(ObjectData), &out,
                                   sizeof(out)));
        return out;
    }
    void Joints(u32 offset, f32* out, u32 count) const
    {
        const BufferRegion region = frame->JointRegion();
        REQUIRE((static_cast<u64>(offset) + count) * kJointMatrixBytes <= region.size);
        REQUIRE(device->PeekBuffer(region.buffer, region.offset + static_cast<u64>(offset) * kJointMatrixBytes, out,
                                   static_cast<u64>(count) * kJointMatrixBytes));
    }
    RenderObjectDesc Cube(Vec3 at, u32 flags = 0) const
    {
        RenderObjectDesc od;
        od.mesh = &cube;
        od.material = plain.index;
        od.transform = ModelMatrix(at, 1.0f, 0.0f);
        od.flags = flags;
        return od;
    }
};

// The eye at the origin looks along -z.
Frustum Eye()
{
    Camera cam = MakeLookAtCamera(Vec3(0, 0, 0), Vec3(0, 0, -1), Vec3(0, 1, 0));
    cam.aspect = 1.0f;
    return Frustum::FromViewProjection(cam.ViewProjection());
}

// A sun straight above, over `radius` around `center`.
ShadowView SunOver(Vec3 center, f32 radius)
{
    SunViewDesc d;
    d.to_light = Vec3(0, 1, 0);
    d.sphere.center = center;
    d.sphere.radius = radius;
    d.tile_size = 1024;
    return SunShadowView(d);
}

Vec3 PlaceOf(const ObjectData& data)
{
    return Vec3(data.world.col[3].x, data.world.col[3].y, data.world.col[3].z);
}

struct Quiet
{
    bool was = LogRender.Enabled();
    Quiet() { LogRender.SetEnabled(false); }
    ~Quiet() { LogRender.SetEnabled(was); }
};

}  // namespace

TEST_CASE("An object behind the camera casts, with a record of its own beside the drawn ones", "[renderer][shadows]")
{
    CasterRig rig;
    RenderScene scene(RenderSceneDesc{});
    scene.AddObject(rig.Cube(Vec3(0, 0, 5)));    // behind the eye
    scene.AddObject(rig.Cube(Vec3(0, 0, -5)));   // seen
    scene.AddObject(rig.Cube(Vec3(0, 40, -5)));  // above the picture, between the sun and what is seen
    const ShadowView views[] = {SunOver(Vec3(0, 0, 0), 20.0f)};
    rig.Frame(scene, Eye(), Span<const ShadowView>(views, 1));

    REQUIRE(rig.gbuffer->Stats().drawn_objects == 1);
    const Span<const ShadowCaster> casters = rig.casters->Casters();
    REQUIRE(casters.Size() == 3);
    for (u32 i = 0; i < 3; ++i)
    {
        CHECK(casters[i].slot == i);
        CHECK(casters[i].joint_offset == kNoJoints);
        CHECK(casters[i].morph_job == kNoMorphJob);
        CHECK(casters[i].material.index == rig.plain.index);
    }
    CHECK(casters[1].record == 0);  // the G-buffer's
    CHECK(casters[0].record == rig.frame->FirstCasterRecord());
    CHECK(casters[2].record == rig.frame->FirstCasterRecord() + 1);
    CHECK(PlaceOf(rig.Record(casters[0].record)) == Vec3(0, 0, 5));
    CHECK(PlaceOf(rig.Record(casters[1].record)) == Vec3(0, 0, -5));
    CHECK(PlaceOf(rig.Record(casters[2].record)) == Vec3(0, 40, -5));
    CHECK(rig.casters->Stats().shared == 1);
    CHECK(rig.casters->Stats().written == 2);
    CHECK(rig.device->ErrorCount() == 0);

    // The next frame starts again.
    rig.Frame(scene, Eye(), Span<const ShadowView>(views, 1));
    CHECK(rig.frame->CastersWritten() == 2);
    CHECK(rig.casters->Casters()[0].record == rig.frame->FirstCasterRecord());
    CHECK(PlaceOf(rig.Record(rig.casters->Casters()[0].record)) == Vec3(0, 0, 5));

    // New buffers after a reset have the same room.
    rig.frame->Release();
    REQUIRE(rig.frame->Recreate(rig.device.Get()));
    rig.Frame(scene, Eye(), Span<const ShadowView>(views, 1));
    CHECK(rig.casters->Stats().written == 2);
    CHECK(PlaceOf(rig.Record(rig.casters->Casters()[2].record)) == Vec3(0, 40, -5));
    CHECK(rig.device->ErrorCount() == 0);
}

TEST_CASE("An object has one record however many views see it, and a view lists only its own", "[renderer][shadows]")
{
    CasterRig rig;
    RenderScene scene(RenderSceneDesc{});
    scene.AddObject(rig.Cube(Vec3(100, 0, 5)));
    scene.AddObject(rig.Cube(Vec3(0, 0, -5)));
    scene.AddObject(rig.Cube(Vec3(0, 0, 5)));
    const ShadowView views[] = {SunOver(Vec3(0, 0, 0), 20.0f), SunOver(Vec3(100, 0, 0), 20.0f),
                                SunOver(Vec3(0, 0, -5), 3.0f), SunOver(Vec3(0, 300, 0), 1.0f),
                                SunOver(Vec3(0, 0, 0), 200.0f)};
    rig.Frame(scene, Eye(), Span<const ShadowView>(views, 5));

    const Span<const ShadowCaster> casters = rig.casters->Casters();
    REQUIRE(casters.Size() == 3);
    CHECK(rig.frame->CastersWritten() == 2);
    auto lists = [&](u32 view, InitializerList<u32> slots)
    {
        const Span<const u32> in = rig.casters->InView(view);
        REQUIRE(in.Size() == slots.size());
        usize i = 0;
        for (const u32 slot : slots)
        {
            CHECK(casters[in[i++]].slot == slot);
        }
    };
    lists(0, {1, 2});
    lists(1, {0});
    lists(2, {1});
    lists(3, {});
    lists(4, {0, 1, 2});
    CHECK(rig.casters->Stats().view_casters == 7);

    // The order of the views changes no record.
    const ShadowView reversed[] = {views[4], views[3], views[2], views[1], views[0]};
    Array<u32, 3> records = {casters[0].record, casters[1].record, casters[2].record};
    rig.Frame(scene, Eye(), Span<const ShadowView>(reversed, 5));
    for (u32 i = 0; i < 3; ++i)
    {
        CHECK(rig.casters->Casters()[i].record == records[i]);
    }
    // No view: no caster.
    rig.Frame(scene, Eye(), Span<const ShadowView>());
    CHECK(rig.casters->Casters().Size() == 0);
    CHECK(rig.frame->CastersWritten() == 0);
}

TEST_CASE("What cannot or must not cast is left out and counted", "[renderer][shadows]")
{
    CasterRig rig;
    MeshData data;
    REQUIRE(MakeCubeMesh(1.0f, &data) == nullptr);
    GpuMesh unprepared, colored_cube;
    REQUIRE(unprepared.Create(rig.device.Get(), data, "unprepared"));
    MeshData colored;
    const u8 grey[4] = {128, 128, 128, 255};
    REQUIRE(MakeUniformColoredMesh(data, grey, &colored) == nullptr);
    REQUIRE(colored_cube.Create(rig.device.Get(), colored, "colored"));
    rig.MakeReady(&colored_cube);
    // A template that blends, of the G-buffer's shaders.
    MaterialTemplateDesc blend;
    ReflectionError error;
    const PermutationModule* vertex = FindPermutation(shaders::kGbufferVertPermutations, PermutationKey{}, &error);
    REQUIRE(vertex != nullptr);
    blend.name = "glass";
    blend.vertex = *vertex;
    blend.fragment_permutations = &shaders::kGbufferFragPermutations;
    blend.state.alpha_blend = true;
    const TemplateId glass_template = rig.sys->CreateTemplate(blend);
    REQUIRE(glass_template.IsValid());
    const MaterialId glass = rig.sys->CreateMaterial(glass_template, PermutationKey{}, "glass");
    REQUIRE(glass.IsValid());
    CHECK(rig.sys->IsBlended(glass));
    CHECK_FALSE(rig.sys->IsBlended(rig.plain));

    const Vec3 behind(0, 0, 5);
    RenderScene scene(RenderSceneDesc{});
    scene.AddObject(rig.Cube(behind, ObjectFlags::kHidden));
    scene.AddObject(rig.Cube(behind, ObjectFlags::kNoShadow));
    scene.AddObject(rig.Cube(behind, ObjectFlags::kShadowOnly));
    scene.AddObject(rig.Cube(Vec3(0, 0, -5), ObjectFlags::kShadowOnly));  // in front of the eye, still not drawn
    scene.AddObject(rig.Cube(Vec3(0, 0, -5), ObjectFlags::kNoShadow));
    RenderObjectDesc od = rig.Cube(behind);
    od.mesh = &unprepared;
    scene.AddObject(od);
    od = rig.Cube(behind);
    od.material = 77;
    scene.AddObject(od);
    od = rig.Cube(behind);
    od.mesh = &colored_cube;  // its material reads no colors
    scene.AddObject(od);
    od = rig.Cube(behind);
    od.material = glass.index;
    scene.AddObject(od);
    const ShadowView views[] = {SunOver(Vec3(0, 0, 0), 20.0f), SunOver(Vec3(0, 0, 0), 30.0f)};
    rig.Frame(scene, Eye(), Span<const ShadowView>(views, 2));

    CHECK(rig.gbuffer->Stats().drawn_objects == 1);
    REQUIRE(rig.casters->Casters().Size() == 2);
    CHECK(rig.casters->Casters()[0].slot == 2);
    CHECK(rig.casters->Casters()[1].slot == 3);
    CHECK(rig.casters->Stats().refused == 3);  // each once, though two views see it
    CHECK(rig.casters->Stats().blended == 1);
    CHECK(rig.casters->Stats().records_dropped == 0);
    CHECK(rig.casters->InView(1).Size() == 2);
}

TEST_CASE("Without the room casters are dropped and counted, and no drawn object", "[renderer][shadows]")
{
    Room room;
    room.objects = 4;
    room.casters = 3;
    CasterRig rig(room);
    RenderScene scene(RenderSceneDesc{});
    for (u32 i = 0; i < 10; ++i)
    {
        scene.AddObject(rig.Cube(Vec3(static_cast<f32>(i / 2) * 0.1f, 0, i % 2 == 0 && i < 8 ? -5.0f : 5.0f)));
    }
    const ShadowView views[] = {SunOver(Vec3(0, 0, 0), 20.0f)};
    const Quiet quiet;
    rig.Frame(scene, Eye(), Span<const ShadowView>(views, 1));
    CHECK(rig.gbuffer->Stats().drawn_objects == 4);
    CHECK(rig.gbuffer->Stats().rejected == 0);
    const ShadowCasterStats& s = rig.casters->Stats();
    CHECK(s.shared == 4);
    CHECK(s.written == 3);
    CHECK(s.records_dropped == 3);
    REQUIRE(rig.casters->Casters().Size() == 7);
    CHECK(rig.casters->InView(0).Size() == 7);
    CHECK(rig.casters->Casters()[6].slot == 6);  // the highest slots are the ones left out: 7, 8 and 9
    for (const ShadowCaster& c : rig.casters->Casters())
    {
        CHECK(PlaceOf(rig.Record(c.record)).z == (c.slot % 2 == 0 ? -5.0f : 5.0f));
    }
    CHECK(rig.device->ErrorCount() == 0);

    // A full buffer says so and writes nothing.
    rig.device->BeginFrame();
    rig.frame->BeginFrame(rig.number++);
    const RenderObject& any = scene.ObjectAt(0);
    for (u32 i = 0; i < 3; ++i)
    {
        CHECK(rig.frame->WriteCaster(any) == rig.frame->FirstCasterRecord() + i);
    }
    CHECK(rig.frame->WriteCaster(any) == kNoRecord);
    CHECK(rig.frame->CastersWritten() == 3);
    rig.frame->Flush();
    rig.device->EndFrame();

    // Frame resources without room for casters still share what is drawn.
    room.casters = 0;
    room.caster_joints = 0;
    CasterRig none(room);
    RenderScene small(RenderSceneDesc{});
    small.AddObject(none.Cube(Vec3(0, 0, -5)));
    small.AddObject(none.Cube(Vec3(0, 0, 5)));
    none.Frame(small, Eye(), Span<const ShadowView>(views, 1));
    CHECK(none.casters->Casters().Size() == 1);
    CHECK(none.casters->Stats().records_dropped == 1);
}

TEST_CASE("On a device that reads the object index stream, no caster is past its end", "[renderer][shadows][dxil]")
{
    rhi::NullDeviceOptions d3d12;
    d3d12.caps.shader_format = rhi::ShaderFormat::Dxil;
    d3d12.caps.object_index_stream = true;
    // The first caster's record is two or three below the stream's end.
    Room room;
    room.objects = (kObjectIndexStreamEntries - 2 - 1 - FrameResources::kMaxMovingSets) / 2;
    room.casters = 8;
    for (int k = 0; k < 2; ++k)
    {
        const bool stream = k == 1;
        CasterRig rig(room, stream ? d3d12 : rhi::NullDeviceOptions());
        RenderScene scene(RenderSceneDesc{});
        for (u32 i = 0; i < 5; ++i)
        {
            scene.AddObject(rig.Cube(Vec3(static_cast<f32>(i), 0, 5)));
        }
        const u32 first = rig.frame->FirstCasterRecord();
        REQUIRE(first < kObjectIndexStreamEntries);
        const u32 fit = kObjectIndexStreamEntries - first;
        REQUIRE(fit < 5);
        const ShadowView views[] = {SunOver(Vec3(0, 0, 0), 20.0f)};
        const Quiet quiet;
        // The camera's pass is left out: it takes fewer objects than this on such a device.
        rig.device->BeginFrame();
        rig.sys->BeginFrame(0);
        rig.frame->BeginFrame(0);
        rig.casters->Gather(scene, Span<const ShadowView>(views, 1), nullptr);
        rig.frame->Flush();
        rig.device->EndFrame();
        CHECK(rig.casters->Casters().Size() == (stream ? fit : 5u));
        CHECK(rig.casters->Stats().records_dropped == (stream ? 5u - fit : 0u));
    }
}

TEST_CASE("A skinned caster out of view has its palette, written once for an entity", "[renderer][shadows][skinning]")
{
    Room room;
    room.joints = 4;
    room.caster_joints = 4;
    CasterRig rig(room);
    MeshData data;
    REQUIRE(MakePlaneMesh(4.0f, 1.0f, 4, 1, &data) == nullptr);
    Vector<u8> skin;
    skin.Resize(static_cast<usize>(data.VertexCount()) * kSkinVertexBytes);
    MemSet(skin.Data(), 0, skin.Size());
    for (u32 i = 0; i < data.VertexCount(); ++i)
    {
        u8* e = skin.Data() + static_cast<usize>(i) * kSkinVertexBytes;
        e[0] = static_cast<u8>(i % 2);
        e[4] = 255;
    }
    REQUIRE(data.SetSkin(skin.Data(), 2) == nullptr);
    GpuMesh ribbon;
    REQUIRE(ribbon.Create(rig.device.Get(), data, "ribbon"));
    rig.MakeReady(&ribbon);
    GBufferOptions options;
    options.skinned = true;
    const MaterialId skinned = CreateGBufferMaterial(rig.sys.Get(), rig.templates, options, "skinned");
    REQUIRE(skinned.IsValid());
    f32 palettes[4][24] = {};
    for (u32 p = 0; p < 4; ++p)
    {
        for (u32 j = 0; j < 2; ++j)
        {
            f32* m = palettes[p] + j * 12;
            m[0] = m[5] = m[10] = 1.0f;
            m[3] = static_cast<f32>(p) * 0.25f;
        }
    }
    auto add = [&](RenderScene* scene, u32 palette, f32 z, u32 joints)
    {
        RenderObjectDesc od;
        od.mesh = &ribbon;
        od.material = skinned.index;
        od.transform = ModelMatrix(Vec3(0, 0, z), 1.0f, 0.0f);
        od.joint_matrices = joints != 0 ? palettes[palette] : nullptr;
        od.joint_count = joints;
        REQUIRE(scene->AddObject(od).IsValid());
    };
    const ShadowView views[] = {SunOver(Vec3(0, 0, 0), 30.0f)};
    {
        RenderScene scene(RenderSceneDesc{});
        add(&scene, 0, -5.0f, 2);  // seen
        add(&scene, 0, 5.0f, 2);   // the same entity's other half, out of view: the seen one's palette
        add(&scene, 1, 5.0f, 2);
        add(&scene, 1, 6.0f, 2);
        add(&scene, 2, 7.0f, 2);
        rig.Frame(scene, Eye(), Span<const ShadowView>(views, 1));
        const Span<const ShadowCaster> c = rig.casters->Casters();
        REQUIRE(c.Size() == 5);
        CHECK(rig.gbuffer->Stats().drawn_objects == 1);
        CHECK(c[0].joint_offset == 0);
        CHECK(c[1].joint_offset == 0);
        CHECK(c[2].joint_offset == rig.frame->MaxJointMatrices());
        CHECK(c[3].joint_offset == c[2].joint_offset);
        CHECK(c[4].joint_offset == c[2].joint_offset + 2);
        CHECK(rig.frame->CasterJointsWritten() == 4);
        for (const ShadowCaster& caster : c)
        {
            const f32 want = caster.slot < 2 ? 0.0f : (caster.slot < 4 ? 0.25f : 0.5f);
            f32 joints[24] = {};
            rig.Joints(caster.joint_offset, joints, 2);
            CHECK(joints[3] == want);
            CHECK(joints[15] == want);
            // The record names the palette, as a drawn object's does.
            CHECK(rig.Record(caster.record).normal.col[3].x == static_cast<f32>(caster.joint_offset));
        }
    }
    {
        // A palette without the room, and objects without a whole palette.
        RenderScene scene(RenderSceneDesc{});
        add(&scene, 0, 5.0f, 2);
        add(&scene, 1, 5.0f, 2);
        add(&scene, 2, 5.0f, 2);
        add(&scene, 3, 5.0f, 1);
        add(&scene, 3, 5.0f, 0);
        const Quiet quiet;
        rig.Frame(scene, Eye(), Span<const ShadowView>(views, 1));
        CHECK(rig.casters->Casters().Size() == 2);
        CHECK(rig.casters->Stats().joints_dropped == 1);
        CHECK(rig.casters->Stats().refused == 2);
        CHECK(rig.frame->CastersWritten() == 2);
    }
    CHECK(rig.device->ErrorCount() == 0);
}

TEST_CASE("A morphed caster shares the drawn object's job, and out of view it gets one", "[renderer][shadows]")
{
    CasterRig rig;
    MeshData data;
    REQUIRE(MakeCubeMesh(1.0f, &data) == nullptr);
    MeshGeometry geometry = data.CopyGeometry();
    REQUIRE(geometry.bytes.Get() != nullptr);
    const ByteSpan region = geometry.bytes->Bytes();
    const usize at = (region.Size() + 15) / 16 * 16;
    Vector<byte> bytes;
    bytes.Resize(at + kMorphDeltaBytes);
    MemSet(bytes.Data(), 0, bytes.Size());
    MemCopy(bytes.Data(), region.Data(), region.Size());
    geometry.bytes = MakeShared<OwnedBytes>(Move(bytes));
    geometry.morph_delta_offset = at;
    geometry.morph_delta_count = 1;
    geometry.morph_target_count = 1;
    geometry.morph_targets[0].delta_count = 1;
    REQUIRE(geometry.Validate() == nullptr);
    GpuMesh morphed;
    REQUIRE(morphed.CreateFromGeometry(rig.device.Get(), geometry, nullptr, "morphed"));
    rig.MakeReady(&morphed);

    const f32 weights[3] = {0.5f, 0.25f, 0.0f};
    RenderScene scene(RenderSceneDesc{});
    auto add = [&](const f32* weight, f32 z)
    {
        RenderObjectDesc od = rig.Cube(Vec3(0, 0, z));
        od.mesh = &morphed;
        od.morph_weights = weight;
        od.morph_weight_count = 1;
        scene.AddObject(od);
    };
    add(&weights[0], -5.0f);  // seen
    add(&weights[0], 5.0f);   // the same entity, out of view
    add(&weights[1], 5.0f);
    add(&weights[1], 6.0f);
    add(&weights[2], 6.0f);  // the base shape
    const ShadowView views[] = {SunOver(Vec3(0, 0, 0), 30.0f)};
    rig.Frame(scene, Eye(), Span<const ShadowView>(views, 1));
    const Span<const ShadowCaster> c = rig.casters->Casters();
    REQUIRE(c.Size() == 5);
    REQUIRE(c[0].morph_job != kNoMorphJob);
    CHECK(rig.gbuffer->DrawnAt(0).morph_job == c[0].morph_job);
    CHECK(c[1].morph_job == c[0].morph_job);
    REQUIRE(c[2].morph_job != kNoMorphJob);
    CHECK(c[2].morph_job != c[0].morph_job);
    CHECK(c[3].morph_job == c[2].morph_job);
    CHECK(c[4].morph_job == kNoMorphJob);
    CHECK(rig.gbuffer->Stats().morphed_objects == 2);
}

namespace
{

// Cubes 10 m apart along x, from 0 to 10 * (count - 1), a chunk for every 100 m.
InstanceSetPtr Row(u32 count)
{
    InstanceSetDesc desc;
    desc.key_cell_size = 100.0;
    InstanceSetPtr set = InstanceSet::Create(desc);
    REQUIRE(set.Get() != nullptr);
    for (u32 i = 0; i < count; ++i)
    {
        InstanceTransform t;
        t.position = Vec3d(10.0 * static_cast<f64>(i), 0.0, 0.0);
        REQUIRE(set->Add(t, nullptr, nullptr) == InstanceStatus::Ok);
    }
    return set;
}

}  // namespace

TEST_CASE("Each view culls the instanced sets by chunk and writes what it sees", "[renderer][shadows][instancing]")
{
    CasterRig rig;
    GBufferOptions options;
    options.instanced = true;
    const MaterialId material = CreateGBufferMaterial(rig.sys.Get(), rig.templates, options, "instanced");
    InstancedObject object;
    object.set = Row(1000);
    object.mesh = &rig.cube;
    object.material = material.index;
    RenderScene scene(RenderSceneDesc{});
    scene.AddInstanced(object);
    object.flags = ObjectFlags::kNoShadow;
    scene.AddInstanced(object);
    object.flags = ObjectFlags::kHidden;
    scene.AddInstanced(object);
    const u32 chunks = object.set->ChunkCount();
    REQUIRE(chunks >= 3);

    const ShadowView views[] = {SunOver(Vec3(0, 0, 0), 25.0f), SunOver(Vec3(5000, 0, 0), 25.0f),
                                SunOver(Vec3(0, 0, 900), 5.0f)};
    rig.Frame(scene, Eye(), Span<const ShadowView>(views, 3));
    const ShadowCasterStats stats = rig.casters->Stats();
    // Only the set that casts is looked at, one box for each chunk and view.
    CHECK(stats.instance_chunks_tested == 3 * chunks);
    CHECK(stats.instance_draws == 2);
    CHECK(stats.instances_dropped == 0);
    REQUIRE(rig.casters->InstancesInView(0).Size() == 1);
    REQUIRE(rig.casters->InstancesInView(1).Size() == 1);
    CHECK(rig.casters->InstancesInView(2).Size() == 0);
    const ShadowInstances near = rig.casters->InstancesInView(0)[0];
    const ShadowInstances far = rig.casters->InstancesInView(1)[0];
    CHECK(near.MeshIn(scene) == &rig.cube);
    CHECK(near.tree_mesh == kNoTreeMeshSlot);
    CHECK(near.material.index == material.index);
    CHECK(near.count < 40);  // the few in the view, not the thousand
    CHECK(far.count < 40);
    CHECK(far.first == near.first + near.count);
    CHECK(stats.instances == near.count + far.count);
    CHECK(rig.device->ErrorCount() == 0);

    // The distance limit is measured from the camera, not from the light: nothing far from the eye casts.
    object.flags = 0;
    object.max_distance = 100.0f;
    RenderScene limited(RenderSceneDesc{});
    limited.AddInstanced(object);
    rig.Frame(limited, Eye(), Span<const ShadowView>(views, 3));
    CHECK(rig.casters->InstancesInView(0).Size() == 1);
    CHECK(rig.casters->InstancesInView(1).Size() == 0);
}

TEST_CASE("Shadow instances take the room the camera left, and the rest are counted", "[renderer][shadows][instancing]")
{
    Quiet quiet;
    Room room;
    room.instances = 64;
    CasterRig rig(room);
    GBufferOptions options;
    options.instanced = true;
    InstancedObject object;
    object.set = Row(50);
    object.mesh = &rig.cube;
    object.material = CreateGBufferMaterial(rig.sys.Get(), rig.templates, options, "instanced").index;
    RenderScene scene(RenderSceneDesc{});
    scene.AddInstanced(object);
    const ShadowView views[] = {SunOver(Vec3(250, 0, 0), 400.0f)};
    Camera cam = MakeLookAtCamera(Vec3(250, 0, 200), Vec3(250, 0, 0), Vec3(0, 1, 0));
    cam.aspect = 1.0f;
    cam.far_plane = 1000.0f;
    rig.Frame(scene, Frustum::FromViewProjection(cam.ViewProjection()), Span<const ShadowView>(views, 1));
    const u32 seen = rig.gbuffer->Stats().instances_visible;
    REQUIRE(seen > 14);
    CHECK(rig.casters->Stats().instances == 64 - seen);
    CHECK(rig.casters->Stats().instances_dropped == 50 - (64 - seen));
    CHECK(rig.frame->InstancesWritten() <= 64);
    CHECK(rig.device->ErrorCount() == 0);
}

TEST_CASE("A mesh that stands off its origin casts while any of it is in view", "[renderer][shadows][instancing]")
{
    CasterRig rig;
    // The cube, moved 5 m along +x.
    MeshData cube;
    REQUIRE(MakeCubeMesh(1.0f, &cube) == nullptr);
    Vector<u8> vertices;
    vertices.Resize(static_cast<usize>(cube.VertexBytes()));
    MemCopy(vertices.Data(), cube.Vertices(), vertices.Size());
    for (u32 v = 0; v < cube.VertexCount(); ++v)
    {
        u8* at = vertices.Data() + static_cast<usize>(v) * cube.Layout().stride + cube.PositionOffset();
        f32 x = 0.0f;
        MemCopy(&x, at, sizeof(x));
        x += 5.0f;
        MemCopy(at, &x, sizeof(x));
    }
    MeshData moved;
    REQUIRE(moved.Set(cube.Layout(), cube.PositionOffset(), vertices.Data(), cube.VertexCount(), cube.IndexFormat(),
                      cube.Indices(), cube.IndexCount()) == nullptr);
    GpuMesh mesh;
    REQUIRE(mesh.Create(rig.device.Get(), moved, "moved cube"));
    rig.MakeReady(&mesh);
    GBufferOptions options;
    options.instanced = true;
    InstancedObject object;
    object.set = Row(1);  // the instance's origin at 0, its mesh from 4.5 to 5.5
    object.mesh = &mesh;
    object.material = CreateGBufferMaterial(rig.sys.Get(), rig.templates, options, "instanced").index;
    RenderScene scene(RenderSceneDesc{});
    scene.AddInstanced(object);
    const ShadowView views[] = {SunOver(Vec3(6, 0, 0), 1.0f)};
    rig.Frame(scene, Eye(), Span<const ShadowView>(views, 1));
    CHECK(rig.casters->InstancesInView(0).Size() == 1);
}
