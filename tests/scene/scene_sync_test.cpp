#include <catch2/catch_test_macros.hpp>

#include "animation/components.h"
#include "containers/shared_ptr.h"
#include "containers/vector.h"
#include "cstr/mem_ops.h"
#include "ecs/schedule.h"
#include "ecs/transform.h"
#include "renderer/mesh.h"
#include "renderer/render_scene.h"
#include "rhi/null/null_device.h"
#include "lang/limits.h"
#include "scene/render_sync.h"
#include "scene/transform_history.h"

using namespace vse;
using scene::ActiveCamera;
using scene::CameraOutput;
using scene::Hidden;
using scene::LightSource;
using scene::MakeCameraSystem;
using scene::MakeRenderSyncSystem;
using scene::MeshRenderer;
using scene::NoShadow;
using scene::RenderHandle;
using scene::SceneLink;
using scene::SceneSyncReport;
using scene::ShadowOnly;

namespace
{

ecs::LocalTransform At(f32 x, f32 y, f32 z)
{
    ecs::LocalTransform t;
    t.position = Vec3(x, y, z);
    return t;
}

// A world, a null device, a render scene and the frame: transforms, then the camera and the render sync in the render
// stage.
struct Rig
{
    rhi::NullDevicePtr device = rhi::CreateNullDevice();
    renderer::RenderScene render_scene;
    ecs::World world;
    ecs::Schedule schedule;
    renderer::GpuMeshPtr cube;
    renderer::GpuMeshPtr sphere;

    explicit Rig(u32 max_objects = 1024, u32 max_lights = 64) : render_scene(MakeDesc(max_objects, max_lights))
    {
        renderer::MeshData data;
        REQUIRE(renderer::MakeCubeMesh(1.0f, &data) == nullptr);
        cube = MakeShared<renderer::GpuMesh>();
        REQUIRE(cube->Create(device.Get(), data, "cube"));
        renderer::MeshData round;
        REQUIRE(renderer::MakeSphereMesh(1.0f, 8, 4, &round) == nullptr);
        sphere = MakeShared<renderer::GpuMesh>();
        REQUIRE(sphere->Create(device.Get(), round, "sphere"));
        world.SetResource(ecs::TransformReport{});
        world.SetResource(SceneLink{&render_scene});
        world.SetResource(SceneSyncReport{});
        world.SetResource(ActiveCamera{});
        world.SetResource(CameraOutput{});
        schedule.Add(ecs::MakeTransformSystem("transforms"));
        schedule.Add(MakeCameraSystem("camera").InStage(ecs::kRender));
        schedule.Add(MakeRenderSyncSystem("render_sync").InStage(ecs::kRender));
        REQUIRE(schedule.Build().ok);
    }
    static renderer::RenderSceneDesc MakeDesc(u32 objects, u32 lights)
    {
        renderer::RenderSceneDesc d;
        d.max_objects = objects;
        d.max_lights = lights;
        return d;
    }
    void Frame() { schedule.Run(world, 0.016f); }
    const SceneSyncReport& Report() { return world.Resource<SceneSyncReport>(); }
    ecs::Entity Spawn(f32 x, f32 y, f32 z, const renderer::GpuMeshPtr& mesh, u32 material = 0)
    {
        MeshRenderer mr;
        mr.mesh = mesh;
        mr.material = material;
        return world.Create(At(x, y, z), ecs::WorldTransform{}, mr);
    }
    // The object an entity is mirrored as (null when it has none).
    const renderer::RenderObject* ObjectOf(ecs::Entity e)
    {
        const RenderHandle* handle = world.Get<RenderHandle>(e);
        return handle == nullptr ? nullptr : render_scene.FindObject(handle->object);
    }
};

}  // namespace

TEST_CASE("Scene sync: N entities add N objects with the entities' matrices", "[scene]")
{
    Rig rig;
    Vector<ecs::Entity> ids;
    for (u32 i = 0; i < 50; ++i)
    {
        ids.Push(rig.Spawn(static_cast<f32>(i), 2.0f, 3.0f, rig.cube, i));
    }
    rig.Frame();
    rig.Frame();
    CHECK(rig.render_scene.ObjectCount() == 50);
    CHECK(rig.Report().objects_added == 50);
    for (u32 i = 0; i < 50; ++i)
    {
        const renderer::RenderObject* object = rig.ObjectOf(ids[i]);
        REQUIRE(object != nullptr);
        CHECK(object->transform.col[3].x == static_cast<f32>(i));
        CHECK(object->transform.col[3].y == 2.0f);
        CHECK(object->material == i);
        CHECK(object->mesh == rig.cube.Get());
    }
}

TEST_CASE("Scene sync: moving a parent moves its subtree's objects, calling SetTransform only for the changed",
          "[scene]")
{
    Rig rig;
    const ecs::Entity parent = rig.Spawn(10, 0, 0, rig.cube);
    const ecs::Entity kid = rig.Spawn(1, 0, 0, rig.cube);
    const ecs::Entity grandkid = rig.Spawn(0, 1, 0, rig.cube);
    const ecs::Entity other = rig.Spawn(50, 0, 0, rig.cube);
    REQUIRE(ecs::SetParent(rig.world, kid, parent) == ecs::HierarchyStatus::Ok);
    REQUIRE(ecs::SetParent(rig.world, grandkid, kid) == ecs::HierarchyStatus::Ok);
    rig.Frame();
    rig.Frame();
    rig.Frame();
    CHECK(rig.ObjectOf(grandkid)->transform.col[3].x == 11.0f);
    const u64 sets = rig.Report().transforms_set;
    rig.world.Get<ecs::LocalTransform>(parent)->position = Vec3(20, 0, 0);
    rig.Frame();
    CHECK(rig.ObjectOf(parent)->transform.col[3].x == 20.0f);
    CHECK(rig.ObjectOf(kid)->transform.col[3].x == 21.0f);
    CHECK(rig.ObjectOf(grandkid)->transform.col[3].x == 21.0f);
    CHECK(rig.ObjectOf(other)->transform.col[3].x == 50.0f);
    CHECK(rig.Report().transforms_set - sets == 3);  // the subtree, not the other entity
}

