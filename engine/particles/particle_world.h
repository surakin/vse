#pragma once

//! A world of emitters stepped together on the job scheduler: handles, budgets, throttling and one hash.
//!
//! The simulation clock is the caller's: `Update` is given the frame's length and the module reads no wall clock.
//! Every emitter is independent inside a step, so the state after an update does not depend on the number of
//! threads; the throttle is decided before the steps and the sums are combined in slot order.

#include "containers/unique_ptr.h"
#include "containers/vector.h"
#include "jobs/scheduler.h"
#include "math/vector.h"
#include "particles/emitter_desc.h"
#include "particles/particle_cpu.h"
#include "particles/particle_settings.h"
#include "particles/particle_status.h"
#include "particles/particle_types.h"
#include "types.h"

namespace vse::particles
{

/// The most emitters one world holds.
inline constexpr u32 kMaxWorldEmitters = 65536;

/// How many times `particles.max_particles_cpu` the capacities of a world's emitters may add up to (the rings are
/// allocated up front, so this bounds the memory).
inline constexpr u32 kCapacityBudgetFactor = 4;

/// What a host says about a new emitter besides its description.
///
/// - Thread-safety: thread-compatible plain value.
struct EmitterOptions
{
    u8 priority = 0;                         ///< Higher is kept longer when the world is over budget.
    Vec3 position = Vec3(0.0f, 0.0f, 0.0f);  ///< Where the emitter starts.
};

/// What a world has done, summed over its live emitters in slot order.
///
/// - Thread-safety: thread-compatible plain data.
struct WorldStats
{
    u64 spawned = 0;        ///< Particles made.
    u64 dropped = 0;        ///< Spawns refused because a ring was full.
    u64 throttled = 0;      ///< Spawns dropped because the world was over its budget.
    u64 skipped_steps = 0;  ///< Steps dropped because a frame was too long.
    u64 collisions = 0;     ///< Collision hits answered.
    u64 bad_hits = 0;       ///< Collision answers that were refused.
};

/// Emitters on the CPU simulator, stepped as jobs.
///
/// - Thread-safety: owner-thread-only: every call, `Update` included, comes from the scheduler's main thread.
/// - Ownership: owns its emitters; borrows the scheduler and the collision worlds, which must outlive it (or be
///   cleared first).
class ParticleWorld
{
public:
    /// Makes an empty world.
    ///
    /// - Param config: the settings (budgets, step rate, quality).
    /// - Param scheduler: runs the emitters' steps; null steps them one after another on the calling thread.
    /// - Ownership: the scheduler is borrowed.
    /// - Fails: never.
    ParticleWorld(const ParticleConfig& config, jobs::Scheduler* scheduler);

    /// Adds an emitter and plays it (a prewarmed one runs its replay first, bounded by `max_replay_steps`).
    ///
    /// - Param desc: the description; checked with `Validate`.
    /// - Param options: the priority and the start position.
    /// - Param out: receives the handle; not null.
    /// - Returns: `Ok`, `InvalidParam`, or `Budget` (the capacity is above `particles.max_per_emitter`, the capacities
    ///   add up to more than the world allows, the trails to more than `particles.max_trail_points`, or the world
    ///   is full).
    /// - Ownership: the description is copied.
    /// - Aborts: `out` is null.
    /// - Fails: as returned; nothing is allocated before the checks pass.
    Status Create(const EmitterDesc& desc, const EmitterOptions& options, ParticleHandle* out);

    /// Removes an emitter; its handle becomes stale and its slot is the next one reused.
    ///
    /// - Param handle: the emitter.
    /// - Returns: `Ok` or `Stale`.
    /// - Fails: as returned.
    Status Destroy(ParticleHandle handle);

    /// Lets the schedule spawn again.
    ///
    /// - Param handle: the emitter.
    /// - Returns: `Ok` or `Stale`.
    /// - Fails: as returned.
    Status Play(ParticleHandle handle);

    /// Starts the schedule over: the start delay, the loop and the bursts begin again, and spawning is on. The live
    /// particles stay. Use it to fire a pooled one-shot again.
    ///
    /// - Param handle: the emitter.
    /// - Returns: `Ok` or `Stale`.
    /// - Fails: as returned.
    Status Restart(ParticleHandle handle);

    /// Stops the schedule from spawning; the live particles finish their lives. The schedule's clock keeps running, so
    /// `Play` resumes it where it would be now (a non-looping emitter whose time has passed stays silent: `Restart`).
    ///
    /// - Param handle: the emitter.
    /// - Returns: `Ok` or `Stale`.
    /// - Fails: as returned.
    Status Stop(ParticleHandle handle);

