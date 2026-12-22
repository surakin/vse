// The particle system over an ECS world: emitter entities play, follow, sleep, wake, drain and are saved.
#include <catch2/catch_test_macros.hpp>

#include "lang/limits.h"
#include "asset/cpu_loaders.h"
#include "asset/memory_backend.h"
#include "asset/resource_manager.h"
#include "containers/unique_ptr.h"
#include "containers/vector.h"
#include "ecs/transform.h"
#include "ecs/world.h"
#include "jobs/scheduler.h"
#include "lang/scalar.h"
#include "particles/particles.h"
#include "spatial/components.h"
#include "storage/builtin_components.h"
#include "storage/identity.h"
#include "storage/memory_store.h"
#include "storage/world_storage.h"

using namespace vse;
using namespace vse::particles;
using asset::ResourceId;

namespace
{

constexpr f32 kStep = 1.0f / 60.0f;

struct SystemRig
{
    asset::TypeRegistry types;
    asset::HostMemoryBackend backend;
    UniquePtr<asset::ResourceManager> manager;

    SystemRig() : types(), backend(types, u64{16} << 20)
    {
        asset::ManagerConfig config;
        config.buffer_pool_bytes = u64{16} << 20;
        manager = MakeUnique<asset::ResourceManager>(types, config);
        asset::RegisterCpuLoaders(manager.Get());
        RegisterParticleLoader(manager.Get());
        REQUIRE(manager->Mount(StringView("/"), &backend, 0).Ok());
        // 1: a looping effect of two emitters; 2: a one-shot.
        EmitterEntry e[2];
        e[0].name[0] = 'a';
        e[0].desc.capacity = 200;
        e[0].desc.spawn.rate = 60.0f;
        e[0].desc.lifetime = {1.0f, 1.0f};
        e[1] = e[0];
        e[1].name[0] = 'b';
        e[1].offset = Vec3(1.0f, 0.0f, 0.0f);
        Add(1, Span<const EmitterEntry>(e, 2));
        e[0].desc.spawn.looping = false;
        e[0].desc.spawn.duration = 0.5f;
        Add(2, Span<const EmitterEntry>(e, 1));
    }

    void Add(u64 id, Span<const EmitterEntry> entries)
    {
        Vector<byte> blob;
        REQUIRE(WriteBlob(types, ResourceId::FromValue(id), entries, &blob) == Status::Ok);
        REQUIRE(backend.Add(ResourceId::FromValue(id), ByteSpan(blob.Data(), blob.Size())).Ok());
    }
};

ecs::Entity Place(ecs::World& world, u64 asset, const Vec3d& at, const ParticleEmitter* values = nullptr)
{
    ParticleEmitter c = values != nullptr ? *values : ParticleEmitter();
    c.asset = asset;
    ecs::LocalTransform local;
    local.position = at;
    ecs::WorldTransform placed;
    placed.matrix = local.ToMatrix();
    placed.position = at;
    return world.Create(local, placed, c);
}

void MoveTo(ecs::World& world, ecs::Entity e, const Vec3d& at)
{
    ecs::WorldTransform* t = world.Get<ecs::WorldTransform>(e);
    t->position = at;
    t->matrix.col[3] = Vec4(static_cast<f32>(at.x), static_cast<f32>(at.y), static_cast<f32>(at.z), 1.0f);
}

void Run(ParticleSystem& player, ecs::World& world, u32 frames)
{
    for (u32 i = 0; i < frames; ++i)
    {
        player.Update(world, kStep);
    }
}

// The clip cube of an identity projection: x and y in -1 to 1, z in 0 to 1.
Frustum NearOrigin()
{
    return Frustum::FromViewProjection(Mat4::Identity());
}

}  // namespace

