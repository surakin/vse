// The game's level: it spawns, its named places are on the navigation mesh and can be walked to, the four doors are the
// only way between the rooms they part, and its colliders are what the mesh was baked from.
#include "animation/components.h"
#include "asset/cpu_loaders.h"
#include "asset/gpu_loaders.h"
#include "asset/level.h"
#include "asset/mesh.h"
#include "asset/pak.h"
#include "asset/pak_backend.h"
#include "asset/resource_manager.h"
#include "asset/resource_table.h"
#include "containers/vector.h"
#include "cstr/format.h"
#include "cstr/mem_ops.h"
#include "cstr/number.h"
#include "engine/engine_c.h"
#include "ecs/query.h"
#include "ecs/transform.h"
#include "io/file.h"
#include "io/path.h"
#include "math/quaternion.h"
#include "navigation/nav_blob.h"
#include "navigation/nav_components.h"
#include "navigation/nav_mesh.h"
#include "navigation/nav_query.h"
#include "os/process.h"
#include "renderer/material.h"
#include "rhi/null/null_device.h"
#include "scene/level_spawner.h"
#include "scene/scene_components.h"
#include "storage/builtin_components.h"
#include "string/string.h"
#include "temp_dir.h"

#include <catch2/catch_test_macros.hpp>

using namespace vse;

namespace
{

// The level spawned from the pak onto a null device.
struct Station
{
    asset::TypeRegistry types;
    storage::ComponentRegistry registry;
    rhi::NullDevicePtr device = rhi::CreateNullDevice(rhi::NullDeviceOptions{});
    UniquePtr<renderer::MaterialSystem> materials;
    asset::GpuAssetContext context;
    UniquePtr<asset::PakBackend> backend;
    UniquePtr<asset::ResourceManager> manager;
    asset::PakReader reader;
    asset::ResourceTable names;
    ecs::World world;
    storage::KeyIndex index;
    scene::SpawnedLevel level;

    bool Load()
    {
        io::Path path;
        io::FilePtr file;
        if (!storage::RegisterBuiltinComponents(&registry).Ok() || !asset::RegisterLevelComponents(&registry).Ok() ||
            !animation::RegisterAnimationComponents(&registry).Ok() ||
            !scene::RegisterSceneComponents(&registry).Ok() || !nav::RegisterNavComponents(&registry) ||
            !io::Path::Parse(StringView(GAME_PAK_FILE), io::NativePathStyle(), &path) ||
            io::File::Open(path, io::OpenMode::Read, io::kOpenNone, &file).Failed() ||
            asset::PakReader::Open(Move(file), types, 0, &reader).Failed() ||
            reader.ReadNames(types, &names).Failed() || asset::PakBackend::Open(path, types, 0, &backend).Failed())
        {
            return false;
        }
        materials = MakeUnique<renderer::MaterialSystem>(device.Get(), renderer::MaterialSystemDesc{});
        context.device = device.Get();
        context.materials = materials.Get();
        context.templates = renderer::CreateGBufferTemplates(materials.Get());
        asset::ManagerConfig config;
        config.buffer_pool_bytes = u64{64} << 20;
        manager = MakeUnique<asset::ResourceManager>(types, config);
        asset::RegisterCpuLoaders(manager.Get());
        asset::RegisterGpuLoaders(manager.Get(), &context);
        asset::ResourceId id;
        return manager->Mount(StringView("/"), backend.Get(), 0).Ok() &&
               names.Resolve(StringView("/levels/station"), &id) &&
               scene::SpawnLevel(*manager, id, registry, world, index, &level).Ok();
    }

