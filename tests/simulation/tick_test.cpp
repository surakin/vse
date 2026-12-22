// The order of a tick, and a world of physics, scripts, navigation and particles run through it: the same state at any
// thread count and however the frames cut the time into ticks.
#include <catch2/catch_test_macros.hpp>

#include "asset/cpu_loaders.h"
#include "asset/memory_backend.h"
#include "asset/resource_manager.h"
#include "cstr/cstr.h"
#include "ecs/schedule.h"
#include "ecs/transform.h"
#include "jobs/scheduler.h"
#include "loop/main_loop.h"
#include "navigation/nav_system.h"
#include "particles/particles.h"
#include "physics/character_set.h"
#include "path_world.h"
#include "physics/system.h"
#include "physics/world.h"
#include "script/backend_registry.h"
#include "script/bindings.h"
#include "script/component_catalog.h"
#include "script/luajit/luajit_backend.h"
#include "script/script_runtime.h"
#include "simulation/system_stages.h"
#include "storage/builtin_components.h"

using namespace vse;

namespace
{

constexpr u64 kSecond = 1000000000;

struct OrderStages : sim::TickStages
{
    String<HeapAllocator> trail{HeapAllocator::Default()};
    void Start(const sim::TickTime&) override { trail.Append("a"); }
    void Animate(const sim::TickTime&) override { trail.Append("b"); }
    void Navigate(const sim::TickTime&) override { trail.Append("c"); }
    void Scripts(const sim::TickTime&) override { trail.Append("d"); }
    void PhysicsFollow(const sim::TickTime&) override { trail.Append("e"); }
    void Schedule(const sim::TickTime&) override { trail.Append("f"); }
    void Particles(const sim::TickTime&) override { trail.Append("g"); }
    void AfterSchedule(const sim::TickTime&) override { trail.Append("h"); }
    void PhysicsSettle(const sim::TickTime&) override { trail.Append("i"); }
    void PhysicsEvents(const sim::TickTime&) override { trail.Append("j"); }
    void Audio(const sim::TickTime&) override { trail.Append("k"); }
    void End(const sim::TickTime&) override { trail.Append("l"); }
};

struct Tally
{
    i32 fixed = 0;
    i32 updates = 0;
};

const char* const kScripts = R"LUA(
behavior('zone', {
  on_create = function(self)
    event.on('on_trigger_enter', function(me, info)
      component.set(me.entity, 'tally', { fixed = 1, updates = 0 })
    end)
  end,
})
behavior('counter', {
  on_fixed_update = function(self, dt)
    local t = component.get(self.entity, 'tally')
    component.set(self.entity, 'tally', { fixed = t.fixed + 1, updates = t.updates })
  end,
  on_update = function(self, dt)
    local t = component.get(self.entity, 'tally')
    component.set(self.entity, 'tally', { fixed = t.fixed, updates = t.updates + 1 })
  end,
})
)LUA";

jobs::Scheduler::Config SchedulerConfig(usize threads)
{
    jobs::Scheduler::Config config;
    config.participants = threads;
    config.pin = false;
    return config;
}

struct Scene
{
    jobs::Scheduler scheduler;
    storage::ComponentRegistry registry;
    script::ComponentCatalog catalog;
    script::BindingRegistry bindings;
    UniquePtr<script::Backend> backend = script::luajit::CreateLuaJitBackend();
    asset::TypeRegistry types;
    asset::HostMemoryBackend files;
    UniquePtr<asset::ResourceManager> manager;
    PathWorld ground;
    ecs::World world;
    ecs::Schedule schedule;
    UniquePtr<script::ScriptRuntime> scripts;
    UniquePtr<nav::NavSystem> navigation;
    particles::ParticleWorld effects;
    UniquePtr<particles::ParticleSystem> player;
    ecs::Entity counter;
    ecs::Entity box;
    UniquePtr<physics::CharacterSet> characters;  // destroyed before the world whose physics it hooks into
    UniquePtr<sim::SystemStages> stages;