TEST_CASE("Scene sync: destroying an entity removes its object and its light", "[scene]")
{
    Rig rig;
    const ecs::Entity mesh_entity = rig.Spawn(0, 0, 0, rig.cube);
    LightSource light;
    const ecs::Entity light_entity = rig.world.Create(At(1, 2, 3), ecs::WorldTransform{}, light);
    rig.Frame();
    rig.Frame();
    CHECK(rig.render_scene.ObjectCount() == 1);
    CHECK(rig.render_scene.LightCount() == 1);
    rig.world.Destroy(mesh_entity);
    rig.world.Destroy(light_entity);
    rig.Frame();
    CHECK(rig.render_scene.ObjectCount() == 0);
    CHECK(rig.render_scene.LightCount() == 0);
    CHECK(rig.Report().objects_removed == 1);
    CHECK(rig.Report().lights_removed == 1);
    rig.Frame();
    rig.Frame();
    CHECK(rig.Report().objects_removed == 1);  // the removal log is not replayed
}

TEST_CASE("Scene sync: an entity destroyed in the frame it was mirrored does not leak its object", "[scene]")
{
    Rig rig;
    const ecs::Entity e = rig.Spawn(0, 0, 0, rig.cube);
    // Another system of the same stage destroys the entity: its command applies after the sync's own handle command was
    // recorded.
    rig.schedule.~Schedule();
    new (&rig.schedule) ecs::Schedule();
    rig.schedule.Add(ecs::MakeTransformSystem("transforms"));
    rig.schedule.Add(MakeRenderSyncSystem("render_sync").InStage(ecs::kRender));
    rig.schedule.Add(ecs::MakeSystem("killer", [e](ecs::SystemContext& context) { context.Commands().Destroy(e); })
                         .InStage(ecs::kRender));
    REQUIRE(rig.schedule.Build().ok);
    rig.Frame();
    rig.Frame();
    rig.Frame();
    CHECK(rig.render_scene.ObjectCount() == 0);
}

TEST_CASE("Scene sync: removing the MeshRenderer removes the object", "[scene]")
{
    Rig rig;
    const ecs::Entity e = rig.Spawn(0, 0, 0, rig.cube);
    rig.Frame();
    rig.Frame();
    REQUIRE(rig.render_scene.ObjectCount() == 1);
    rig.world.Remove<MeshRenderer>(e);
    rig.Frame();
    rig.Frame();
    CHECK(rig.render_scene.ObjectCount() == 0);
    CHECK(rig.world.Exists(e));
    // Giving it a renderer again mirrors it again.
    MeshRenderer mr;
    mr.mesh = rig.cube;
    rig.world.Add<MeshRenderer>(e, mr);
    rig.Frame();
    rig.Frame();
    CHECK(rig.render_scene.ObjectCount() == 1);
}

TEST_CASE("Scene sync: swapping the mesh or material re-adds the object", "[scene]")
{
    Rig rig;
    const ecs::Entity e = rig.Spawn(4, 0, 0, rig.cube, 1);
    rig.Frame();
    rig.Frame();
    CHECK(rig.ObjectOf(e)->mesh == rig.cube.Get());
    rig.world.Get<MeshRenderer>(e)->mesh = rig.sphere;
    rig.Frame();
    REQUIRE(rig.ObjectOf(e) != nullptr);
    CHECK(rig.ObjectOf(e)->mesh == rig.sphere.Get());
    CHECK(rig.ObjectOf(e)->transform.col[3].x == 4.0f);
    CHECK(rig.render_scene.ObjectCount() == 1);
    CHECK(rig.Report().readded == 1);
    rig.world.Get<MeshRenderer>(e)->material = 9;
    rig.Frame();
    CHECK(rig.ObjectOf(e)->material == 9);
    CHECK(rig.Report().readded == 2);
}

TEST_CASE("Scene sync: the Hidden tag sets and clears the hidden flag", "[scene]")
{
    Rig rig;
    const ecs::Entity e = rig.Spawn(0, 0, 0, rig.cube);
    const ecs::Entity born_hidden = rig.world.Create(At(0, 0, 0), ecs::WorldTransform{}, MeshRenderer{rig.cube, 0, 0},
                                                     Hidden{});
    rig.Frame();
    rig.Frame();
    CHECK((rig.ObjectOf(e)->flags & renderer::ObjectFlags::kHidden) == 0);
    CHECK((rig.ObjectOf(born_hidden)->flags & renderer::ObjectFlags::kHidden) != 0);
    rig.world.Add<Hidden>(e, Hidden{});
    rig.Frame();
    CHECK((rig.ObjectOf(e)->flags & renderer::ObjectFlags::kHidden) != 0);
    rig.world.Remove<Hidden>(e);
    rig.Frame();
    CHECK((rig.ObjectOf(e)->flags & renderer::ObjectFlags::kHidden) == 0);
    rig.world.Remove<Hidden>(born_hidden);
    rig.Frame();
    CHECK((rig.ObjectOf(born_hidden)->flags & renderer::ObjectFlags::kHidden) == 0);
}

