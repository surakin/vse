#include "simulation/system_stages.h"

#include "animation/components.h"
#include "audio/spatial_audio.h"
#include "ecs/schedule.h"
#include "ecs/world.h"
#include "lang/scalar.h"
#include "log/assert.h"
#include "navigation/nav_system.h"
#include "particles/particle_system.h"
#include "physics/character_set.h"
#include "physics/joint_sync.h"
#include "physics/sync.h"
#include "physics/system.h"
#include "physics/world.h"
#include "script/script_runtime.h"
#include "script_physics/physics_events.h"

namespace vse::sim
{

SystemStages::SystemStages(const TickWorld& world) : systems_(world)
{
    ENGINE_ASSERT(world.world != nullptr, "SystemStages: a world is needed");
}

void SystemStages::Animate(const TickTime& time)
{
    if (systems_.animation != nullptr)
    {
        systems_.animation->Update(systems_.world, systems_.scheduler, static_cast<f32>(time.dt));
    }
}

void SystemStages::Navigate(const TickTime& time)
{
    if (systems_.navigation != nullptr)
    {
        systems_.navigation->Update(*systems_.world, static_cast<f32>(time.dt));
    }
}

void SystemStages::Scripts(const TickTime& time)
{
    if (systems_.scripts == nullptr)
    {
        return;
    }
    if (time.fixed)
    {
        systems_.scripts->SetFixedSteps(1, time.dt);
    }
    systems_.scripts->Tick(systems_.world, time.dt, systems_.scheduler);
}

void SystemStages::PhysicsFollow(const TickTime& time)
{
    physics::PhysicsWorld* physics = systems_.world->TryResource<physics::PhysicsWorld>();
    if (physics == nullptr)
    {
        return;
    }
    if (time.fixed && time.dt > 0.0)
    {
        // One step is one tick: the step's length is the tick's.
        physics::StepConfig config = physics->GetStepConfig();
        const f64 rate = Floor(1.0 / time.dt + 0.5);
        ENGINE_ASSERT(rate >= 1.0 && rate <= 1000.0 && Abs(rate * time.dt - 1.0) < 1.0e-6,
                      "SystemStages: a fixed tick is a whole part of a second, 1 to 1000 of them");
        if (config.step_hz != static_cast<f32>(rate))
        {
            config.step_hz = static_cast<f32>(rate);
            physics->SetStepConfig(config);
        }
    }
    physics::SyncBodies(*systems_.world, *physics);
    physics::SyncJoints(*systems_.world, *physics);
    physics::DriveKinematicBodies(*systems_.world, *physics, static_cast<f32>(time.dt));
}

void SystemStages::Schedule(const TickTime& time)
{
    if (systems_.schedule != nullptr && time.fixed)
    {
        systems_.schedule->RunSimulation(*systems_.world, static_cast<f32>(time.dt));
    }
    else if (systems_.schedule != nullptr)
    {
        systems_.schedule->Run(*systems_.world, static_cast<f32>(time.dt));
    }
}

void SystemStages::Particles(const TickTime& time)
{
    if (systems_.particles == nullptr)
    {
        return;
    }
    if (time.fixed)
    {
        systems_.particles->Update(*systems_.world, static_cast<f32>(time.dt), time.nanos);
    }
    else
    {
        systems_.particles->Update(*systems_.world, static_cast<f32>(time.dt));
    }
}

void SystemStages::PhysicsSettle(const TickTime& time)
{
    physics::PhysicsWorld* physics = systems_.world->TryResource<physics::PhysicsWorld>();
    if (physics == nullptr)
    {
        return;
    }
    physics::SyncJoints(*systems_.world, *physics);
    if (systems_.characters != nullptr)
    {
        systems_.characters->Prune(*systems_.world);
        // Under a fixed tick the entity holds the step's result; blending between ticks is the drawing's.
        systems_.characters->WriteBack(*systems_.world, !time.fixed);
    }
}

void SystemStages::PhysicsEvents(const TickTime& time)
{
    static_cast<void>(time);
    physics::PhysicsWorld* physics = systems_.world->TryResource<physics::PhysicsWorld>();
    if (physics != nullptr && systems_.scripts != nullptr)
    {
        script_physics::PhysicsEventOptions options;
        options.characters = systems_.characters;
        script_physics::EmitPhysicsEvents(*physics, systems_.scripts, options);
    }
}

void SystemStages::Audio(const TickTime& time)
{
    if (systems_.audio != nullptr)
    {
        systems_.audio->Update(*systems_.world, static_cast<f32>(time.dt));
    }
}

}  // namespace vse::sim