    Scene(usize threads, u32 rate)
        : scheduler(SchedulerConfig(threads)), catalog(&registry), files(types, u64{16} << 20),
          effects(particles::ParticleConfig(), &scheduler)
    {
        REQUIRE(storage::RegisterBuiltinComponents(&registry).Ok());
        REQUIRE(registry
                    .Register<Tally>({.id = 2201,
                                      .name = "tally",
                                      .fields = {storage::Field<&Tally::fixed>("fixed"),
                                                 storage::Field<&Tally::updates>("updates")}})
                    .Ok());
        REQUIRE(script::RegisterStandardBindings(&bindings));
        script::ScriptRuntimeConfig config;
        config.backend = backend.Get();
        config.bindings = &bindings;
        config.partitions = 16;
        config.components = &catalog;
        scripts = MakeUnique<script::ScriptRuntime>(config);
        scripts->AddScript("scripts",
                           CopyShared(ByteSpan(reinterpret_cast<const byte*>(kScripts), CStrLength(kScripts))));

        // A floor and a falling box.
        world.SetResource(ecs::TransformReport{});
        world.SetResource(physics::PhysicsWorld());
        schedule.Add(physics::MakePhysicsStepSystem(physics::StepMode::OnePerRun));
        schedule.Add(ecs::MakeTransformSystem("transforms").InStage(ecs::kPostUpdate));
        schedule.SetScheduler(&scheduler);
        REQUIRE(schedule.Build().ok);
        const auto body = [&](const Vec3d& at, physics::BodyType type, const Vec3& half)
        {
            ecs::LocalTransform local;
            local.position = at;
            physics::RigidBody rigid;
            rigid.type = type;
            physics::Collider collider;
            collider.shape = physics::Shape::MakeBox(half);
            const ecs::Entity e = ecs::CreateTransformEntity(world, local);
            world.Add(e, rigid);
            world.Add(e, collider);
            return e;
        };
        body(Vec3d(0.0, -0.5, 0.0), physics::BodyType::Static, Vec3(20.0f, 0.5f, 20.0f));
        box = body(Vec3d(0.0, 4.0, 0.0), physics::BodyType::Dynamic, Vec3(0.5f, 0.5f, 0.5f));

        counter = ecs::CreateTransformEntity(world, ecs::LocalTransform());
        world.Add(counter, Tally());
        world.Add(counter, script::ScriptComponent("counter"));

        ground.Quad(0, 0, 40, 40, 1.0f);
        ground.Bake(40.0f);
        nav::NavSystemConfig nav_config;
        nav_config.fixed_step = static_cast<f32>(1.0 / static_cast<f64>(rate));
        navigation = MakeUnique<nav::NavSystem>(&ground.mesh, &scheduler, nav_config);
        for (u32 i = 0; i < 8; ++i)
        {
            ecs::LocalTransform local;
            local.position = Vec3d(2.0 + static_cast<f64>(i), 1.0, 2.0);
            const ecs::Entity agent = ecs::CreateTransformEntity(world, local);
            world.Add(agent, nav::NavAgent());
            nav::NavGoal goal;
            goal.point = Vec3(36.0f - static_cast<f32>(i), 1.0f, 36.0f);
            world.Add(agent, goal);
        }

        asset::ManagerConfig manager_config;
        manager_config.buffer_pool_bytes = u64{16} << 20;
        manager = MakeUnique<asset::ResourceManager>(types, manager_config);
        asset::RegisterCpuLoaders(manager.Get());
        particles::RegisterParticleLoader(manager.Get());
        REQUIRE(manager->Mount(StringView("/"), &files, 0).Ok());
        particles::EmitterEntry entry;
        entry.name[0] = 'a';
        entry.desc.capacity = 200;
        entry.desc.spawn.rate = 90.0f;
        entry.desc.lifetime = {0.5f, 1.0f};
        entry.desc.speed = {1.0f, 2.0f};
        Vector<byte> blob;
        const asset::ResourceId id = asset::ResourceId::FromValue(1);
        REQUIRE(particles::WriteBlob(types, id, Span<const particles::EmitterEntry>(&entry, 1), &blob) ==
                particles::Status::Ok);
        REQUIRE(files.Add(id, ByteSpan(blob.Data(), blob.Size())).Ok());
        player = MakeUnique<particles::ParticleSystem>(&effects, manager.Get());
        particles::ParticleEmitter emitter;
        emitter.asset = 1;
        world.Add(ecs::CreateTransformEntity(world, ecs::LocalTransform()), emitter);

        sim::TickWorld systems;
        systems.world = &world;
        systems.schedule = &schedule;
        systems.navigation = navigation.Get();
        systems.scripts = scripts.Get();
        systems.particles = player.Get();
        systems.scheduler = &scheduler;
        characters = MakeUnique<physics::CharacterSet>(world.TryResource<physics::PhysicsWorld>());
        systems.characters = characters.Get();
        stages = MakeUnique<sim::SystemStages>(systems);
    }

    u64 Hash()
    {
        bool valid = false;
        const u64 physics_hash = world.TryResource<physics::PhysicsWorld>()->StateHash(&valid);
        REQUIRE(valid);
        const Tally* t = world.Get<Tally>(counter);
        return physics_hash ^ (effects.Hash() * 3) ^ (navigation->StateHash() * 5) ^ (static_cast<u64>(t->fixed) << 1) ^
               (static_cast<u64>(t->updates) << 33);
    }
};

struct FakeTime final : loop::TimeSource
{
    u64 now = 0;
    u64 Now() override { return now; }
    void Sleep(u64 nanos) override { now += nanos; }
};

// Runs the scene to `ticks` ticks through a main loop whose frames are `frame_nanos` long.
struct SceneLoop : loop::MainLoop
{
    Scene& scene;
    u64 wanted;
    SceneLoop(Scene& s, u32 rate, u64 ticks, FakeTime* time)
        : loop::MainLoop(loop::LoopConfig{{rate, 8}, 0}, time), scene(s), wanted(ticks)
    {
    }
    void Tick(const loop::TickInfo& tick) override
    {
        sim::Tick(*scene.stages, sim::TickTime{tick.dt, tick.nanos, true});
        if (tick.index + 1 == wanted)
        {
            Quit();
        }
    }
};