TEST_CASE("Scene sync: the shadow tags set and clear their flags, with Hidden and on their own", "[scene]")
{
    using namespace renderer::ObjectFlags;
    Rig rig;
    const ecs::Entity e = rig.Spawn(0, 0, 0, rig.cube);
    const ecs::Entity born = rig.world.Create(At(0, 0, 0), ecs::WorldTransform{}, MeshRenderer{rig.cube, 0, 0},
                                              ShadowOnly{});
    rig.Frame();
    rig.Frame();
    CHECK(rig.ObjectOf(e)->flags == 0);
    CHECK(rig.ObjectOf(born)->flags == kShadowOnly);
    rig.world.Add<NoShadow>(e, NoShadow{});
    rig.Frame();
    CHECK(rig.ObjectOf(e)->flags == kNoShadow);
    rig.world.Add<Hidden>(e, Hidden{});
    rig.Frame();
    CHECK(rig.ObjectOf(e)->flags == (kNoShadow | kHidden));
    rig.world.Remove<NoShadow>(e);
    rig.world.Add<ShadowOnly>(e, ShadowOnly{});
    rig.Frame();
    CHECK(rig.ObjectOf(e)->flags == (kShadowOnly | kHidden));
    rig.world.Remove<Hidden>(e);
    rig.world.Remove<ShadowOnly>(e);
    rig.world.Remove<ShadowOnly>(born);
    rig.Frame();
    CHECK(rig.ObjectOf(e)->flags == 0);
    CHECK(rig.ObjectOf(born)->flags == 0);
    // A changed component keeps the tag's flag beside the component's own.
    rig.world.Add<NoShadow>(e, NoShadow{});
    rig.world.Get<MeshRenderer>(e)->flags = 1u << 30;
    rig.Frame();
    CHECK(rig.ObjectOf(e)->flags == (kNoShadow | 1u << 30));
    // Destroying tagged entities takes their objects along.
    rig.world.Destroy(e);
    rig.world.Destroy(born);
    rig.Frame();
    CHECK(rig.render_scene.ObjectCount() == 0);
}

TEST_CASE("Scene sync: a light's shadow switch reaches the render scene", "[scene]")
{
    Rig rig;
    const ecs::Entity e = rig.world.Create(At(0, 0, 0), ecs::WorldTransform{}, LightSource{});
    rig.Frame();
    rig.Frame();
    const auto casts = [&] { return rig.render_scene.FindLight(rig.world.Get<RenderHandle>(e)->light)->casts_shadows; };
    CHECK(casts());
    rig.world.Get<LightSource>(e)->casts_shadows = false;
    rig.Frame();
    CHECK_FALSE(casts());
    rig.world.Get<LightSource>(e)->casts_shadows = true;
    rig.Frame();
    CHECK(casts());
}

TEST_CASE("Scene sync: a full render scene is a counted refusal, retried when there is room", "[scene]")
{
    Rig rig(4, 2);
    Vector<ecs::Entity> ids;
    for (u32 i = 0; i < 6; ++i)
    {
        ids.Push(rig.Spawn(static_cast<f32>(i), 0, 0, rig.cube));
    }
    rig.Frame();
    rig.Frame();
    CHECK(rig.render_scene.ObjectCount() == 4);
    CHECK(rig.Report().refused_full >= 2);
    rig.world.Destroy(ids[0]);
    rig.Frame();
    rig.Frame();
    CHECK(rig.render_scene.ObjectCount() == 4);  // one of the refused two got the room
    LightSource light;
    for (u32 i = 0; i < 3; ++i)
    {
        rig.world.Create(At(0, 0, 0), ecs::WorldTransform{}, light);
    }
    rig.Frame();
    rig.Frame();
    CHECK(rig.render_scene.LightCount() == 2);
}

TEST_CASE("Scene sync: a static scene makes no render scene calls", "[scene]")
{
    Rig rig(131072, 64);
    for (u32 i = 0; i < 100000; ++i)
    {
        rig.Spawn(static_cast<f32>(i), 0, 0, rig.cube);
    }
    rig.Frame();
    rig.Frame();
    rig.Frame();
    REQUIRE(rig.render_scene.ObjectCount() == 100000);
    const SceneSyncReport before = rig.Report();
    for (u32 frame = 0; frame < 100; ++frame)
    {
        rig.Frame();
    }
    const SceneSyncReport& after = rig.Report();
    CHECK(after.objects_added == before.objects_added);
    CHECK(after.objects_removed == before.objects_removed);
    CHECK(after.transforms_set == before.transforms_set);
    CHECK(after.flags_set == before.flags_set);
    CHECK(after.readded == before.readded);
}

