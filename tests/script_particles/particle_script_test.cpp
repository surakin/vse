// Effects from scripts: play, stop, burst and parameters through commands, one-shots spawned and removed, events one
// tick later, the limits and bad values, and the same world at any thread count.
#include <catch2/catch_test_macros.hpp>

#include "asset/cpu_loaders.h"
#include "asset/memory_backend.h"
#include "asset/resource_id.h"
#include "asset/resource_manager.h"
#include "containers/unique_ptr.h"
#include "cstr/cstr.h"
#include "ecs/transform.h"
#include "jobs/scheduler.h"
#include "particles/particles.h"
#include "script/bindings.h"
#include "script/component_bindings.h"
#include "script/component_catalog.h"
#include "script/entity_bindings.h"
#include "script/luajit/luajit_backend.h"
#include "script/script_runtime.h"
#include "script_particles/particle_script.h"
#include "storage/builtin_components.h"

using namespace vse;
using namespace vse::script;
using namespace vse::script_particles;

namespace particle_script_test
{

struct Probe
{
    i32 good = 0;
    i32 bad = 0;
    i32 events = 0;
    i32 finished = 0;
};

constexpr u32 kProbeId = 2400;
constexpr u64 kSpray = 1;  // a looping effect that reports deaths
constexpr u64 kPuff = 2;   // a one-shot that reports when it has finished

const char* const kScripts = R"LUA(
behavior('driver', {
  on_create = function(self) self.t = 0 end,
  on_update = function(self, dt)
    self.t = self.t + 1
    if self.t == 2 then particles.stop(self.entity) end
    if self.t == 40 then
      component.set(self.entity, 'probe', { good = particles.live_count(self.entity),
                                            bad = particles.simulator(self.entity) == 'cpu' and 1 or 0 })
      particles.burst(self.entity, 3)
      particles.burst(self.entity, 4)
    end
    if self.t == 43 then
      component.set(self.entity, 'probe', { events = particles.live_count(self.entity) })
      particles.set_parameter(self.entity, 'time_scale', 2)
      particles.play(self.entity)
    end
  end,
})
behavior('listener', {
  on_create = function(self)
    self.deaths = 0
    event.on('on_particle_death', function(me, p)
      if p.position.x > 4 and p.position.x < 6 and p.velocity then
        me.deaths = me.deaths + 1
        component.set(me.entity, 'probe', { events = me.deaths })
      end
    end)
  end,
})
behavior('waiter', {
  on_create = function(self)
    event.on('on_particle_finished', function(me, p) component.set(me.params.report, 'probe', { finished = 1 }) end)
  end,
})
behavior('twice', {
  on_update = function(self, dt)
    self.t = (self.t or 0) + 1
    if self.t == 2 then
      particles.stop(self.entity)
      particles.burst(self.entity, 5)
      local made = particles.spawn_at('puff', vec3.new(0, 0, 0), nil)
      particles.set_parameter(made, 'time_scale', 0.5)
    end
    if self.t == 30 then particles.set_parameter(self.entity, 'scale', 2) end
  end,
})
behavior('spawner', {
  on_update = function(self, dt)
    if not self.sent then
      self.sent = true
      local made = 0
      for i = 1, 10 do
        if pcall(particles.spawn_at, 'puff', vec3.new(i, 0, 0), nil) then made = made + 1 end
      end
      component.set(self.entity, 'probe', { good = made })
    end
  end,
})
behavior('hostile', {
  on_update = function(self, dt)
    local refused = 0
    local function no(f, ...) if not pcall(f, ...) then refused = refused + 1 end end
    no(particles.spawn_at, 'puff', vec3.new(0 / 0, 0, 0), nil)
    no(particles.spawn_at, 'puff', vec3.new(1e9, 0, 0), nil)
    no(particles.spawn_at, 'nothing', vec3.new(0, 0, 0), nil)
    no(particles.spawn_at, 'puff', vec3.new(0, 0, 0), 5)
    no(particles.burst, self.entity, 0)
    no(particles.burst, self.entity, 1e9)
    no(particles.set_parameter, self.entity, 'capacity', 1)
    no(particles.set_parameter, self.entity, 'scale', 0 / 0)
    no(particles.play, self.params.plain)
    component.set(self.entity, 'probe', { bad = refused })
  end,
})
)LUA";