TEST_CASE("Particle system: an emitter entity plays its effect, follows the entity and ends with it",
          "[particles][system]")
{
    SystemRig rig;
    ParticleWorld particles(ParticleConfig(), nullptr);
    ParticleSystem player(&particles, rig.manager.Get());
    ecs::World world;
    const ecs::Entity e = Place(world, 1, Vec3d(5.0, 0.0, 0.0));
    Run(player, world, 90);
    REQUIRE(particles.EmitterCount() == 2);
    const ParticleState* state = world.Get<ParticleState>(e);
    REQUIRE(state != nullptr);
    CHECK(state->status == ParticleEntityStatus::Playing);
    CHECK(state->live >= 110);
    CHECK(player.Visible().Size() == 2);
    CHECK(world.Get<spatial::SpatialBounds>(e) != nullptr);
    CHECK(world.Get<ParticleBounds>(e)->max.x > 1.0f);
    CHECK(Abs(world.Get<ParticleEmitter>(e)->age - 1.5f) < 0.01f);
    // The second emitter sits one metre along the entity's x.
    const CpuEmitterState* second = particles.State(player.Visible()[1].handle);
    CHECK(Abs(second->buffer.position_x[second->buffer.Slot(second->buffer.count - 1)] - 6.0f) < 0.2f);
    MoveTo(world, e, Vec3d(20.0, 0.0, 0.0));
    Run(player, world, 2);
    CHECK(second->buffer.position_x[second->buffer.Slot(second->buffer.count - 1)] > 20.0f);

    // Removed: it drains, then its emitters are gone.
    REQUIRE(world.Destroy(e) == ecs::Status::Ok);
    Run(player, world, 1);
    CHECK(particles.EmitterCount() == 2);
    CHECK(player.Visible().Size() == 2);
    Run(player, world, 90);
    CHECK(particles.EmitterCount() == 0);

    ParticleEmitter kill;
    kill.stop_mode = ParticleStopMode::Kill;
    const ecs::Entity k = Place(world, 1, Vec3d(0.0, 0.0, 0.0), &kill);
    Run(player, world, 10);
    CHECK(particles.EmitterCount() == 2);
    REQUIRE(world.Destroy(k) == ecs::Status::Ok);
    Run(player, world, 1);
    CHECK(particles.EmitterCount() == 0);
}

TEST_CASE("Particle system: out of sight an emitter sleeps and catches up, or is killed", "[particles][system]")
{
    SystemRig rig;
    ParticleWorld particles(ParticleConfig(), nullptr);
    ParticleSystem player(&particles, rig.manager.Get());
    ecs::World world;
    player.SetView(NearOrigin(), Vec3(0.0f, 0.0f, 0.0f));
    const ecs::Entity near_one = Place(world, 1, Vec3d(0.0, 0.0, 0.5));
    const ecs::Entity far_one = Place(world, 1, Vec3d(100.0, 0.0, 0.0));
    ParticleEmitter kill;
    kill.offscreen = ParticleOffscreen::Kill;
    kill.kill_delay = 0.5f;
    const ecs::Entity doomed = Place(world, 1, Vec3d(100.0, 0.0, 0.0), &kill);
    Run(player, world, 60);
    CHECK(player.Visible().Size() == 2);
    CHECK(world.Get<ParticleState>(near_one)->live > 100);
    CHECK(world.Get<ParticleState>(far_one)->status == ParticleEntityStatus::Sleeping);
    CHECK(world.Get<ParticleState>(far_one)->live == 0);
    CHECK(world.Get<ParticleState>(doomed)->status == ParticleEntityStatus::Ended);

    // Woken, it is not found empty: the second it slept is run.
    MoveTo(world, far_one, Vec3d(0.0, 0.0, 0.5));
    Run(player, world, 1);
    CHECK(world.Get<ParticleState>(far_one)->status == ParticleEntityStatus::Playing);
    CHECK(world.Get<ParticleState>(far_one)->live > 100);
    CHECK(player.Visible().Size() == 4);
}