TEST_CASE("Scene sync: the mesh asset outlives its entity until the scene entry is gone", "[scene]")
{
    Rig rig;
    renderer::GpuMeshPtr temporary = MakeShared<renderer::GpuMesh>();
    renderer::MeshData data;
    REQUIRE(renderer::MakeCubeMesh(2.0f, &data) == nullptr);
    REQUIRE(temporary->Create(rig.device.Get(), data, "temporary"));
    const renderer::GpuMesh* raw = temporary.Get();  // only to compare with the scene entry
    const ecs::Entity e = rig.Spawn(0, 0, 0, temporary);
    rig.Frame();
    rig.Frame();
    temporary.Reset();     // the test lets go
    rig.world.Destroy(e);  // the entity's reference goes with it
    CHECK(rig.render_scene.ObjectCount() == 1);
    CHECK(rig.render_scene.ObjectAt(0).mesh == raw);
    CHECK(raw->Valid());  // still alive: the sync's reference
    rig.Frame();
    CHECK(rig.render_scene.ObjectCount() == 0);  // after the sync removed the entry, the asset is freed
}

TEST_CASE("Scene sync: lights follow their entity and an unusable light is counted", "[scene]")
{
    Rig rig;
    LightSource point;
    point.radius = 5.0f;
    const ecs::Entity e = rig.world.Create(At(1, 2, 3), ecs::WorldTransform{}, point);
    LightSource bad;
    bad.radius = 0.0f;  // a point light needs a positive radius
    rig.world.Create(At(0, 0, 0), ecs::WorldTransform{}, bad);
    rig.Frame();
    rig.Frame();
    REQUIRE(rig.render_scene.LightCount() == 1);
    CHECK(rig.Report().invalid >= 1);
    const renderer::Light* light = rig.render_scene.FindLight(rig.world.Get<RenderHandle>(e)->light);
    REQUIRE(light != nullptr);
    CHECK(light->position.x == 1.0f);
    rig.world.Get<ecs::LocalTransform>(e)->position = Vec3(7, 0, 0);
    rig.Frame();
    CHECK(rig.render_scene.FindLight(rig.world.Get<RenderHandle>(e)->light)->position.x == 7.0f);
    rig.world.Get<LightSource>(e)->intensity = 3.0f;
    rig.Frame();
    CHECK(rig.render_scene.FindLight(rig.world.Get<RenderHandle>(e)->light)->intensity == 3.0f);
}

TEST_CASE("Scene sync: a directional light's direction follows the entity's rotation", "[scene]")
{
    Rig rig;
    LightSource sun;
    sun.type = renderer::LightType::Directional;
    sun.direction = Vec3(0, 1, 0);
    ecs::LocalTransform place = At(0, 0, 0);
    place.rotation = Quaternion::FromAxisAngle(Vec3(0, 0, 1), 1.5707964f);  // +Y turns to -X
    const ecs::Entity e = rig.world.Create(place, ecs::WorldTransform{}, sun);
    rig.Frame();
    rig.Frame();
    const renderer::Light* light = rig.render_scene.FindLight(rig.world.Get<RenderHandle>(e)->light);
    REQUIRE(light != nullptr);
    CHECK(light->direction.x < -0.999f);
}

TEST_CASE("Scene sync: the camera system builds the renderer camera from the active entity", "[scene]")
{
    Rig rig;
    scene::Camera component;
    component.fov_y = 1.0f;
    component.aspect = 2.0f;
    ecs::LocalTransform place = At(0, 0, 5);
    const ecs::Entity cam = rig.world.Create(place, ecs::WorldTransform{}, component);
    rig.world.Resource<ActiveCamera>().entity = cam;
    rig.Frame();
    const CameraOutput& out = rig.world.Resource<CameraOutput>();
    REQUIRE(out.valid);
    CHECK(out.camera.position.z == 5.0f);
    CHECK(out.camera.fov_y == 1.0f);
    CHECK(out.camera.aspect == 2.0f);
    const Vec3 forward = out.camera.Forward();
    CHECK(forward.z < -0.999f);  // looks down -Z
    rig.world.Destroy(cam);
    rig.Frame();
    CHECK_FALSE(rig.world.Resource<CameraOutput>().valid);
}

TEST_CASE("Scene sync: with no scene linked the sync does nothing", "[scene]")
{
    Rig rig;
    rig.Spawn(0, 0, 0, rig.cube);
    rig.world.Resource<SceneLink>().scene = nullptr;
    rig.Frame();
    CHECK(rig.Report().no_scene == 1);
    CHECK(rig.render_scene.ObjectCount() == 0);
}

TEST_CASE("Scene sync: a world with fresh removal numbers still removes", "[scene]")
{
    // A second world numbers its removals from 1 again: the sync, kept by a new schedule on the new world, must not
    // skip them.
    Rig rig;
    const ecs::Entity first = rig.Spawn(0, 0, 0, rig.cube);
    rig.Frame();
    rig.Frame();
    rig.world.Destroy(first);
    rig.Frame();
    REQUIRE(rig.render_scene.ObjectCount() == 0);
    ecs::World second;
    second.SetResource(ecs::TransformReport{});
    second.SetResource(SceneLink{&rig.render_scene});
    second.SetResource(SceneSyncReport{});
    second.SetResource(ActiveCamera{});
    second.SetResource(CameraOutput{});
    MeshRenderer mr;
    mr.mesh = rig.cube;
    const ecs::Entity e = second.Create(At(1, 0, 0), ecs::WorldTransform{}, mr);
    rig.schedule.Run(second, 0.016f);
    rig.schedule.Run(second, 0.016f);
    REQUIRE(rig.render_scene.ObjectCount() == 1);
    second.Destroy(e);
    rig.schedule.Run(second, 0.016f);
    CHECK(rig.render_scene.ObjectCount() == 0);
}