    ~Station()
    {
        scene::DestroyLevel(&level, world, index);
        manager.Reset();
        materials.Reset();
    }
};

struct Place
{
    String<HeapAllocator> name{HeapAllocator::Default()};
    Vec3 at;
};

// The entities that are only a name and a position, and are used to stand or walk there.
Vector<Place> NamedPlaces(ecs::World& world)
{
    Vector<Place> places;
    world.Query<ecs::Read<asset::EntityName>, ecs::Read<ecs::LocalTransform>>().ForEach(
        [&places](const asset::EntityName& name, const ecs::LocalTransform& transform)
        {
            const StringView text = name.name.View();
            for (const char* kind : {"player_start", "pickup_", "enemy_", "patrol_", "use_", "trigger_", "holdout_"})
            {
                if (text.StartsWith(StringView(kind)))
                {
                    Place place;
                    place.name = String<HeapAllocator>(HeapAllocator::Default(), text);
                    place.at = Vec3(static_cast<f32>(transform.position.x), static_cast<f32>(transform.position.y),
                                    static_cast<f32>(transform.position.z));
                    places.Push(Move(place));
                    break;
                }
            }
        });
    return places;
}

Vector<u8> ReadFile(const StringView& name)
{
    io::Path path;
    io::FilePtr file;
    Vector<u8> bytes;
    REQUIRE(io::Path::Parse(name, io::NativePathStyle(), &path));
    REQUIRE(io::File::Open(path, io::OpenMode::Read, io::kOpenNone, &file).Ok());
    REQUIRE(io::ReadAll(*file, &bytes, u64{1} << 24).Ok());
    return bytes;
}

// The navigation source with `extra` lines appended, baked by the minter and loaded.
void BakeWith(StringView extra, nav::NavMesh* mesh)
{
    io_test::TempDir dir;
    Vector<u8> text = ReadFile(StringView(GAME_ASSETS_DIR "/levels/station.nav.src"));
    for (usize i = 0; i < extra.Length(); ++i)
    {
        text.Push(static_cast<u8>(extra[i]));
    }
    const io::Path source = dir.Path().Join("station.nav.src");
    const io::Path blob_path = dir.Path().Join("station.nav.blob");
    io::FilePtr file;
    REQUIRE(io::File::Open(source, io::OpenMode::Write, io::kOpenNone, &file).Ok());
    REQUIRE(file->Write(text.Data(), text.Size(), 0).Ok());
    REQUIRE(file->Close().Ok());
    const StringView arguments[] = {StringView("bake-nav"), source.View(), blob_path.View()};
    os::ProcessOptions options;
    options.program = StringView(GAME_PAK_MINTER);
    options.arguments = Span<const StringView>(arguments, 3);
    options.stdout_to = os::ProcessOutput::Null;
    os::Process process;
    REQUIRE(os::Process::Spawn(options, &process) == os::SpawnError::None);
    os::ProcessExit exit;
    REQUIRE(process.Wait(&exit));
    REQUIRE(exit.Succeeded());
    const Vector<u8> blob = ReadFile(blob_path.View());
    const SharedBytesPtr bytes = CopyShared(ByteSpan(reinterpret_cast<const byte*>(blob.Data()), blob.Size()));
    asset::TypeRegistry types;
    nav::NavBlobView view;
    REQUIRE(view.Open(bytes, types) == nav::Status::Ok);
    REQUIRE(mesh->LoadBlob(view) == nav::Status::Ok);
}

// Whether a walker can get from `from` to `to`: both are on the mesh and the path ends where it was asked to.
bool Reaches(const nav::NavMesh& mesh, const Vec3& from, const Vec3& to)
{
    nav::NavMeshQuery query(&mesh, 4096);
    nav::Filter filter;
    nav::PolyRef start;
    nav::PolyRef end;
    Vec3 start_at;
    Vec3 end_at;
    const Vec3 extents(0.3f, 0.5f, 0.3f);  // a named place is on the mesh itself, not merely near it
    if (query.FindNearestPoly(from, extents, filter, &start, &start_at) != nav::Status::Ok ||
        query.FindNearestPoly(to, extents, filter, &end, &end_at) != nav::Status::Ok)
    {
        return false;
    }
    Vector<nav::PolyRef> path;
    f32 cost = 0.0f;
    return query.FindPath(start, end, start_at, end_at, filter, &path, &cost) == nav::Status::Ok && !path.Empty() &&
           path[path.Size() - 1] == end;
}

// An obstacle of the level as a solid box of the bake, tall enough not to be stepped onto.
void AppendBox(String<HeapAllocator>* text, const Vec3& centre, const Vec3& half, bool turned)
{
    const f32 x = turned ? half.z : half.x;
    const f32 z = turned ? half.x : half.z;
    Array<char, 160> line;
    FormatTo(line.Data(), line.Size(), "box %g 0 %g %g 1.5 %g\n", static_cast<double>(centre.x - x),
             static_cast<double>(centre.z - z), static_cast<double>(centre.x + x), static_cast<double>(centre.z + z));
    text->Append(StringView(line.Data()));
}

// The boxes of the level's obstacles whose names start with `prefix`.
String<HeapAllocator> Obstacles(ecs::World& world, const char* prefix)
{
    String<HeapAllocator> text(HeapAllocator::Default());
    world.Query<ecs::Read<asset::EntityName>, ecs::Read<ecs::LocalTransform>, ecs::Read<nav::NavObstacle>>().ForEach(
        [&](const asset::EntityName& name, const ecs::LocalTransform& t, const nav::NavObstacle& obstacle)
        {
            if (name.name.View().StartsWith(StringView(prefix)))
            {
                const Vec3 centre(static_cast<f32>(t.position.x), 0.0f, static_cast<f32>(t.position.z));
                AppendBox(&text, centre, obstacle.half_extents, Abs(t.rotation.y) > 0.5f);
            }
        });
    return text;
}

}  // namespace