TEST_CASE("Particle system: a one-shot entity killed out of sight goes too", "[particles][system]")
{
    SystemRig rig;
    ParticleWorld particles(ParticleConfig(), nullptr);
    ParticleSystem player(&particles, rig.manager.Get());
    ecs::World world;
    player.SetView(NearOrigin(), Vec3(0.0f, 0.0f, 0.0f));
    ParticleEmitter once;
    once.offscreen = ParticleOffscreen::Kill;
    once.kill_delay = 0.2f;
    once.remove_when_done = true;
    const ecs::Entity e = Place(world, 1, Vec3d(100.0, 0.0, 0.0), &once);
    Run(player, world, 60);
    CHECK_FALSE(world.Exists(e));
    CHECK(particles.EmitterCount() == 0);
}

TEST_CASE("Particle system: distance lowers the rate, commands act, and failures are events", "[particles][system]")
{
    SystemRig rig;
    ParticleWorld particles(ParticleConfig(), nullptr);
    ParticleSystem player(&particles, rig.manager.Get());
    ecs::World world;
    const ecs::Entity near_one = Place(world, 1, Vec3d(0.0, 0.0, 0.5));
    ParticleEmitter lod;
    lod.lod_near = 1.0f;
    lod.lod_far = 2.0f;
    lod.lod_rate = 0.25f;
    lod.offscreen = ParticleOffscreen::Keep;
    const ecs::Entity far_one = Place(world, 1, Vec3d(10.0, 0.0, 0.0), &lod);
    player.SetView(NearOrigin(), Vec3(0.0f, 0.0f, 0.0f));
    Run(player, world, 50);
    const u32 full = world.Get<ParticleState>(near_one)->live;
    const u32 quarter = world.Get<ParticleState>(far_one)->live;
    CHECK(quarter > full / 6);
    CHECK(quarter < full / 3);

    player.ClearView();
    ParticleControl stop;
    stop.command = ParticleCommand::Stop;
    REQUIRE(world.Add<ParticleControl>(near_one, stop) == ecs::Status::Ok);
    Run(player, world, 70);
    CHECK(world.Get<ParticleControl>(near_one)->command == ParticleCommand::None);
    CHECK(!world.Get<ParticleEmitter>(near_one)->playing);
    CHECK(world.Get<ParticleState>(near_one)->live == 0);
    *world.Get<ParticleControl>(near_one) = {ParticleCommand::Burst, 30};
    Run(player, world, 1);
    CHECK(world.Get<ParticleState>(near_one)->live == 60);  // both emitters

    const ecs::Entity missing = Place(world, 999, Vec3d(0.0, 0.0, 0.0));
    Run(player, world, 1);
    REQUIRE(player.Events().Size() == 1);
    CHECK(player.Events()[0].kind == ParticleSystemEventKind::LoadFailed);
    CHECK(world.Get<ParticleState>(missing)->status == ParticleEntityStatus::NoAsset);
    Run(player, world, 1);
    CHECK(player.Events().Empty());  // said once
    // Another asset is another effect.
    world.Get<ParticleEmitter>(missing)->asset = 2;
    Run(player, world, 5);
    CHECK(world.Get<ParticleState>(missing)->status == ParticleEntityStatus::Playing);
    CHECK(world.Get<ParticleState>(missing)->live >= 4);
}

TEST_CASE("Particle system: 100 emitter entities give one hash at 1 and 4 threads", "[particles][system]")
{
    SystemRig rig;
    u64 hashes[2] = {};
    for (u32 run = 0; run < 2; ++run)
    {
        jobs::Scheduler::Config cfg;
        cfg.participants = run == 0 ? 1 : 4;
        jobs::Scheduler scheduler(cfg);
        ParticleWorld particles(ParticleConfig(), &scheduler);
        ParticleSystem player(&particles, rig.manager.Get());
        ecs::World world;
        Vector<ecs::Entity> made;
        for (u32 i = 0; i < 100; ++i)
        {
            made.Push(Place(world, 1 + i % 2, Vec3d(static_cast<f64>(i), 0.0, 0.0)));
        }
        for (u32 frame = 0; frame < 40; ++frame)
        {
            MoveTo(world, made[frame], Vec3d(static_cast<f64>(frame), 1.0, 0.0));
            player.Update(world, kStep);
        }
        hashes[run] = particles.Hash();
    }
    CHECK(hashes[0] == hashes[1]);
}