TEST_CASE("Scene sync: a skinned entity's joint palette is mirrored by address, and only when the address changes",
          "[scene][skinning]")
{
    Rig rig;
    renderer::MeshData data;
    REQUIRE(renderer::MakePlaneMesh(4.0f, 1.0f, 4, 1, &data) == nullptr);
    Vector<u8> skin;
    REQUIRE(skin.TryResize(static_cast<usize>(data.VertexCount()) * renderer::kSkinVertexBytes));
    for (u32 i = 0; i < data.VertexCount(); ++i)
    {
        u8* e = skin.Data() + static_cast<usize>(i) * renderer::kSkinVertexBytes;
        MemSet(e, 0, renderer::kSkinVertexBytes);
        e[4] = 255;  // all weight on joint 0
    }
    REQUIRE(data.SetSkin(skin.Data(), 2) == nullptr);
    renderer::GpuMeshPtr ribbon = MakeShared<renderer::GpuMesh>();
    REQUIRE(ribbon->Create(rig.device.Get(), data, "ribbon"));

    animation::SkeletonInstance instance;
    instance.skeleton = 7;
    REQUIRE(instance.palette.TryResize(2));
    MeshRenderer mr;
    mr.mesh = ribbon;
    const ecs::Entity skinned = rig.world.Create(At(0, 0, 0), ecs::WorldTransform{}, mr,
                                                 static_cast<animation::SkeletonInstance&&>(instance));
    const ecs::Entity rigid = rig.world.Create(At(1, 0, 0), ecs::WorldTransform{}, MeshRenderer{rig.cube, 0, 0});
    rig.Frame();
    rig.Frame();
    const animation::SkeletonInstance* live = rig.world.Get<animation::SkeletonInstance>(skinned);
    REQUIRE(live != nullptr);
    const renderer::RenderObject* object = rig.ObjectOf(skinned);
    REQUIRE(object != nullptr);
    CHECK(object->joint_matrices == live->palette.Data()->Data());
    CHECK(object->joint_count == 2);
    CHECK(rig.Report().joints_set == 1);
    REQUIRE(rig.ObjectOf(rigid) != nullptr);
    CHECK(rig.ObjectOf(rigid)->joint_matrices == nullptr);

    // Frames that change nothing write nothing.
    rig.Frame();
    rig.Frame();
    CHECK(rig.Report().joints_set == 1);

    // A palette that grows lives at another address: the object follows it.
    animation::SkeletonInstance* edit = rig.world.Get<animation::SkeletonInstance>(skinned);
    REQUIRE(edit != nullptr);
    REQUIRE(edit->palette.TryResize(64));
    rig.Frame();
    CHECK(rig.ObjectOf(skinned)->joint_count == 64);
    CHECK(rig.ObjectOf(skinned)->joint_matrices == edit->palette.Data()->Data());
    CHECK(rig.Report().joints_set == 2);
}

// Phase 24 Day 375: one object per mesh slot, each with its own material.
TEST_CASE("Scene sync: a mesh with slots draws one object per slot with that slot's material", "[scene][slots]")
{
    Rig rig;
    renderer::MeshData data;
    REQUIRE(renderer::MakeCubeMesh(1.0f, &data) == nullptr);
    const u32 total = data.IndexCount();
    const renderer::MeshRange ranges[] = {{0, 6}, {6, 6}, {12, total - 12}};
    REQUIRE(data.SetRanges(ranges, 3) == nullptr);
    renderer::GpuMeshPtr slotted = MakeShared<renderer::GpuMesh>();
    REQUIRE(slotted->Create(rig.device.Get(), data, "slotted"));

    MeshRenderer mr;
    mr.mesh = slotted;
    mr.material = 7;
    mr.slot_count = 2;
    mr.slot_materials[0] = 3;
    mr.slot_materials[1] = scene::kInheritMaterial;  // slot 2 is past slot_count: also the base material
    const ecs::Entity e = rig.world.Create(At(1, 2, 3), ecs::WorldTransform{}, mr);
    rig.Frame();
    rig.Frame();
    CHECK(rig.render_scene.ObjectCount() == 3);
    const RenderHandle* handle = rig.world.Get<RenderHandle>(e);
    REQUIRE(handle != nullptr);
    REQUIRE(handle->more_count == 2);
    const renderer::RenderObject* o0 = rig.render_scene.FindObject(handle->object);
    const renderer::RenderObject* o1 = rig.render_scene.FindObject(handle->more[0]);
    const renderer::RenderObject* o2 = rig.render_scene.FindObject(handle->more[1]);
    REQUIRE((o0 != nullptr && o1 != nullptr && o2 != nullptr));
    CHECK(o0->material == 3);
    CHECK(o1->material == 7);
    CHECK(o2->material == 7);
    CHECK(o1->first_index == 6);
    CHECK(o2->index_count == total - 12);
    CHECK(o2->transform.col[3].x == 1.0f);

    // Moving the entity moves every object; changing one slot's material re-adds the entity's objects.
    rig.world.Get<ecs::LocalTransform>(e)->position = Vec3(5, 0, 0);
    rig.Frame();
    CHECK(rig.render_scene.FindObject(handle->more[1])->transform.col[3].x == 5.0f);
    MeshRenderer* edited = rig.world.Get<MeshRenderer>(e);
    edited->slot_materials[0] = 9;
    rig.Frame();
    handle = rig.world.Get<RenderHandle>(e);
    CHECK(rig.render_scene.ObjectCount() == 3);
    CHECK(rig.render_scene.FindObject(handle->object)->material == 9);

    // Without slot materials the mesh is drawn whole again; destroying the entity removes every object.
    rig.world.Get<MeshRenderer>(e)->slot_count = 0;
    rig.Frame();
    CHECK(rig.render_scene.ObjectCount() == 1);
    rig.world.Get<MeshRenderer>(e)->slot_count = 1;
    rig.Frame();
    CHECK(rig.render_scene.ObjectCount() == 3);
    rig.world.Destroy(e);
    rig.Frame();
    CHECK(rig.render_scene.ObjectCount() == 0);
}