TEST_CASE("Game level: it spawns with its meshes, lights, colliders and named places", "[game][level]")
{
    Station station;
    REQUIRE(station.Load());
    u32 meshes = 0;
    u32 lights = 0;
    u32 colliders = 0;
    station.world.Query<ecs::Read<asset::MeshReference>>().ForEach([&](const asset::MeshReference&) { ++meshes; });
    station.world.Query<ecs::Read<scene::LightSource>>().ForEach([&](const scene::LightSource&) { ++lights; });
    station.world.Query<ecs::Read<asset::StaticCollider>>().ForEach([&](const asset::StaticCollider&) { ++colliders; });
    CHECK(meshes == 55);
    CHECK(lights == 15);
    CHECK(colliders > 150);
    CHECK(NamedPlaces(station.world).Size() == 28);
}

TEST_CASE("Game level: every named place can be walked to from the start, around the crates", "[game][level]")
{
    Station station;
    REQUIRE(station.Load());
    const String<HeapAllocator> crates = Obstacles(station.world, "crate");
    REQUIRE(crates.View().Length() > 0);
    nav::NavMesh mesh;
    BakeWith(crates.View(), &mesh);
    const Vector<Place> places = NamedPlaces(station.world);
    Vec3 start;
    for (const Place& place : places)
    {
        if (place.name.View() == StringView("player_start"))
        {
            start = place.at;
        }
    }
    for (const Place& place : places)
    {
        INFO(place.name.CStr());
        CHECK(Reaches(mesh, start, place.at));
    }
}

TEST_CASE("Game level: the shut doors are the only ways between its parts", "[game][level]")
{
    Station station;
    REQUIRE(station.Load());
    const Vec3 airlock(0, 0, 26);
    const Vec3 hub(0, 0, 0);
    const Vec3 storage(-28, 0, 0);
    const Vec3 control(24, 0, 0);
    const Vec3 reactor(0, 0, -24);
    struct Door
    {
        const char* name;
        Vec3 beyond;
    };
    for (const Door& door : {Door{"door_airlock", airlock}, Door{"door_storage", storage},
                             Door{"door_control", control}, Door{"door_reactor", reactor}})
    {
        INFO(door.name);
        const String<HeapAllocator> shut = Obstacles(station.world, door.name);
        REQUIRE(shut.View().Length() > 0);
        nav::NavMesh mesh;
        BakeWith(shut.View(), &mesh);
        CHECK_FALSE(Reaches(mesh, hub, door.beyond));
        for (const Vec3& other : {airlock, storage, control, reactor})
        {
            if ((other - door.beyond).LengthSquared() > 1.0f)
            {
                CHECK(Reaches(mesh, hub, other));
            }
        }
    }
}