u64 Resolve(void*, StringView name)
{
    return name == StringView("puff") ? kPuff : (name == StringView("spray") ? kSpray : 0);
}

struct Rig
{
    asset::TypeRegistry types;
    asset::HostMemoryBackend backend;
    UniquePtr<asset::ResourceManager> manager;
    particles::ParticleWorld effects;
    UniquePtr<particles::ParticleSystem> system;
    storage::ComponentRegistry registry;
    ComponentCatalog catalog;
    BindingRegistry bindings;
    UniquePtr<Backend> lua = luajit::CreateLuaJitBackend();
    ecs::World world;
    ParticleScriptServices services;
    UniquePtr<ScriptRuntime> runtime;
    ParticleEventReport total;

    void Add(u64 id, particles::ParticleEventKind kind, bool looping)
    {
        particles::EmitterEntry e;
        e.name[0] = 'a';
        e.desc.capacity = 200;
        e.desc.spawn.rate = looping ? 30.0f : 60.0f;
        e.desc.spawn.looping = looping;
        e.desc.spawn.duration = 0.2f;
        e.desc.lifetime = {0.25f, 0.25f};
        e.desc.speed = {0.0f, 0.0f};
        e.events = particles::ParticleEventBit(kind);
        Vector<byte> blob;
        REQUIRE(particles::WriteBlob(types, asset::ResourceId::FromValue(id),
                                     Span<const particles::EmitterEntry>(&e, 1), &blob) == particles::Status::Ok);
        REQUIRE(backend.Add(asset::ResourceId::FromValue(id), ByteSpan(blob.Data(), blob.Size())).Ok());
    }

    Rig(u32 partitions, jobs::Scheduler* scheduler)
        : backend(types, u64{16} << 20), effects(particles::ParticleConfig(), scheduler), catalog(&registry)
    {
        Add(kSpray, particles::ParticleEventKind::Death, true);
        Add(kPuff, particles::ParticleEventKind::Finished, false);
        asset::ManagerConfig mc;
        mc.buffer_pool_bytes = u64{16} << 20;
        manager = MakeUnique<asset::ResourceManager>(types, mc);
        asset::RegisterCpuLoaders(manager.Get());
        particles::RegisterParticleLoader(manager.Get());
        REQUIRE(manager->Mount(StringView("/"), &backend, 0).Ok());
        system = MakeUnique<particles::ParticleSystem>(&effects, manager.Get());
        REQUIRE(storage::RegisterBuiltinComponents(&registry).Ok());
        REQUIRE(particles::RegisterParticleComponents(&registry));
        REQUIRE(
            registry
                .Register<Probe>({.id = kProbeId,
                                  .name = "probe",
                                  .fields = {storage::Field<&Probe::good>("good"), storage::Field<&Probe::bad>("bad"),
                                             storage::Field<&Probe::events>("events"),
                                             storage::Field<&Probe::finished>("finished")}})
                .Ok());
        REQUIRE(RegisterStandardBindings(&bindings));
        REQUIRE(RegisterParticleBindings(&bindings));
        services.resolve = &Resolve;
        ScriptRuntimeConfig config;
        config.backend = lua.Get();
        config.bindings = &bindings;
        config.partitions = partitions;
        config.components = &catalog;
        config.random_seed = 3;
        runtime = MakeUnique<ScriptRuntime>(config);
        runtime->Services().extensions[kServiceParticles] = &services;
        REQUIRE(RegisterParticleCommandKinds(&runtime->Kinds()));
        runtime->AddScript("particle_scripts",
                           CopyShared(ByteSpan(reinterpret_cast<const byte*>(kScripts), CStrLength(kScripts))));
    }