TEST_CASE("Particle system: a saved world loads and plays the same particles", "[particles][system]")
{
    SystemRig rig;
    storage::ComponentRegistry registry;
    REQUIRE(storage::RegisterBuiltinComponents(&registry).Ok());
    REQUIRE(RegisterParticleComponents(&registry));
    storage::MemoryStore store;
    storage::WorldStorage saver(registry, store);
    const storage::EntityKey key = storage::KeyGenerator::Seeded(5).Next();

    ParticleWorld particles(ParticleConfig(), nullptr);
    ParticleSystem player(&particles, rig.manager.Get());
    ecs::World world;
    storage::KeyIndex index;
    const ecs::Entity e = Place(world, 1, Vec3d(2.0, 0.0, 0.0));
    REQUIRE(index.Assign(world, e, key).Ok());
    Run(player, world, 60);
    REQUIRE(saver.Save(world, index, storage::SaveOptions(), nullptr).Ok());

    ecs::World loaded;
    storage::KeyIndex loaded_index;
    REQUIRE(saver.Load(loaded, loaded_index, storage::LoadOptions(), nullptr).Ok());
    const ecs::Entity back = loaded_index.Find(key);
    const ParticleEmitter* c = loaded.Get<ParticleEmitter>(back);
    REQUIRE(c != nullptr);
    CHECK(c->asset == 1);
    CHECK(c->playing);
    CHECK(Abs(c->age - 1.0f) < 0.01f);
    // The world transform is derived: the host's transform system gives it; here by hand.
    ecs::WorldTransform placed;
    placed.position = loaded.Get<ecs::LocalTransform>(back)->position;
    placed.matrix = loaded.Get<ecs::LocalTransform>(back)->ToMatrix();
    if (ecs::WorldTransform* has = loaded.Get<ecs::WorldTransform>(back))
    {
        *has = placed;
    }
    else
    {
        REQUIRE(loaded.Add<ecs::WorldTransform>(back, placed) == ecs::Status::Ok);
    }
    ParticleWorld particles2(ParticleConfig(), nullptr);
    ParticleSystem player2(&particles2, rig.manager.Get());
    Run(player2, loaded, 1);
    Run(player, world, 1);
    CHECK(loaded.Get<ParticleState>(back)->live == world.Get<ParticleState>(e)->live);
    CHECK(particles2.Hash() == particles.Hash());
}

TEST_CASE("Particle system: Play starts a finished or never started one-shot, and a silent prewarm spawns nothing",
          "[particles][system]")
{
    SystemRig rig;
    EmitterEntry e;
    e.name[0] = 'p';
    e.desc.capacity = 200;
    e.desc.spawn.rate = 60.0f;
    e.desc.spawn.prewarm = true;
    e.desc.lifetime = {1.0f, 1.0f};
    rig.Add(3, Span<const EmitterEntry>(&e, 1));
    ParticleWorld particles(ParticleConfig(), nullptr);
    ParticleSystem player(&particles, rig.manager.Get());
    ecs::World world;
    ParticleEmitter quiet;
    quiet.play_on_start = false;
    const ecs::Entity smoke = Place(world, 3, Vec3d(0.0, 0.0, 0.0), &quiet);
    const ecs::Entity bang = Place(world, 2, Vec3d(0.0, 0.0, 0.0), &quiet);
    Run(player, world, 120);
    CHECK(world.Get<ParticleState>(smoke)->live == 0);
    CHECK(world.Get<ParticleState>(bang)->live == 0);
    REQUIRE(world.Add<ParticleControl>(bang, {ParticleCommand::Play, 0}) == ecs::Status::Ok);
    Run(player, world, 20);
    CHECK(world.Get<ParticleState>(bang)->live >= 18);
    Run(player, world, 120);  // done
    CHECK(world.Get<ParticleState>(bang)->live == 0);
    *world.Get<ParticleControl>(bang) = {ParticleCommand::Play, 0};
    Run(player, world, 20);
    CHECK(world.Get<ParticleState>(bang)->live >= 18);
}