TEST_CASE("Game level: its static colliders are what the navigation mesh is baked from", "[game][level]")
{
    Station station;
    REQUIRE(station.Load());
    struct Box
    {
        Vec3 lo;
        Vec3 hi;
    };
    Vector<Box> nav_boxes;
    const Vector<u8> text = ReadFile(StringView(GAME_ASSETS_DIR "/levels/station.nav.src"));
    const char* at = reinterpret_cast<const char*>(text.Data());
    const char* end = at + text.Size();
    while (at < end)
    {
        const char* line_end = at;
        while (line_end < end && *line_end != '\n')
        {
            ++line_end;
        }
        if (line_end - at > 4 && StringView(at, 4) == StringView("box "))
        {
            f32 v[6] = {};
            const char* p = at + 4;
            for (u32 i = 0; i < 6; ++i)
            {
                const ParseDoubleResult number = ParseDoubleExact(p, line_end);
                REQUIRE(number.ok);
                v[i] = static_cast<f32>(number.value);
                p = number.end + (number.end < line_end ? 1 : 0);
            }
            nav_boxes.Push(Box{Vec3(v[0], v[1], v[2]), Vec3(v[3], v[4], v[5])});
        }
        at = line_end + 1;
    }
    // Every collider that is not an obstacle and stands square to the axes is one of the source's boxes. (A turned
    // one, a room's corner, is baked as several short boxes.)
    u32 compared = 0;
    Vector<bool> claimed;  // the source's boxes a collider accounts for
    for (usize i = 0; i < nav_boxes.Size(); ++i)
    {
        claimed.Push(false);
    }
    station.world
        .Query<ecs::Read<asset::EntityName>, ecs::Read<ecs::LocalTransform>, ecs::Read<asset::StaticCollider>>()
        .ForEach(
            [&](const asset::EntityName& name, const ecs::LocalTransform& t, const asset::StaticCollider& collider)
            {
                const StringView text_name = name.name.View();
                const bool obstacle = text_name.StartsWith(StringView("crate")) ||
                                      (text_name.StartsWith(StringView("door_")) && text_name.EndsWith("_block"));
                const f32 turn = Abs(static_cast<f32>(t.rotation.y));
                const bool quarter = Abs(turn - 0.70710678f) < 0.01f;
                if (obstacle)
                {
                    return;
                }
                if (turn > 0.01f && !quarter && turn < 0.99f)
                {
                    // Turned: the short boxes along it are those whose middles are inside it.
                    const Quaternion inverse(-t.rotation.x, -t.rotation.y, -t.rotation.z, t.rotation.w);
                    for (usize i = 0; i < nav_boxes.Size(); ++i)
                    {
                        const Vec3 middle = (nav_boxes[i].lo + nav_boxes[i].hi) * 0.5f;
                        const Vec3 local = inverse.RotateVector(middle - Vec3(static_cast<f32>(t.position.x),
                                                                              static_cast<f32>(t.position.y),
                                                                              static_cast<f32>(t.position.z)));
                        if (Abs(local.x) <= collider.half_extents.x &&
                            Abs(local.z) <= collider.half_extents.z + 0.02f && Abs(local.y) <= collider.half_extents.y)
                        {
                            claimed[i] = true;
                        }
                    }
                    return;
                }
                const Vec3 half = quarter
                                      ? Vec3(collider.half_extents.z, collider.half_extents.y, collider.half_extents.x)
                                      : collider.half_extents;
                const Vec3 centre(static_cast<f32>(t.position.x), static_cast<f32>(t.position.y),
                                  static_cast<f32>(t.position.z));
                bool found = false;
                for (usize i = 0; i < nav_boxes.Size(); ++i)
                {
                    if ((nav_boxes[i].lo - (centre - half)).LengthSquared() < 1e-4f &&
                        (nav_boxes[i].hi - (centre + half)).LengthSquared() < 1e-4f)
                    {
                        found = true;
                        claimed[i] = true;
                    }
                }
                INFO(String<HeapAllocator>(HeapAllocator::Default(), text_name).CStr());
                CHECK(found);
                ++compared;
            });
    CHECK(compared > 100);
    // And the other way: no box of the source without a collider, which would be a wall nobody sees.
    for (usize i = 0; i < nav_boxes.Size(); ++i)
    {
        INFO(i);
        CHECK(claimed[i]);
    }
}

TEST_CASE("Game level: a host spawns it through the C API", "[game][level]")
{
    Station station;  // for the pak and its names
    REQUIRE(station.Load());
    const engine_api* api = nullptr;
    REQUIRE(engine_get_api(ENGINE_ABI_VERSION_MAJOR, ENGINE_ABI_VERSION_MINOR, sizeof(engine_api), &api) == ENGINE_OK);
    engine_create_info info = {};
    info.struct_size = sizeof(info);
    info.flags = ENGINE_CREATE_LOG_SUPPRESS_CONSOLE;
    engine_handle engine = {};
    REQUIRE(api->create(&info, &engine) == ENGINE_OK);
    Vector<asset::TableEntryView> entries;
    station.names.ListPrefix(StringView("/models/"), &entries);
    asset::ResourceId level;
    REQUIRE(station.names.Resolve(StringView("/levels/station"), &level));
    const auto add = [&](asset::ResourceId id)
    {
        UniquePtr<asset::ResourceReader> resource;
        REQUIRE(station.backend->Open(id, &resource).Ok());
        Vector<byte> blob;
        blob.Resize(static_cast<usize>(resource->Size()));
        REQUIRE(resource->ReadAt(0, blob.Data(), blob.Size()).Ok());
        engine_resource_add_info add_info = {};
        add_info.struct_size = sizeof(add_info);
        add_info.id = id.Value();
        add_info.bytes = blob.Data();
        add_info.size = blob.Size();
        REQUIRE(api->resource_add(engine, &add_info) == ENGINE_OK);
    };
    for (const asset::TableEntryView& entry : entries)
    {
        add(entry.id);
    }
    add(level);
    engine_handle world = {};
    REQUIRE(api->world_create(engine, &world) == ENGINE_OK);
    u64 root = 0;
    size_t total = 0;
    CHECK(api->level_spawn(world, level.Value(), nullptr, &root, nullptr, 0, &total) == ENGINE_OK);
    CHECK(total > 200);
    REQUIRE(api->world_destroy(world) == ENGINE_OK);
    REQUIRE(api->destroy(engine) == ENGINE_OK);
}