    ecs::Entity Make(f32 x, u64 asset, StringView behavior, Value params = Value::MakeMap())
    {
        ecs::LocalTransform local;
        local.position = Vec3d(x, 0.0, 0.0);
        ecs::WorldTransform placed;
        placed.matrix = local.ToMatrix();
        placed.position = local.position;
        const ecs::Entity e = world.Create(local, placed, Probe());
        if (asset != 0)
        {
            particles::ParticleEmitter emitter;
            emitter.asset = asset;
            REQUIRE(world.Add(e, emitter) == ecs::Status::Ok);
        }
        if (!behavior.Empty())
        {
            REQUIRE(world.Add(e, ScriptComponent(behavior, Move(params))) == ecs::Status::Ok);
        }
        return e;
    }

    // The documented frame: scripts and the merge, the the effects, the events for the next tick.
    void Frame(jobs::Scheduler* scheduler = nullptr)
    {
        runtime->Tick(&world, 1.0 / 30.0, scheduler);
        system->Update(world, 1.0f / 30.0f);
        const ParticleEventReport report = EmitParticleEvents(*system, effects, runtime.Get());
        total.emitted += report.emitted;
        total.throttled += report.throttled;
    }

    const Probe& ProbeOf(ecs::Entity e) { return *world.Get<Probe>(e); }

    u32 Effects()
    {
        u32 n = 0;
        world.Query<ecs::Read<particles::ParticleEmitter>>().ForEach([&](ecs::Entity, const particles::ParticleEmitter&)
                                                                     { ++n; });
        return n;
    }
};

}  // namespace particle_script_test

using particle_script_test::Rig;

TEST_CASE("Script particles: stop, burst, parameters and play through commands", "[script_particles]")
{
    Rig rig(2, nullptr);
    const ecs::Entity e = rig.Make(0.0f, particle_script_test::kSpray, "driver");
    for (u32 f = 0; f < 50; ++f)
    {
        rig.Frame();
    }
    CHECK(rig.ProbeOf(e).good == 0);    // stopped long ago
    CHECK(rig.ProbeOf(e).bad == 1);     // it reports deaths: on the CPU
    CHECK(rig.ProbeOf(e).events == 7);  // both bursts
    CHECK(rig.world.Get<particles::ParticleEmitter>(e)->time_scale == 2.0f);
    CHECK(rig.world.Get<particles::ParticleEmitter>(e)->playing);
    CHECK(rig.world.Get<particles::ParticleState>(e)->live > 0);
}

TEST_CASE("Script particles: deaths reach the effect's script, throttled by partition", "[script_particles]")
{
    Rig rig(1, nullptr);
    const ecs::Entity e = rig.Make(5.0f, particle_script_test::kSpray, "listener");
    for (u32 f = 0; f < 30; ++f)
    {
        rig.Frame();
    }
    CHECK(rig.ProbeOf(e).events >= 10);
    CHECK(rig.total.throttled == 0);
    REQUIRE(rig.world.Add(e, particles::ParticleControl{particles::ParticleCommand::Burst, 200}) == ecs::Status::Ok);
    for (u32 f = 0; f < 20; ++f)
    {
        rig.Frame();
    }
    CHECK(rig.total.throttled > 0);
}

TEST_CASE("Script particles: spawned one-shots finish and go, and one entity spawns only so many", "[script_particles]")
{
    Rig rig(2, nullptr);
    const ecs::Entity e = rig.Make(0.0f, 0, "spawner");
    rig.Frame();
    rig.Frame();
    CHECK(rig.ProbeOf(e).good == 4);
    CHECK(rig.Effects() == 4);
    for (u32 f = 0; f < 40; ++f)
    {
        rig.Frame();
    }
    CHECK(rig.Effects() == 0);
    CHECK(rig.effects.EmitterCount() == 0);
}

TEST_CASE("Script particles: the finished event reaches a one-shot that is then removed", "[script_particles]")
{
    Rig rig(1, nullptr);
    const ecs::Entity report = rig.Make(0.0f, 0, StringView());
    Value params = Value::MakeMap();
    params.Set("report", Value::FromEntity(report));
    const ecs::Entity e = rig.Make(0.0f, particle_script_test::kPuff, "waiter", Move(params));
    rig.world.Get<particles::ParticleEmitter>(e)->remove_when_done = true;
    for (u32 f = 0; f < 60 && rig.world.Exists(e); ++f)
    {
        rig.Frame();
    }
    CHECK(rig.ProbeOf(report).finished == 1);
    CHECK_FALSE(rig.world.Exists(e));
}