    /// Asks for `count` more particles at the next step, whether or not the emitter is stopped. An emitter that the
    /// throttle holds back that step drops them and counts them in `throttled`.
    ///
    /// - Param handle: the emitter.
    /// - Param count: at most `kMaxEmitterParticles`.
    /// - Returns: `Ok`, `Stale` or `InvalidParam`.
    /// - Fails: as returned.
    Status Burst(ParticleHandle handle, u32 count);

    /// Moves an emitter; a world-space emitter's new particles are born there and inherit the velocity.
    ///
    /// - Param handle: the emitter.
    /// - Param position: finite.
    /// - Param velocity: finite.
    /// - Returns: `Ok`, `Stale` or `InvalidParam`.
    /// - Fails: as returned.
    Status SetTransform(ParticleHandle handle, const Vec3& position, const Vec3& velocity);

    /// Replaces an emitter's description while it plays; the particles stay.
    ///
    /// - Param handle: the emitter.
    /// - Param desc: checked with `Validate`; its capacity and its trail must equal the emitter's.
    /// - Returns: `Ok`, `Stale`, `InvalidParam`, or `Budget` when collision needs memory that cannot be had.
    /// - Fails: as returned; the old description stays.
    Status SetParameter(ParticleHandle handle, const EmitterDesc& desc);

    /// Sets the gravity added to every emitter's particles.
    ///
    /// - Param gravity: finite.
    /// - Fails: a non-finite value is ignored.
    void SetGravity(const Vec3& gravity);

    /// Sets the worlds particles with collision hit; both may be null.
    ///
    /// - Param planes: the analytic set.
    /// - Param world: the physics world.
    /// - Ownership: borrowed; they must answer from many threads while `Update` runs.
    /// - Fails: never.
    void SetCollision(const CollisionWorld* planes, const CollisionWorld* world);

    /// Advances every emitter by a frame of `frame_nanos` nanoseconds.
    ///
    /// The throttle is decided first: emitters are ranked by priority (higher first), then by creation (older first);
    /// walking that order, the live particles are added up and every emitter past the world budget has its spawns
    /// dropped for this update. Then the emitters step as jobs. A frame longer than `max_steps_per_update` steps
    /// loses the rest, per emitter. Does nothing when `particles.enabled` is false.
    ///
    /// - Param frame_nanos: the frame's length.
    /// - Fails: never.
    void Update(u64 frame_nanos);

    /// Returns the number of emitters.
    ///
    /// - Fails: never.
    u32 EmitterCount() const { return live_; }

    /// Returns the live particles of all emitters.
    ///
    /// - Fails: never.
    u64 LiveParticles() const;

    /// Returns the emitter's state for reading, or null for a stale handle.
    ///
    /// - Param handle: the emitter.
    /// - Ownership: borrowed; valid until the emitter is destroyed or the world is.
    /// - Fails: a stale handle gives null.
    const CpuEmitterState* State(ParticleHandle handle) const;

    /// Returns one hash of the slots, the handles' generations and every emitter's particles, in slot order (the
    /// emitters' own settings, such as position or a pending burst, show in the particles they make).
    ///
    /// - Fails: never.
    u64 Hash() const;

    /// Returns the totals over the live emitters, summed in slot order.
    ///
    /// - Fails: never.
    WorldStats Stats() const;

private:
    struct Emitter
    {
        EmitterDesc desc;
        CpuEmitterState state;
        Vec3 position = Vec3(0.0f, 0.0f, 0.0f);
        Vec3 velocity = Vec3(0.0f, 0.0f, 0.0f);
        u64 order = 0;
        u8 priority = 0;
        bool spawning = true;
        bool throttled = false;
    };
    struct Slot
    {
        u32 generation = 1;
        UniquePtr<Emitter> emitter;
    };
    struct StepJob;

    Emitter* Find(ParticleHandle handle);
    static void StepRange(void* user, usize begin, usize end);

    ParticleConfig config_;
    jobs::Scheduler* scheduler_;
    Vector<Slot> slots_;
    Vector<u32> live_slots_;  ///< The occupied slots in slot order, rebuilt each update.
    Vector<u32> ranked_;      ///< The same slots in throttle order, rebuilt each update.
    u32 live_ = 0;
    u64 next_order_ = 0;
    u64 capacity_total_ = 0;
    u64 trail_total_ = 0;  ///< Trail samples of all emitters.
    Vec3 gravity_ = Vec3(0.0f, 0.0f, 0.0f);
    const CollisionWorld* planes_ = nullptr;
    const CollisionWorld* world_ = nullptr;
};

}  // namespace vse::particles
