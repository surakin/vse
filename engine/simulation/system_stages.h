#pragma once

//! The stages of a tick over the engine's systems, for a program that owns them.

#include "simulation/tick.h"
#include "types.h"

namespace vse::animation
{
class AnimationSystem;
}
namespace vse::audio
{
class SpatialAudio;
}
namespace vse::ecs
{
class Schedule;
class World;
}  // namespace vse::ecs
namespace vse::jobs
{
class Scheduler;
}
namespace vse::nav
{
class NavSystem;
}
namespace vse::particles
{
class ParticleSystem;
}
namespace vse::physics
{
class CharacterSet;
}
namespace vse::script
{
class ScriptRuntime;
}

namespace vse::sim
{

/// The systems one world is run by. Only `world` is needed; a stage whose system is null does nothing.
///
/// Physics runs when the world has a `physics::PhysicsWorld` resource. Under a fixed tick its schedule system must be
/// `physics::MakePhysicsStepSystem(physics::StepMode::OnePerRun)`, the stages set the world's `step_hz` to the tick
/// rate (a `dt` that is not 1/N seconds with N from 1 to 1000 aborts), and a navigation system's `fixed_step` must be
/// the tick's `dt`.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: borrows everything; each must outlive the stages that use it.
struct TickWorld
{
    ecs::World* world = nullptr;                      ///< Not null.
    ecs::Schedule* schedule = nullptr;                ///< Built; its render stage must not be used (it runs per tick).
    animation::AnimationSystem* animation = nullptr;  ///< Animation.
    nav::NavSystem* navigation = nullptr;             ///< Path following.
    script::ScriptRuntime* scripts = nullptr;         ///< Scripts.
    particles::ParticleSystem* particles = nullptr;   ///< Particle effects.
    physics::CharacterSet* characters = nullptr;      ///< The world's character controllers.
    audio::SpatialAudio* audio = nullptr;             ///< Sounds.
    jobs::Scheduler* scheduler = nullptr;             ///< For animation and scripts; null runs them on this thread.
};

/// The tick's stages over a [[sim::TickWorld]]. A program derives from it for `Start`, `AfterSchedule` and `End`.
///
/// - Thread-safety: thread-compatible; one thread at a time, not from a job.
/// - Ownership: borrows what the `TickWorld` names.
class SystemStages : public TickStages
{
public:
    /// Makes the stages.
    ///
    /// - Param world: the systems.
    /// - Aborts: a null `world.world`.
    /// - Ownership: copies the pointers.
    explicit SystemStages(const TickWorld& world);

    /// Advances the animation.
    ///
    /// - Fails: never.
    void Animate(const TickTime& time) override;
    /// Walks the path-following agents.
    ///
    /// - Fails: never.
    void Navigate(const TickTime& time) override;
    /// Ticks the scripts; under a fixed tick `on_fixed_update` runs once.
    ///
    /// - Fails: never.
    void Scripts(const TickTime& time) override;
    /// Makes the bodies and moves them to their entities.
    ///
    /// - Fails: never.
    void PhysicsFollow(const TickTime& time) override;
    /// Runs the schedule.
    ///
    /// - Fails: never.
    void Schedule(const TickTime& time) override;
    /// Steps the effects.
    ///
    /// - Fails: never.
    void Particles(const TickTime& time) override;
    /// Writes broken joints and characters back to the entities.
    ///
    /// - Fails: never.
    void PhysicsSettle(const TickTime& time) override;
    /// Hands the contacts to the scripts.
    ///
    /// - Fails: never.
    void PhysicsEvents(const TickTime& time) override;
    /// Places the sounds.
    ///
    /// - Fails: never.
    void Audio(const TickTime& time) override;

    /// Returns the systems.
    ///
    /// - Ownership: borrows the object's copy.
    /// - Fails: never.
    const TickWorld& Systems() const { return systems_; }

private:
    TickWorld systems_;
};

}  // namespace vse::sim