TEST_CASE("Game level: each crate's collider is the size of the crate that is drawn", "[game][level]")
{
    Station station;
    REQUIRE(station.Load());
    u32 checked = 0;
    for (u32 n = 0; n < 10; ++n)
    {
        Array<char, 32> names[3];
        FormatTo(names[0].Data(), names[0].Size(), "crate%02u", n);
        FormatTo(names[1].Data(), names[1].Size(), "crate%02u_lid", n);
        FormatTo(names[2].Data(), names[2].Size(), "crate%02u_block", n);
        ecs::LocalTransform at[3];
        asset::ResourceId meshes[2];
        asset::StaticCollider collider;
        u32 found = 0;
        station.world.Query<ecs::Read<asset::EntityName>, ecs::Read<ecs::LocalTransform>>().ForEach(
            [&](ecs::Entity entity, const asset::EntityName& name, const ecs::LocalTransform& t)
            {
                for (u32 i = 0; i < 3; ++i)
                {
                    if (name.name.View() == StringView(names[i].Data()))
                    {
                        at[i] = t;
                        ++found;
                        if (i < 2)
                        {
                            meshes[i] = asset::ResourceId::FromValue(
                                station.world.Peek<asset::MeshReference>(entity)->mesh.id);
                        }
                        else
                        {
                            collider = *station.world.Peek<asset::StaticCollider>(entity);
                        }
                    }
                }
            });
        REQUIRE(found == 3);
        // The drawn crate's box in its own space: the body and the lid, which is its child.
        Vec3 lo(1e9f, 1e9f, 1e9f);
        Vec3 hi(-1e9f, -1e9f, -1e9f);
        for (u32 i = 0; i < 2; ++i)
        {
            UniquePtr<asset::ResourceReader> resource;
            REQUIRE(station.backend->Open(meshes[i], &resource).Ok());
            Vector<byte> blob;
            blob.Resize(static_cast<usize>(resource->Size()));
            REQUIRE(resource->ReadAt(0, blob.Data(), blob.Size()).Ok());
            asset::MeshView mesh;
            REQUIRE(mesh.Open(ByteSpan(blob.Data(), blob.Size()), station.types).Ok());
            const Vec3 offset = i == 0 ? Vec3(0, 0, 0)
                                       : Vec3(static_cast<f32>(at[1].position.x), static_cast<f32>(at[1].position.y),
                                              static_cast<f32>(at[1].position.z));
            const Vec3 a = offset + Vec3(mesh.BoundsMin()[0], mesh.BoundsMin()[1], mesh.BoundsMin()[2]);
            const Vec3 b = offset + Vec3(mesh.BoundsMax()[0], mesh.BoundsMax()[1], mesh.BoundsMax()[2]);
            lo = Vec3(Min(lo.x, a.x), Min(lo.y, a.y), Min(lo.z, a.z));
            hi = Vec3(Max(hi.x, b.x), Max(hi.y, b.y), Max(hi.z, b.z));
        }
        INFO(names[0].Data());
        const f32 scale = at[0].scale.x;
        CHECK(Abs(collider.half_extents.x - (hi.x - lo.x) * 0.5f * scale) < 0.1f);
        CHECK(Abs(collider.half_extents.y - (hi.y - lo.y) * 0.5f * scale) < 0.1f);
        CHECK(Abs(collider.half_extents.z - (hi.z - lo.z) * 0.5f * scale) < 0.1f);
        CHECK(Abs(static_cast<f32>(at[2].position.y) - collider.half_extents.y) < 0.01f);  // it stands on the floor
        ++checked;
    }
    CHECK(checked == 10);
}