TEST_CASE("Particle system: the culling box follows the entity's scale, and bounds and state follow the effect",
          "[particles][system]")
{
    SystemRig rig;
    EmitterEntry e;
    e.name[0] = 'w';
    e.desc.capacity = 100;
    e.desc.spawn.rate = 20.0f;
    e.desc.lifetime = {0.2f, 0.2f};
    e.desc.speed = {0.0f, 0.0f};
    e.offset = Vec3(2.0f, 0.0f, 0.0f);
    rig.Add(4, Span<const EmitterEntry>(&e, 1));
    ParticleWorld particles(ParticleConfig(), nullptr);
    ParticleSystem player(&particles, rig.manager.Get());
    ecs::World world;
    // The entity is 19 m left of the view and ten times its size: the emitter, 20 m along its x, is in sight.
    const ecs::Entity big = Place(world, 4, Vec3d(-19.5, 0.0, 0.5));
    world.Get<ecs::WorldTransform>(big)->matrix.col[0] = Vec4(10.0f, 0.0f, 0.0f, 0.0f);
    player.SetView(NearOrigin(), Vec3(0.0f, 0.0f, 0.0f));
    Run(player, world, 30);
    CHECK(player.Visible().Size() == 1);
    const f32 reach = world.Get<spatial::SpatialBounds>(big)->local.max.x;
    CHECK(reach > 20.0f);

    world.Get<ParticleEmitter>(big)->asset = 1;  // faster particles, another box
    Run(player, world, 1);
    CHECK(world.Get<spatial::SpatialBounds>(big)->local.max.x == world.Get<ParticleBounds>(big)->max.x);
    CHECK(world.Get<spatial::SpatialBounds>(big)->local.max.x != reach);

    world.Get<ParticleEmitter>(big)->scale = Limits<f32>::QuietNaN();  // counts as 1, and is not made again every frame
    Run(player, world, 2);
    CHECK(player.Events().Empty());
    CHECK(world.Get<ParticleState>(big)->status != ParticleEntityStatus::Refused);

    REQUIRE(world.Remove<ParticleEmitter>(big) == ecs::Status::Ok);
    Run(player, world, 1);
    CHECK(!world.Has<ParticleState>(big));
    CHECK(!world.Has<ParticleBounds>(big));
    CHECK(!world.Has<spatial::SpatialBounds>(big));
}

TEST_CASE("Particle system: an effect minted again with fewer emitters is played as it now is", "[particles][system]")
{
    SystemRig rig;
    ParticleWorld particles(ParticleConfig(), nullptr);
    ParticleSystem player(&particles, rig.manager.Get());
    ecs::World world;
    const ecs::Entity e = Place(world, 1, Vec3d(0.0, 0.0, 0.0));
    Run(player, world, 10);
    REQUIRE(particles.EmitterCount() == 2);
    EmitterEntry one;
    one.name[0] = 'z';
    one.desc.spawn.rate = 60.0f;
    Vector<byte> blob;
    REQUIRE(WriteBlob(rig.types, ResourceId::FromValue(1), Span<const EmitterEntry>(&one, 1), &blob) == Status::Ok);
    REQUIRE(rig.backend.Replace(ResourceId::FromValue(1), ByteSpan(blob.Data(), blob.Size())).Ok());
    Vector<asset::ReloadResult> results;
    REQUIRE(rig.manager->PollChanges(&results).Ok());
    REQUIRE(results.Size() == 1);
    Run(player, world, 2);
    CHECK(particles.EmitterCount() == 1);
    CHECK(player.Visible().Size() == 1);
    CHECK(world.Get<ParticleState>(e)->status == ParticleEntityStatus::Playing);
}