TEST_CASE("Scene sync: a full render scene takes all of an entity's slot objects or none", "[scene][slots]")
{
    Rig rig(2, 4);  // room for two objects
    renderer::MeshData data;
    REQUIRE(renderer::MakeCubeMesh(1.0f, &data) == nullptr);
    const renderer::MeshRange ranges[] = {{0, 6}, {6, 6}, {12, data.IndexCount() - 12}};
    REQUIRE(data.SetRanges(ranges, 3) == nullptr);
    renderer::GpuMeshPtr slotted = MakeShared<renderer::GpuMesh>();
    REQUIRE(slotted->Create(rig.device.Get(), data, "slotted"));
    MeshRenderer mr;
    mr.mesh = slotted;
    mr.slot_count = 1;
    mr.slot_materials[0] = 1;
    const ecs::Entity e = rig.world.Create(At(0, 0, 0), ecs::WorldTransform{}, mr);
    rig.Frame();
    CHECK(rig.render_scene.ObjectCount() == 0);  // three would not fit
    CHECK(rig.Report().refused_full >= 1);
    CHECK(rig.world.Get<RenderHandle>(e) == nullptr);
}

TEST_CASE("Scene sync: the render origin follows the camera and objects 1 mm apart stay distinct", "[scene][double]")
{
    Rig rig;
    const Vec3d far(1.0e8, 0, 0);
    ecs::LocalTransform a;
    a.position = far;
    ecs::LocalTransform b;
    b.position = far + Vec3d(0.001, 0, 0);
    scene::MeshRenderer mr;
    mr.mesh = rig.cube;
    const ecs::Entity first = rig.world.Create(a, ecs::WorldTransform{}, mr);
    const ecs::Entity second = rig.world.Create(b, ecs::WorldTransform{}, mr);
    rig.Frame();
    rig.Frame();
    // Without a render origin the matrices are single precision: the millimetre is gone.
    CHECK(rig.ObjectOf(first)->transform.col[3].x == rig.ObjectOf(second)->transform.col[3].x);

    SceneLink& link = rig.world.Resource<SceneLink>();
    link.rebase_step = 1024.0;
    CHECK(scene::UpdateRenderOrigin(link, far));
    CHECK(link.generation == 1);
    CHECK_FALSE(scene::UpdateRenderOrigin(link, far + Vec3d(500, 0, 0)));  // within one step
    {
        // A NaN or infinite camera does not move the origin or count a re-base.
        const Vec3d before = link.origin;
        const u64 generation = link.generation;
        CHECK_FALSE(scene::UpdateRenderOrigin(link, Vec3d(Limits<f64>::QuietNaN(), 0.0, 0.0)));
        CHECK_FALSE(scene::UpdateRenderOrigin(link, Vec3d(0.0, Limits<f64>::Infinity(), 0.0)));
        CHECK(link.origin == before);
        CHECK(link.generation == generation);
    }
    rig.Frame();
    const f32 x0 = rig.ObjectOf(first)->transform.col[3].x;
    const f32 x1 = rig.ObjectOf(second)->transform.col[3].x;
    CHECK(x1 - x0 > 0.00099f);
    CHECK(x1 - x0 < 0.00101f);
    CHECK(static_cast<f64>(x0) == far.x - link.origin.x);
}

