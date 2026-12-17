// The C API's navigation walks agents exactly as the navigation module does on its own, and the fixture of the C
// sample is the blob its source text makes.
#include <catch2/catch_test_macros.hpp>

#include "asset/blob.h"
#include "containers/shared_bytes.h"
#include "containers/vector.h"
#include "cstr/cstr.h"
#include "ecs/transform.h"
#include "ecs/world.h"
#include "engine/engine_c.h"
#include "io/file.h"
#include "io/path.h"
#include "nav_source.h"
#include "navigation/nav_blob.h"
#include "navigation/nav_components.h"
#include "navigation/nav_mesh.h"
#include "navigation/nav_system.h"
#include "string_view.h"

using namespace vse;

namespace
{

constexpr u32 kNaAgents = 12;
constexpr u32 kNaFrames = 2400;
// The hash of the walk, the one host_navigation.c holds as EXPECTED_HASH.
constexpr u64 kNaHash = 0xba7d464d56375b58ull;

Vector<byte> NaRead(const char* name)
{
    io::Path path;
    REQUIRE(io::Path::Parse(StringView(name, CStrLength(name)), io::NativePathStyle(), &path));
    Vector<u8> bytes;
    REQUIRE(io::ReadFile(path, &bytes).Ok());
    Vector<byte> out;
    out.Resize(bytes.Size());
    for (usize i = 0; i < bytes.Size(); ++i)
    {
        out[i] = static_cast<byte>(bytes[i]);
    }
    return out;
}

// The walk of the sample through the module alone.
u64 NaDirect(const Vector<byte>& blob)
{
    asset::TypeRegistry types;
    nav::NavBlobView view;
    REQUIRE(view.Open(CopyShared(blob), types) == nav::Status::Ok);
    nav::NavMesh mesh;
    REQUIRE(mesh.LoadBlob(view) == nav::Status::Ok);
    nav::NavSystem nav_system(&mesh, nullptr, nav::NavSystemConfig());
    ecs::World world;
    const ecs::Entity spare = world.Create();  // the sample makes and destroys one entity before the walk
    REQUIRE(world.Destroy(spare) == ecs::Status::Ok);
    for (u32 i = 0; i < kNaAgents; ++i)
    {
        ecs::LocalTransform at;
        at.position = Vec3d(2.0 + 0.8 * static_cast<f64>(i), 1.0, 2.0);
        nav::NavAgent agent;
        agent.radius = 0.25f;
        agent.settle_radius = 1.0f;
        nav::NavGoal goal;
        goal.point = Vec3(28.0f + 0.8f * static_cast<f32>(i), 1.0f, 36.0f);
        world.Create(at, agent, goal);
    }
    for (u32 f = 0; f < kNaFrames; ++f)
    {
        nav_system.Update(world, static_cast<f32>(1.0 / 60.0));
        nav_system.ClearEvents();
    }
    return nav_system.StateHash();
}

// The same walk through the C API's table.
u64 NaThroughApi(const Vector<byte>& blob)
{
    const engine_api* api = nullptr;
    REQUIRE(engine_get_api(ENGINE_ABI_VERSION_MAJOR, ENGINE_ABI_VERSION_MINOR, sizeof(engine_api), &api) == ENGINE_OK);
    engine_create_info info = {};
    info.struct_size = sizeof(info);
    info.flags = ENGINE_CREATE_LOG_SUPPRESS_CONSOLE;
    engine_handle engine = {};
    REQUIRE(api->create(&info, &engine) == ENGINE_OK);
    engine_handle world = {};
    REQUIRE(api->world_create(engine, &world) == ENGINE_OK);
    REQUIRE(api->nav_load(world, blob.Data(), blob.Size()) == ENGINE_OK);
    u64 spare = 0;
    REQUIRE(api->entity_create(world, &spare) == ENGINE_OK);
    REQUIRE(api->entity_destroy(world, spare) == ENGINE_OK);
    for (u32 i = 0; i < kNaAgents; ++i)
    {
        u64 key = 0;
        REQUIRE(api->entity_create(world, &key) == ENGINE_OK);
        engine_transform t = {};
        t.struct_size = sizeof(t);
        t.position[0] = 2.0 + 0.8 * static_cast<f64>(i);
        t.position[1] = 1.0;
        t.position[2] = 2.0;
        t.rotation[3] = 1.0f;
        t.scale[0] = t.scale[1] = t.scale[2] = 1.0f;
        REQUIRE(api->component_set(world, key, ENGINE_COMPONENT_TRANSFORM, &t) == ENGINE_OK);
        engine_nav_agent agent = {};
        agent.struct_size = sizeof(agent);
        agent.radius = 0.25f;
        agent.settle_radius = 1.0f;
        REQUIRE(api->nav_add_agent(world, key, &agent) == ENGINE_OK);
        const float goal[3] = {28.0f + 0.8f * static_cast<f32>(i), 1.0f, 36.0f};
        REQUIRE(api->nav_set_goal(world, key, goal) == ENGINE_OK);
    }
    engine_frame_info frame = {};
    frame.struct_size = sizeof(frame);
    frame.delta_seconds = 1.0 / 60.0;
    for (u32 f = 0; f < kNaFrames; ++f)
    {
        REQUIRE(api->frame(engine, &frame, nullptr) == ENGINE_OK);
    }
    u64 hash = 0;
    REQUIRE(api->nav_state_hash(world, &hash) == ENGINE_OK);
    REQUIRE(api->world_destroy(world) == ENGINE_OK);
    REQUIRE(api->destroy(engine) == ENGINE_OK);
    return hash;
}

}  // namespace

TEST_CASE("C API navigation: the walk through the table is the module's own walk", "[engine_c][navigation]")
{
    const Vector<byte> blob = NaRead(NAV_FIXTURE);
    const u64 direct = NaDirect(blob);
    CHECK(direct == kNaHash);
    CHECK(NaThroughApi(blob) == direct);
}

TEST_CASE("C API navigation: the fixture of the sample is what its source text makes", "[engine_c][navigation]")
{
    const Vector<byte> source = NaRead(NAV_FIXTURE_SOURCE);
    const Vector<byte> fixture = NaRead(NAV_FIXTURE);
    asset::TypeRegistry types;
    Vector<byte> minted;
    asset::NavSourceError error;
    const asset::Status status = asset::MintNavMesh(
        StringView(reinterpret_cast<const char*>(source.Data()), source.Size()),
        [](void*, StringView, Vector<byte>*) { return false; }, nullptr, types, &minted, &error);
    REQUIRE(status.Ok());
    REQUIRE(minted.Size() == fixture.Size());
    bool same = true;
    for (usize i = 0; i < minted.Size(); ++i)
    {
        same = same && minted[i] == fixture[i];
    }
    CHECK(same);
}