TEST_CASE("Particle system: the culling box reaches along a chain of sub-emitters", "[particles][system]")
{
    SystemRig rig;
    EmitterEntry chain[3];
    for (u32 i = 0; i < 3; ++i)
    {
        chain[i].name[0] = static_cast<char>('a' + i);
        chain[i].desc.capacity = 100;
        chain[i].desc.spawn.rate = i == 0 ? 10.0f : 0.0f;
        chain[i].desc.lifetime = {1.0f, 1.0f};
        chain[i].desc.speed = {10.0f, 10.0f};
    }
    for (u32 i = 0; i < 2; ++i)
    {
        chain[i].link_count = 1;
        chain[i].links[0].emitter = i + 1;
    }
    rig.Add(5, Span<const EmitterEntry>(chain, 3));
    ParticleWorld particles(ParticleConfig(), nullptr);
    ParticleSystem player(&particles, rig.manager.Get());
    ecs::World world;
    const ecs::Entity e = Place(world, 5, Vec3d(0.0, 0.0, 0.0));
    Run(player, world, 1);
    // Three flights of at least 10 m each.
    CHECK(world.Get<ParticleBounds>(e)->max.x >= 30.0f);
}

TEST_CASE("Particle system: a local emitter's last events still know where it was", "[particles][system]")
{
    SystemRig rig;
    EmitterEntry entry;
    entry.name[0] = 'l';
    entry.desc.capacity = 100;
    entry.desc.space = SimulationSpace::Local;
    entry.desc.spawn.rate = 60.0f;
    entry.desc.lifetime = {0.5f, 0.5f};
    entry.events = ParticleEventBit(ParticleEventKind::Death);
    rig.Add(3, Span<const EmitterEntry>(&entry, 1));
    ParticleWorld particles(ParticleConfig(), nullptr);
    ParticleSystem player(&particles, rig.manager.Get());
    ecs::World world;
    const ecs::Entity e = Place(world, 3, Vec3d(10.0, 0.0, 0.0));
    Run(player, world, 20);
    world.Destroy(e);
    u32 late = 0;
    for (u32 i = 0; i < 90; ++i)
    {
        particles.ClearEvents();
        player.Update(world, kStep);
        for (const auto& event : particles.Events())
        {
            CHECK(player.OriginOf(event.emitter).x == 10.0f);
            ++late;
        }
    }
    CHECK(particles.EmitterCount() == 0);
    CHECK(late > 0);
}

TEST_CASE("Particle system: an effect loaded again on an entity keeps the system's bounds its own",
          "[particles][system]")
{
    SystemRig rig;
    ParticleWorld particles(ParticleConfig(), nullptr);
    ParticleSystem player(&particles, rig.manager.Get());
    ecs::World world;
    const ecs::Entity e = Place(world, 2, Vec3d(0.0, 0.0, 0.0));
    Run(player, world, 5);
    const f32 small = world.Get<spatial::SpatialBounds>(e)->local.max.x;
    world.Get<ParticleEmitter>(e)->asset = 1;  // the wider effect
    player.Remake(e);
    Run(player, world, 2);
    CHECK(world.Get<spatial::SpatialBounds>(e)->local.max.x > small);
    CHECK(world.Get<spatial::SpatialBounds>(e)->local.max.x == world.Get<ParticleBounds>(e)->max.x);
    world.Remove<ParticleEmitter>(e);
    Run(player, world, 2);
    CHECK_FALSE(world.Has<spatial::SpatialBounds>(e));
}