u64 RunScene(usize threads, u32 rate, u64 frame_nanos)
{
    Scene scene(threads, rate);
    FakeTime time;
    SceneLoop run(scene, rate, 2 * rate, &time);
    while (run.RunFrame())
    {
        time.now += frame_nanos;
    }
    CHECK(run.Clock().DroppedTicks() == 0);
    const Tally* t = scene.world.Get<Tally>(scene.counter);
    CHECK(t->fixed == static_cast<i32>(2 * rate));  // on_fixed_update once a tick
    CHECK(t->updates == static_cast<i32>(2 * rate));
    CHECK(scene.world.TryResource<physics::PhysicsWorld>()->GetStepStats().steps == 2 * rate);
    CHECK(scene.effects.LiveParticles() > 20);
    // Two seconds are two seconds for the particles too: 90 a second.
    CHECK(scene.effects.Stats().spawned >= 180);
    // The entity holds where the step left the body, not the step before.
    const ecs::LocalTransform* box = scene.world.Get<ecs::LocalTransform>(scene.box);
    CHECK(box->position.y < 4.0);
    return scene.Hash();
}

}  // namespace

TEST_CASE("Tick: the stages run once each, in one order", "[simulation]")
{
    OrderStages stages;
    sim::Tick(stages, sim::TickTime{0.01, 10000000, true});
    CHECK(stages.trail.View() == StringView("abcdefghijkl"));
}

TEST_CASE("Tick: a fixed tick writes back the pose the step ended with", "[simulation]")
{
    Scene scene(1, 60);
    sim::Tick(*scene.stages, sim::TickTime{1.0 / 60.0, 16666667, true});
    physics::Velocity spin;
    spin.angular = Vec3(3.0f, 5.0f, 7.0f);
    REQUIRE(scene.world.TryResource<physics::PhysicsWorld>()->SetVelocity(
                scene.world.Get<physics::BodyLink>(scene.box)->id, spin) == physics::BodyStatus::Ok);
    for (u32 i = 0; i < 20; ++i)
    {
        sim::Tick(*scene.stages, sim::TickTime{1.0 / 60.0, 16666667, true});
    }
    const physics::BodyLink* link = scene.world.Get<physics::BodyLink>(scene.box);
    REQUIRE(link != nullptr);
    const physics::Body* body = scene.world.TryResource<physics::PhysicsWorld>()->Find(link->id);
    REQUIRE(body != nullptr);
    CHECK(body->position.y < 4.0);
    const ecs::LocalTransform* local = scene.world.Get<ecs::LocalTransform>(scene.box);
    CHECK(local->position.y == body->position.y);
    CHECK(local->rotation.x == body->orientation.x);
    CHECK(local->rotation.y == body->orientation.y);
    CHECK(local->rotation.z == body->orientation.z);
    CHECK(local->rotation.w == body->orientation.w);
}

TEST_CASE("Tick: a character's contacts reach the scripts", "[simulation]")
{
    Scene scene(1, 60);
    const ecs::Entity zone = ecs::CreateTransformEntity(scene.world, ecs::LocalTransform());
    scene.world.Get<ecs::LocalTransform>(zone)->position = Vec3d(8.0, 1.0, 8.0);
    physics::RigidBody rigid;
    rigid.type = physics::BodyType::Static;
    physics::Collider collider;
    collider.shape = physics::Shape::MakeBox(Vec3(2.0f, 2.0f, 2.0f));
    collider.is_trigger = true;
    scene.world.Add(zone, rigid);
    scene.world.Add(zone, collider);
    scene.world.Add(zone, Tally());
    scene.world.Add(zone, script::ScriptComponent("zone"));

    const ecs::Entity walker = ecs::CreateTransformEntity(scene.world, ecs::LocalTransform());
    const auto run = [&](u32 ticks)
    {
        for (u32 i = 0; i < ticks; ++i)
        {
            sim::Tick(*scene.stages, sim::TickTime{1.0 / 60.0, 16666667, true});
        }
    };
    run(5);  // the listener is there
    CHECK(scene.world.Get<Tally>(zone)->fixed == 0);
    REQUIRE(scene.characters->Add(walker, physics::CharacterConfig(), Vec3d(8.0, 1.0, 8.0)));
    run(5);
    CHECK(scene.world.Get<Tally>(zone)->fixed == 1);
}

TEST_CASE("Tick: the same state at any thread count and frame length", "[simulation]")
{
    // 144 Hz is a rate at which a particle accumulator fed the tick's length would lose a step.
    for (const u32 rate : {60u, 144u})
    {
        const u64 reference = RunScene(1, rate, kSecond / 60);
        CHECK(RunScene(4, rate, kSecond / 60) == reference);
        CHECK(RunScene(16, rate, kSecond / 30) == reference);
        CHECK(RunScene(2, rate, kSecond / 500) == reference);
    }
}
