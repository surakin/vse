// An agent driven by a physics character: navigation says where it wants to go, the controller does the walking.
#include <catch2/catch_test_macros.hpp>

#include "ecs/transform.h"
#include "ecs/world.h"
#include "jobs/scheduler.h"
#include "lang/scalar.h"
#include "navigation/nav_components.h"
#include "navigation/nav_system.h"
#include "navigation_physics/nav_character.h"
#include "physics/character_set.h"
#include "physics/world.h"
#include "../navigation/path_world.h"

using namespace vse;
using namespace vse::nav;

TEST_CASE("NavCharacter: a controller-driven agent walks to its goal on physics ground", "[nav][physics]")
{
    PathWorld w;
    w.Quad(0, 0, 40, 20, 1.0f);
    w.Bake(40.0f);
    jobs::Scheduler::Config sc;
    sc.participants = 2;
    sc.pin = false;
    jobs::Scheduler scheduler(sc);
    NavSystemConfig config;
    config.fixed_step = 1.0f / 30.0f;
    NavSystem nav_system(&w.mesh, &scheduler, config);

    physics::PhysicsWorld physics;
    physics::BodyDesc floor;
    floor.settings.type = physics::BodyType::Static;
    floor.position = Vec3(20, 0.5f, 10);
    const physics::BodyId ground = physics.CreateBody(floor);
    physics::Collider c;
    c.shape = physics::Shape::MakeBox(Vec3(25, 0.5f, 25));
    REQUIRE(physics.AddCollider(ground, c) == physics::BodyStatus::Ok);
    physics::CharacterSet characters(&physics);

    ecs::World world;
    ecs::LocalTransform t;
    t.position = Vec3d(5.0, 1.0, 5.0);
    NavAgent agent;
    agent.radius = 0.25f;
    agent.settle_radius = 1.0f;
    agent.drive = NavDrive::Controller;
    NavGoal goal;
    goal.point = Vec3(25, 1, 8);
    const ecs::Entity e = world.Create(t, agent, goal);
    physics::CharacterConfig cc;
    const f32 centre = 1.0f + 0.5f * cc.height + 0.05f;
    REQUIRE(characters.Add(e, cc, Vec3d(5.0, centre, 5.0)));

    const f32 dt = 1.0f / 30.0f;
    u32 handled = 0;
    for (u32 f = 0; f < 900; ++f)
    {
        nav_system.Update(world, dt);
        handled = nav_physics::DriveCharacters(world, &characters, physics);
        physics.Update(dt);
    }
    CHECK(handled == 1);
    const ecs::LocalTransform* now = world.Get<ecs::LocalTransform>(e);
    CHECK(Abs(static_cast<f32>(now->position.x) - 25.0f) < 1.5f);
    CHECK(Abs(static_cast<f32>(now->position.z) - 8.0f) < 1.5f);
    // The controller stands on the ground, not in it.
    CHECK(now->position.y > 0.8);
    CHECK(now->position.y < 1.3);
    CHECK(world.Get<NavAgentState>(e)->state == CrowdState::Arrived);
    // The system did not move the entity itself: with no characters the same agent stays where it was.
    ecs::World still;
    const ecs::Entity s = still.Create(t, agent, goal);
    NavSystem other(&w.mesh, &scheduler, config);
    for (u32 f = 0; f < 120; ++f)
    {
        other.Update(still, dt);
    }
    CHECK(still.Get<ecs::LocalTransform>(s)->position.x == 5.0);
    CHECK(still.Get<NavAgentState>(s)->desired_velocity.x > 0.5f);
}