TEST_CASE("Scene sync: between ticks a moved entity is drawn part of the way", "[scene][interpolation]")
{
    Rig rig;
    scene::TransformHistory history;
    const ecs::Entity e = rig.Spawn(0, 0, 0, rig.cube);
    const ecs::Entity still = rig.Spawn(5, 0, 0, rig.cube);
    rig.world.Resource<SceneLink>().history = &history;
    rig.Frame();
    rig.Frame();
    history.Record(rig.world);  // the first sight of an entity: blended from the next record on
    const auto tick = [&](f32 x)
    {
        history.Record(rig.world);
        rig.world.Get<ecs::LocalTransform>(e)->position = Vec3d(x, 0.0, 0.0);
    };
    const auto draw = [&](f32 alpha)
    {
        rig.world.Resource<SceneLink>().alpha = alpha;
        rig.Frame();
        return rig.ObjectOf(e)->transform.col[3].x;
    };
    tick(8.0f);
    CHECK(draw(0.25f) == 2.0f);
    CHECK(draw(0.5f) == 4.0f);  // nothing changed in the world: only alpha did
    CHECK(draw(1.0f) == 8.0f);
    CHECK(rig.ObjectOf(still)->transform.col[3].x == 5.0f);
    CHECK(rig.world.Get<ecs::WorldTransform>(e)->position.x == 8.0);  // the world holds the tick's value

    tick(8.0f);  // it stopped: no motion left to draw
    CHECK(draw(0.25f) == 8.0f);

    tick(100.0f);
    history.Snap(e);  // a teleport made during the tick
    CHECK(draw(0.25f) == 100.0f);
    history.Snap(e);  // and one made between ticks, before the record
    tick(200.0f);
    CHECK(draw(0.25f) == 200.0f);
    tick(204.0f);
    CHECK(draw(0.5f) == 200.0f + 4.0f * 0.5f);

    history.Record(rig.world);
    history.Snap(e);  // during a tick: only this tick's motion is not blended
    rig.world.Get<ecs::LocalTransform>(e)->position = Vec3d(300.0, 0.0, 0.0);
    CHECK(draw(0.5f) == 300.0f);
    tick(308.0f);
    CHECK(draw(0.5f) == 304.0f);

    // A stale id that had the same slot does not disturb the live entity.
    history.Record(rig.world);
    rig.world.Get<ecs::LocalTransform>(e)->position = Vec3d(316.0, 0.0, 0.0);
    history.Snap(ecs::Entity{e.index, e.generation - 1});
    CHECK(draw(0.5f) == 312.0f);

    const ecs::Entity born = rig.Spawn(30, 0, 0, rig.cube);  // no record: drawn where it is
    history.Record(rig.world);
    rig.world.Resource<SceneLink>().alpha = 0.25f;
    rig.Frame();
    rig.Frame();
    CHECK(rig.ObjectOf(born)->transform.col[3].x == 30.0f);
}

TEST_CASE("Scene sync: an unblended entity is drawn where it is, and has not teleported", "[scene][interpolation]")
{
    Rig rig;
    scene::TransformHistory history;
    const ecs::Entity e = rig.Spawn(0, 0, 0, rig.cube);
    rig.world.Resource<SceneLink>().history = &history;
    history.Unblend(e);  // before its first record
    rig.Frame();
    rig.Frame();
    const auto tick = [&](f32 x)
    {
        history.Record(rig.world);
        rig.world.Get<ecs::LocalTransform>(e)->position = Vec3d(x, 0.0, 0.0);
    };
    const auto draw = [&](f32 alpha)
    {
        rig.world.Resource<SceneLink>().alpha = alpha;
        rig.Frame();
        return rig.ObjectOf(e)->transform.col[3].x;
    };
    tick(4.0f);
    tick(8.0f);
    CHECK(draw(0.25f) == 8.0f);
    CHECK_FALSE(history.Snapped(e));  // no teleport: its motion is kept
    tick(12.0f);
    history.Snap(e);  // a teleport is still one
    CHECK(history.Snapped(e));
    CHECK(draw(0.25f) == 12.0f);
    tick(16.0f);
    CHECK(draw(0.25f) == 16.0f);

    // It is the entity's, not its slot's.
    history.Unblend(ecs::Entity{e.index, e.generation - 1});
    CHECK(draw(0.25f) == 16.0f);
}

TEST_CASE("Scene sync: a turn is blended without shrinking, and the camera moves with it", "[scene][interpolation]")
{
    Rig rig;
    scene::TransformHistory history;
    const ecs::Entity e = rig.Spawn(0, 0, 0, rig.cube);
    const ecs::Entity camera = rig.world.Create(At(0, 0, 10), ecs::WorldTransform{}, scene::Camera{});
    rig.world.Resource<ActiveCamera>().entity = camera;
    rig.world.Resource<SceneLink>().history = &history;
    rig.Frame();
    rig.Frame();
    history.Record(rig.world);
    history.Record(rig.world);
    rig.world.Get<ecs::LocalTransform>(e)->rotation = Quaternion::FromAxisAngle(Vec3(0, 1, 0), 1.5707964f);
    rig.world.Get<ecs::LocalTransform>(camera)->position = Vec3d(4.0, 0.0, 10.0);
    rig.world.Resource<SceneLink>().alpha = 0.5f;
    rig.Frame();
    const Vec4 x = rig.ObjectOf(e)->transform.col[0];
    CHECK(Abs(x.x - 0.70710678f) < 1.0e-5f);
    CHECK(Abs(x.z + 0.70710678f) < 1.0e-5f);
    CHECK(rig.world.Resource<CameraOutput>().camera.position.x == 2.0f);
}

TEST_CASE("Scene sync: a joint palette is blended between ticks", "[scene][interpolation]")
{
    Rig rig;
    scene::TransformHistory history;
    renderer::MeshData data;
    REQUIRE(renderer::MakePlaneMesh(4.0f, 1.0f, 4, 1, &data) == nullptr);
    Vector<u8> skin;
    REQUIRE(skin.TryResize(static_cast<usize>(data.VertexCount()) * renderer::kSkinVertexBytes));
    for (u32 i = 0; i < data.VertexCount(); ++i)
    {
        u8* e = skin.Data() + static_cast<usize>(i) * renderer::kSkinVertexBytes;
        MemSet(e, 0, renderer::kSkinVertexBytes);
        e[4] = 255;
    }
    REQUIRE(data.SetSkin(skin.Data(), 1) == nullptr);
    renderer::GpuMeshPtr ribbon = MakeShared<renderer::GpuMesh>();
    REQUIRE(ribbon->Create(rig.device.Get(), data, "ribbon"));
    animation::SkeletonInstance instance;
    REQUIRE(instance.palette.TryResize(1));
    instance.palette[0].Data()[3] = 0.0f;
    MeshRenderer mr;
    mr.mesh = ribbon;
    const ecs::Entity skinned = rig.world.Create(At(0, 0, 0), ecs::WorldTransform{}, mr,
                                                 static_cast<animation::SkeletonInstance&&>(instance));
    rig.world.Resource<SceneLink>().history = &history;
    rig.Frame();
    rig.Frame();
    history.Record(rig.world);
    history.Record(rig.world);
    rig.world.Get<animation::SkeletonInstance>(skinned)->palette[0].Data()[3] = 8.0f;
    rig.world.Resource<SceneLink>().alpha = 0.25f;
    rig.Frame();
    CHECK(rig.ObjectOf(skinned)->joint_matrices[3] == 2.0f);
    CHECK(rig.world.Get<animation::SkeletonInstance>(skinned)->palette[0].Data()[3] == 8.0f);
    rig.world.Resource<SceneLink>().alpha = 1.0f;
    rig.Frame();
    CHECK(rig.ObjectOf(skinned)->joint_matrices[3] == 8.0f);
}

