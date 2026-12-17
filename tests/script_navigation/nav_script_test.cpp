// Navigation for scripts: queries against the tick-start mesh, agents sent walking by commands, events one tick later,
// the same world at any thread count, and scripts that ask too much or hand in bad values.
#include <catch2/catch_test_macros.hpp>

#include "cstr/cstr.h"
#include "ecs/transform.h"
#include "jobs/scheduler.h"
#include "lang/scalar.h"
#include "navigation/nav_components.h"
#include "navigation/nav_system.h"
#include "script/backend_registry.h"
#include "script/bindings.h"
#include "script/component_bindings.h"
#include "script/component_catalog.h"
#include "script/entity_bindings.h"
#include "script/luajit/luajit_backend.h"
#include "script/script_runtime.h"
#include "script_navigation/nav_script.h"
#include "storage/builtin_components.h"
#include "../navigation/path_world.h"

using namespace vse;
using namespace vse::script;
using namespace vse::script_navigation;

namespace nav_script_test
{

struct Probe
{
    i32 arrived = 0;
    i32 picks = 0;
    i32 good = 0;
    i32 bad = 0;
    f32 x = 0.0f;
    f32 z = 0.0f;
};

constexpr u32 kProbeId = 2400;

const char* const kScripts = R"LUA(
behavior('walker', {
  on_create = function(self)
    nav.walk_to(self.entity, self.params.goal)
    wait_event('on_nav_arrived')
    component.set(self.entity, 'probe', { arrived = 1 })
  end,
})
behavior('wanderer', {
  on_update = function(self, dt)
    local s = nav.agent_state(self.entity)
    if s and s.state ~= 'moving' and s.state ~= 'waiting' then
      local p = nav.random_point(nil)
      if p then
        self.picks = (self.picks or 0) + 1
        nav.walk_to(self.entity, p)
        component.set(self.entity, 'probe', { picks = self.picks, x = p.x, z = p.z })
      end
    end
  end,
})
behavior('asker', {
  on_update = function(self, dt)
    local path = nav.find_path(vec3.new(2, 1, 2), vec3.new(30, 1, 30), nil)
    local near = nav.nearest_point(vec3.new(5, 3, 5), 5, nil)
    local ray = nav.raycast(vec3.new(5, 1, 5), vec3.new(35, 1, 5), nil)
    local off = nav.nearest_point(vec3.new(500, 0, 500), 2, nil)
    component.set(self.entity, 'probe', {
      good = (path and #path.points >= 2 and not path.partial) and 1 or 0,
      bad = (near and near.y < 3 and not off and ray and not ray.hit) and 1 or 0,
      x = path and path.points[#path.points].x or -1,
    })
  end,
})
behavior('hostile', {
  on_update = function(self, dt)
    local refused = 0
    if not pcall(nav.nearest_point, vec3.new(0 / 0, 0, 0), 1, nil) then refused = refused + 1 end
    if not pcall(nav.find_path, vec3.new(1, 1, 1), vec3.new(2, 1, 2), { agent_type = 99 }) then refused = refused + 1 end
    if not pcall(nav.nearest_point, vec3.new(1, 1, 1), 1000, nil) then refused = refused + 1 end
    local ok_count = 0
    for i = 1, 100 do
      if pcall(nav.find_path, vec3.new(2, 1, 2), vec3.new(20, 1, 20), nil) then ok_count = ok_count + 1 end
    end
    if not pcall(nav.walk_to, self.params.dead, vec3.new(1, 1, 1)) then refused = refused + 1 end
    if not pcall(nav.walk_to, self.entity, vec3.new(1 / 0, 1, 1)) then refused = refused + 1 end
    if not pcall(nav.set_obstacle_enabled, self.entity, false) then refused = refused + 1 end
    component.set(self.entity, 'probe', { good = ok_count, bad = refused })
  end,
})
behavior('once', {
  on_update = function(self, dt)
    local p = nav.find_path(vec3.new(2, 1, 2), vec3.new(30, 1, 30), nil)
    component.set(self.entity, 'probe', { good = p and 1 or 0 })
  end,
})
behavior('pinger', {
  on_update = function(self, dt)
    if not self.sent then
      self.sent = true
      for i = 1, 20 do event.emit_to(self.params.target, 'ping', nil) end
    end
  end,
})
behavior('pinged', {
  on_create = function(self)
    self.answered = 0
    event.on('ping', function(me, payload)
      if pcall(nav.find_path, vec3.new(2, 1, 2), vec3.new(30, 1, 30), nil) then
        me.answered = (me.answered or 0) + 1
        component.set(me.entity, 'probe', { good = me.answered })
      end
    end)
  end,
})
behavior('switch', {
  on_update = function(self, dt)
    nav.set_obstacle_enabled(self.entity, false)
  end,
})
behavior('door', {
  on_update = function(self, dt)
    nav.set_link_enabled(self.entity, false)
  end,
})
)LUA";

jobs::Scheduler::Config ConfigFor(usize participants)
{
    jobs::Scheduler::Config config;
    config.participants = participants;
    config.pin = false;
    return config;
}

struct Rig
{
    PathWorld w;
    storage::ComponentRegistry registry;
    ComponentCatalog catalog;
    BindingRegistry bindings;
    UniquePtr<Backend> backend = luajit::CreateLuaJitBackend();
    ecs::World world;
    jobs::Scheduler nav_scheduler;
    UniquePtr<nav::NavSystem> system;
    NavScriptServices services;
    UniquePtr<ScriptRuntime> runtime;
    u32 emitted = 0;

    explicit Rig(u32 partitions) : catalog(&registry), nav_scheduler(ConfigFor(2))
    {
        w.Quad(0, 0, 40, 40, 1.0f);
        w.Bake(40.0f);
        REQUIRE(storage::RegisterBuiltinComponents(&registry).Ok());
        REQUIRE(nav::RegisterNavComponents(&registry));
        REQUIRE(registry
                    .Register<Probe>(
                        {.id = kProbeId,
                         .name = "probe",
                         .fields = {storage::Field<&Probe::arrived>("arrived"), storage::Field<&Probe::picks>("picks"),
                                    storage::Field<&Probe::good>("good"), storage::Field<&Probe::bad>("bad"),
                                    storage::Field<&Probe::x>("x"), storage::Field<&Probe::z>("z")}})
                    .Ok());
        RegisterNavValidators(&catalog);
        REQUIRE(RegisterStandardBindings(&bindings));
        REQUIRE(RegisterNavBindings(&bindings));
        nav::NavSystemConfig nc;
        nc.fixed_step = 1.0f / 30.0f;
        system = MakeUnique<nav::NavSystem>(&w.mesh, &nav_scheduler, nc);
        services.mesh = &w.mesh;
        ScriptRuntimeConfig config;
        config.backend = backend.Get();
        config.bindings = &bindings;
        config.partitions = partitions;
        config.components = &catalog;
        config.random_seed = 11;
        runtime = MakeUnique<ScriptRuntime>(config);
        runtime->Services().extensions[kServiceNavigation] = &services;
        REQUIRE(RegisterNavCommandKinds(&runtime->Kinds()));
        runtime->AddScript("nav_scripts",
                           CopyShared(ByteSpan(reinterpret_cast<const byte*>(kScripts), CStrLength(kScripts))));
    }

    ecs::Entity Agent(f32 x, f32 z)
    {
        ecs::LocalTransform t;
        t.position = Vec3d(x, 1.0, z);
        nav::NavAgent a;
        a.radius = 0.25f;
        a.settle_radius = 1.0f;
        return world.Create(t, a, Probe());
    }

    void Script(ecs::Entity e, StringView behavior, Value params = Value())
    {
        if (params.IsNil())
        {
            params = Value::MakeMap();
        }
        REQUIRE(world.Add(e, ScriptComponent(behavior, Move(params))) == ecs::Status::Ok);
    }

    // The documented frame: scripts and the merge, the navigation update, the events for the next tick.
    void Frame(jobs::Scheduler* scheduler = nullptr)
    {
        runtime->Tick(&world, 1.0 / 30.0, scheduler);
        system->Update(world, 1.0f / 30.0f);
        emitted += EmitNavEvents(*system, runtime.Get()).emitted;
    }

    const Probe& ProbeOf(ecs::Entity e) { return *world.Get<Probe>(e); }
};

}  // namespace nav_script_test

using nav_script_test::Rig;

TEST_CASE("Script navigation: walk_to sends an agent and wait_event resumes it on arrival", "[script_navigation]")
{
    Rig rig(2);
    const ecs::Entity a = rig.Agent(5, 5);
    Value params = Value::MakeMap();
    params.Set("goal", Value::FromVec3(Vec3(20, 1, 5)));
    rig.Script(a, StringView("walker"), Move(params));
    for (u32 f = 0; f < 400 && rig.ProbeOf(a).arrived == 0; ++f)
    {
        rig.Frame();
    }
    CHECK(rig.ProbeOf(a).arrived == 1);
    const ecs::LocalTransform* t = rig.world.Get<ecs::LocalTransform>(a);
    CHECK(Abs(static_cast<f32>(t->position.x) - 20.0f) < 1.5f);
    CHECK(rig.emitted >= 1);
}

TEST_CASE("Script navigation: queries answer from the tick-start mesh", "[script_navigation]")
{
    Rig rig(2);
    const ecs::Entity a = rig.Agent(5, 5);
    rig.Script(a, StringView("asker"));
    rig.Frame();
    rig.Frame();
    CHECK(rig.ProbeOf(a).good == 1);
    CHECK(rig.ProbeOf(a).bad == 1);
    CHECK(Abs(rig.ProbeOf(a).x - 30.0f) < 1.0f);
}

TEST_CASE("Script navigation: scripted wanderers give the same world at 1, 4 and 16 threads", "[script_navigation]")
{
    u64 first = 0;
    for (const usize threads : {usize{1}, usize{4}, usize{16}})
    {
        INFO("threads " << threads);
        jobs::Scheduler scheduler(nav_script_test::ConfigFor(threads));
        Rig rig(8);
        ecs::Entity probe_entity;
        for (u32 i = 0; i < 24; ++i)
        {
            const ecs::Entity e = rig.Agent(3.0f + static_cast<f32>(i % 6) * 2.0f,
                                            3.0f + static_cast<f32>(i / 6) * 2.0f);
            rig.Script(e, StringView("wanderer"));
            probe_entity = e;
        }
        for (u32 f = 0; f < 240; ++f)
        {
            rig.Frame(&scheduler);
        }
        const u64 h = rig.system->StateHash();
        if (first == 0)
        {
            first = h;
        }
        CHECK(h == first);
        CHECK(rig.ProbeOf(probe_entity).picks >= 1);
        CHECK(rig.world.Get<ecs::LocalTransform>(probe_entity)->position.x != 13.0);
    }
}

TEST_CASE("Script navigation: a script that asks for too much or hands in bad values gets errors",
          "[script_navigation]")
{
    Rig rig(2);
    const ecs::Entity a = rig.Agent(5, 5);
    const ecs::Entity dead = rig.world.Create(ecs::LocalTransform());
    REQUIRE(rig.world.Destroy(dead) == ecs::Status::Ok);
    Value params = Value::MakeMap();
    params.Set("dead", Value::FromEntity(dead));
    rig.Script(a, StringView("hostile"), Move(params));
    rig.Frame();
    rig.Frame();
    // The entity may make 8 queries a tick; the 92 others and every bad call are refused.
    CHECK(rig.ProbeOf(a).good == 8);
    CHECK(rig.ProbeOf(a).bad == 6);
}

TEST_CASE("Script navigation: obstacles and links are switched by commands", "[script_navigation]")
{
    Rig rig(2);
    ecs::LocalTransform t;
    t.position = Vec3d(10.0, 1.0, 10.0);
    const ecs::Entity obstacle = rig.world.Create(t, nav::NavObstacle());
    rig.Script(obstacle, StringView("switch"));
    nav::NavLinkPoints link;
    const ecs::Entity door = rig.world.Create(link);
    rig.Script(door, StringView("door"));
    CHECK(rig.world.Get<nav::NavObstacle>(obstacle)->enabled);
    CHECK(rig.world.Get<nav::NavLinkPoints>(door)->enabled);
    rig.Frame();
    rig.Frame();
    CHECK_FALSE(rig.world.Get<nav::NavObstacle>(obstacle)->enabled);
    CHECK_FALSE(rig.world.Get<nav::NavLinkPoints>(door)->enabled);
}

TEST_CASE("Script navigation: the query limit is per entity, also for scripts woken by events", "[script_navigation]")
{
    Rig rig(1);
    // Twelve agents in one partition, each asking once per tick: all of them are answered.
    Vector<ecs::Entity> askers;
    for (u32 i = 0; i < 12; ++i)
    {
        const ecs::Entity e = rig.Agent(3.0f + static_cast<f32>(i), 5);
        rig.Script(e, StringView("once"));
        askers.Push(e);
    }
    rig.Frame();
    rig.Frame();
    u32 answered = 0;
    for (u32 i = 0; i < askers.Size(); ++i)
    {
        answered += rig.ProbeOf(askers[i]).good;
    }
    CHECK(answered == 12);
}

TEST_CASE("Script navigation: events woken one after another share one entity's query limit", "[script_navigation]")
{
    Rig rig(1);
    const ecs::Entity target = rig.Agent(5, 5);
    rig.Script(target, StringView("pinged"));
    const ecs::Entity sender = rig.Agent(8, 8);
    Value params = Value::MakeMap();
    params.Set("target", Value::FromEntity(target));
    rig.Script(sender, StringView("pinger"), Move(params));
    for (u32 f = 0; f < 6; ++f)
    {
        rig.Frame();
    }
    // Twenty events reach the entity in one tick; only eight queries are answered.
    CHECK(rig.ProbeOf(target).good == 8);
}
