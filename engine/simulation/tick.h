#pragma once

//! The order of one simulation tick. Every host runs a world's systems through this, so there is one order.

#include "types.h"

namespace vse::sim
{

/// The time of one tick.
///
/// - Thread-safety: thread-compatible plain data.
struct TickTime
{
    f64 dt = 0.0;   ///< Its length in seconds.
    u64 nanos = 0;  ///< Its length in whole nanoseconds, for a system that keeps time in them.
    /// Whether every tick has this length. Each system then takes exactly one step of it, and does not keep time of
    /// its own.
    bool fixed = false;
};

/// The stages of a tick, in the order `Tick` calls them. An implementation fills in those it has a system for.
///
/// - Thread-safety: thread-compatible; a stage may use the job system inside itself and returns when its work is done.
/// - Ownership: owns nothing the interface knows of.
class TickStages
{
public:
    /// Destroys the object.
    ///
    /// - Fails: never.
    virtual ~TickStages() = default;

    /// A program's own logic, before any system.
    ///
    /// - Fails: never.
    virtual void Start(const TickTime& time) { static_cast<void>(time); }
    /// Animation.
    ///
    /// - Fails: never.
    virtual void Animate(const TickTime& time) { static_cast<void>(time); }
    /// Path following: agents move before transforms are propagated.
    ///
    /// - Fails: never.
    virtual void Navigate(const TickTime& time) { static_cast<void>(time); }
    /// Scripts, before the bodies follow the entities.
    ///
    /// - Fails: never.
    virtual void Scripts(const TickTime& time) { static_cast<void>(time); }
    /// The physics bodies are made for and moved to their entities.
    ///
    /// - Fails: never.
    virtual void PhysicsFollow(const TickTime& time) { static_cast<void>(time); }
    /// The ECS schedule: the physics step, then the transforms.
    ///
    /// - Fails: never.
    virtual void Schedule(const TickTime& time) { static_cast<void>(time); }
    /// Particle effects, after the transforms: they start where their entities are.
    ///
    /// - Fails: never.
    virtual void Particles(const TickTime& time) { static_cast<void>(time); }
    /// Work that needs this tick's transforms.
    ///
    /// - Fails: never.
    virtual void AfterSchedule(const TickTime& time) { static_cast<void>(time); }
    /// What the physics step changed reaches the entities (broken joints, characters).
    ///
    /// - Fails: never.
    virtual void PhysicsSettle(const TickTime& time) { static_cast<void>(time); }
    /// The step's contacts reach the scripts, which see them in their next tick.
    ///
    /// - Fails: never.
    virtual void PhysicsEvents(const TickTime& time) { static_cast<void>(time); }
    /// Sounds are placed.
    ///
    /// - Fails: never.
    virtual void Audio(const TickTime& time) { static_cast<void>(time); }
    /// A program's own logic, after every system.
    ///
    /// - Fails: never.
    virtual void End(const TickTime& time) { static_cast<void>(time); }
};

/// Runs one tick: each stage once, in the order they are declared.
///
/// - Param stages: the world's stages.
/// - Param time: the tick's time.
/// - Thread-safety: thread-compatible; one thread at a time for one `stages`, not from a job.
/// - Fails: never.
void Tick(TickStages& stages, const TickTime& time);

}  // namespace vse::sim