TEST_CASE("Scene sync: an entity destroyed in the first of two ticks leaves the screen", "[scene][interpolation]")
{
    Rig rig;
    const ecs::Entity e = rig.Spawn(0, 0, 0, rig.cube);
    rig.Frame();
    rig.Frame();
    REQUIRE(rig.render_scene.ObjectCount() == 1);
    rig.world.Destroy(e);
    rig.schedule.RunSimulation(rig.world, 0.016f);
    rig.schedule.RunSimulation(rig.world, 0.016f);
    CHECK(rig.render_scene.ObjectCount() == 1);  // the render stage has not run
    rig.schedule.RunRender(rig.world, 0.016f);
    CHECK(rig.render_scene.ObjectCount() == 0);
}

TEST_CASE("Scene sync: a camera made before the first tick does not glide in from the origin", "[scene][interpolation]")
{
    Rig rig;
    scene::TransformHistory history;
    const ecs::Entity camera = rig.world.Create(At(0, 0, 10), ecs::WorldTransform{}, scene::Camera{});
    rig.world.Resource<ActiveCamera>().entity = camera;
    rig.world.Resource<SceneLink>().history = &history;
    history.Record(rig.world);  // the transform is not propagated yet
    rig.world.Resource<SceneLink>().alpha = 0.25f;
    rig.Frame();
    CHECK(rig.world.Resource<CameraOutput>().camera.position.z == 10.0f);
}

TEST_CASE("Scene sync: an entity that changes between a mesh and a light is mirrored as what it is now", "[scene]")
{
    Rig rig;
    const ecs::Entity e = rig.Spawn(1, 2, 3, rig.cube);
    rig.Frame();
    rig.Frame();
    REQUIRE(rig.render_scene.ObjectCount() == 1);
    REQUIRE(rig.world.Remove<MeshRenderer>(e) == ecs::Status::Ok);
    REQUIRE(rig.world.Add(e, LightSource{}) == ecs::Status::Ok);
    for (int i = 0; i < 3; ++i)
    {
        rig.Frame();
    }
    CHECK(rig.render_scene.ObjectCount() == 0);
    CHECK(rig.render_scene.LightCount() == 1);
    MeshRenderer mr;
    mr.mesh = rig.cube;
    REQUIRE(rig.world.Add(e, mr) == ecs::Status::Ok);  // a mesh wins over a light
    for (int i = 0; i < 3; ++i)
    {
        rig.Frame();
    }
    CHECK(rig.render_scene.ObjectCount() == 1);
    CHECK(rig.render_scene.LightCount() == 0);
}

TEST_CASE("Scene sync: a schedule run on a new world leaves nothing of the old one", "[scene]")
{
    Rig rig;
    rig.Spawn(1, 2, 3, rig.cube);
    rig.world.Create(At(0, 0, 0), ecs::WorldTransform{}, LightSource{});
    rig.Frame();
    rig.Frame();
    REQUIRE(rig.render_scene.ObjectCount() == 1);
    REQUIRE(rig.render_scene.LightCount() == 1);
    ecs::World next;
    next.SetResource(ecs::TransformReport{});
    next.SetResource(SceneLink{&rig.render_scene});
    next.SetResource(SceneSyncReport{});
    next.SetResource(ActiveCamera{});
    next.SetResource(CameraOutput{});
    rig.schedule.Run(next, 0.016f);
    CHECK(rig.render_scene.ObjectCount() == 0);
    CHECK(rig.render_scene.LightCount() == 0);
}

TEST_CASE("Scene sync: a schedule that returns to an earlier world draws that world again", "[scene]")
{
    Rig rig;
    rig.Spawn(1, 2, 3, rig.cube);
    rig.world.Create(At(0, 0, 0), ecs::WorldTransform{}, LightSource{});
    rig.Frame();
    rig.Frame();
    ecs::World next;
    next.SetResource(ecs::TransformReport{});
    next.SetResource(SceneLink{&rig.render_scene});
    next.SetResource(SceneSyncReport{});
    next.SetResource(ActiveCamera{});
    next.SetResource(CameraOutput{});
    rig.schedule.Run(next, 0.016f);
    for (int i = 0; i < 3; ++i)
    {
        rig.Frame();
    }
    CHECK(rig.render_scene.ObjectCount() == 1);
    CHECK(rig.render_scene.LightCount() == 1);
}