TEST_CASE("Script particles: one tick's stop and burst both act, a new entity takes parameters, scale keeps it stopped",
          "[script_particles]")
{
    Rig rig(2, nullptr);
    const ecs::Entity e = rig.Make(0.0f, particle_script_test::kSpray, "twice");
    for (u32 f = 0; f < 3; ++f)
    {
        rig.Frame();
    }
    CHECK_FALSE(rig.world.Get<particles::ParticleEmitter>(e)->playing);
    CHECK(rig.world.Get<particles::ParticleState>(e)->live >= 5);
    CHECK(rig.Effects() == 2);
    u32 slowed = 0;
    rig.world.Query<ecs::Read<particles::ParticleEmitter>>().ForEach(
        [&](ecs::Entity, const particles::ParticleEmitter& c) { slowed += c.time_scale == 0.5f ? 1 : 0; });
    CHECK(slowed == 1);
    for (u32 f = 0; f < 40; ++f)
    {
        rig.Frame();
    }
    CHECK_FALSE(rig.world.Get<particles::ParticleEmitter>(e)->playing);
    CHECK(rig.world.Get<particles::ParticleState>(e)->live == 0);
}

TEST_CASE("Script particles: a paused update does not send events again, and a one-shot not yet played stays",
          "[script_particles]")
{
    Rig rig(1, nullptr);
    rig.Make(5.0f, particle_script_test::kSpray, "listener");
    const ecs::Entity waiting = rig.Make(0.0f, particle_script_test::kPuff, StringView());
    particles::ParticleEmitter* c = rig.world.Get<particles::ParticleEmitter>(waiting);
    c->play_on_start = false;
    c->remove_when_done = true;
    for (u32 f = 0; f < 30; ++f)
    {
        rig.Frame();
    }
    CHECK(rig.world.Exists(waiting));
    REQUIRE(rig.total.emitted > 0);
    for (u32 f = 0; f < 5; ++f)
    {
        rig.system->Update(rig.world, 0.0f);
        CHECK(EmitParticleEvents(*rig.system, rig.effects, rig.runtime.Get()).emitted == 0);
    }
    REQUIRE(rig.world.Add(waiting, particles::ParticleControl{particles::ParticleCommand::Play, 0}) == ecs::Status::Ok);
    for (u32 f = 0; f < 40; ++f)
    {
        rig.Frame();
    }
    CHECK_FALSE(rig.world.Exists(waiting));
}

TEST_CASE("Script particles: bad values and unknown names are refused", "[script_particles]")
{
    Rig rig(2, nullptr);
    const ecs::Entity plain = rig.Make(0.0f, 0, StringView());
    Value params = Value::MakeMap();
    params.Set("plain", Value::FromEntity(plain));
    const ecs::Entity e = rig.Make(0.0f, particle_script_test::kSpray, "hostile", Move(params));
    rig.Frame();
    rig.Frame();
    CHECK(rig.ProbeOf(e).bad == 9);
    CHECK(rig.Effects() == 1);
}

TEST_CASE("Script particles: the same effects at 1, 4 and 16 threads", "[script_particles]")
{
    u64 first = 0;
    for (const usize threads : {usize{1}, usize{4}, usize{16}})
    {
        INFO("threads " << threads);
        jobs::Scheduler::Config config;
        config.participants = threads;
        config.pin = false;
        jobs::Scheduler scheduler(config);
        Rig rig(8, &scheduler);
        for (u32 i = 0; i < 24; ++i)
        {
            rig.Make(static_cast<f32>(i), i % 2 == 0 ? particle_script_test::kSpray : 0,
                     i % 2 == 0 ? "driver" : "spawner");
        }
        for (u32 f = 0; f < 60; ++f)
        {
            rig.Frame(&scheduler);
        }
        CHECK(rig.effects.EmitterCount() >= 12);
        const u64 hash = rig.effects.Hash();
        if (first == 0)
        {
            first = hash;
        }
        CHECK(hash == first);
    }
}