TEST_CASE("Particle system: a new scale or priority changes the playing emitters and does not start them again",
          "[particles][system]")
{
    SystemRig rig;
    ParticleWorld particles(ParticleConfig(), nullptr);
    ParticleSystem player(&particles, rig.manager.Get());
    ecs::World world;
    const ecs::Entity e = Place(world, 1, Vec3d(0.0, 0.0, 0.0));
    Run(player, world, 30);
    const ParticleHandle first = player.Visible()[0].handle;
    const f32 reach = world.Get<ParticleBounds>(e)->max.x;
    world.Get<ParticleEmitter>(e)->scale = 3.0f;
    world.Get<ParticleEmitter>(e)->priority = 7;
    Run(player, world, 1);
    CHECK(player.Visible()[0].handle == first);
    CHECK(particles.Description(first)->size.max == 0.1f * 3.0f);
    CHECK(particles.Priority(first) == 7);
    // The same box as an effect that was that large from the start.
    ParticleEmitter large;
    large.scale = 3.0f;
    const ecs::Entity other = Place(world, 1, Vec3d(0.0, 0.0, 0.0), &large);
    Run(player, world, 1);
    CHECK(world.Get<ParticleBounds>(e)->max.x == world.Get<ParticleBounds>(other)->max.x);
    CHECK(world.Get<ParticleBounds>(e)->max.x > reach);
}

TEST_CASE("Particle system: an entity's emitters are listed also while out of sight", "[particles][system]")
{
    SystemRig rig;
    ParticleWorld particles(ParticleConfig(), nullptr);
    ParticleSystem player(&particles, rig.manager.Get());
    ecs::World world;
    player.SetView(NearOrigin(), Vec3(0.0f, 0.0f, 0.0f));
    const ecs::Entity e = Place(world, 1, Vec3d(100.0, 0.0, 0.0));
    Run(player, world, 5);
    CHECK(player.Visible().Empty());
    Vector<ParticleInstance> own;
    player.Emitters(e, &own);
    CHECK(own.Size() == 2);
}

TEST_CASE("Particle system: an effect that has finished does not report it again when it is made again",
          "[particles][system]")
{
    SystemRig rig;
    EmitterEntry once;
    once.name[0] = 'o';
    once.desc.capacity = 16;
    once.desc.spawn.rate = 60.0f;
    once.desc.spawn.looping = false;
    once.desc.spawn.duration = 0.1f;
    once.desc.lifetime = {0.1f, 0.1f};
    once.events = ParticleEventBit(ParticleEventKind::Finished);
    rig.Add(3, Span<const EmitterEntry>(&once, 1));
    ParticleWorld particles(ParticleConfig(), nullptr);
    ParticleSystem player(&particles, rig.manager.Get());
    ecs::World world;
    const ecs::Entity e = Place(world, 3, Vec3d(0.0, 0.0, 0.0));
    u32 finished = 0;
    const auto run = [&](u32 frames)
    {
        for (u32 i = 0; i < frames; ++i)
        {
            Run(player, world, 1);
            finished += static_cast<u32>(particles.Events().Size());
        }
    };
    run(60);
    REQUIRE(finished == 1);
    player.Remake(e);  // as after a load: the entity keeps its age
    run(10);
    CHECK(finished == 1);
}

TEST_CASE("Particle system: a smaller scale shrinks the box only when the particles born larger are gone",
          "[particles][system]")
{
    SystemRig rig;
    ParticleWorld particles(ParticleConfig(), nullptr);
    ParticleSystem player(&particles, rig.manager.Get());
    ecs::World world;
    ParticleEmitter large;
    large.scale = 3.0f;
    const ecs::Entity e = Place(world, 1, Vec3d(0.0, 0.0, 0.0), &large);
    const ecs::Entity small_one = Place(world, 1, Vec3d(0.0, 0.0, 0.0));
    Run(player, world, 10);
    const f32 wide = world.Get<ParticleBounds>(e)->max.x;
    world.Get<ParticleEmitter>(e)->scale = 1.0f;
    Run(player, world, 2);
    CHECK(world.Get<ParticleBounds>(e)->max.x == wide);
    Run(player, world, 90);  // longer than the second a particle lives
    CHECK(world.Get<ParticleBounds>(e)->max.x == world.Get<ParticleBounds>(small_one)->max.x);
}
