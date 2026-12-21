#pragma once

//! The CPU simulator of one emitter: the reference every other simulator is defined against.
//!
//! The emitter advances in fixed steps. A step ages the particles, retires the oldest ones that died, integrates the
//! rest and spawns the step's new particles at the back of the ring. A particle is a pure function of the description,
//! the seed, its spawn index and the number of steps since its birth; nothing depends on the frame rate or the thread
//! count. The step uses `+ - * /` only.

#include "math/vector.h"
#include "containers/span.h"
#include "particles/emitter_desc.h"
#include "particles/particle_buffer.h"
#include "particles/particle_collision.h"
#include "particles/particle_events.h"
#include "particles/particle_shape.h"
#include "types.h"

namespace vse::particles
{

/// The value of `StepParams::forced_spawn` that lets the schedule decide.
inline constexpr u32 kScheduleSpawns = 0xFFFFFFFFu;

/// What a step needs besides the description.
///
/// - Thread-safety: thread-compatible plain data.
struct StepParams
{
    Vec3 gravity = Vec3(0.0f, 0.0f, 0.0f);  ///< An acceleration in metres per second squared added to every velocity.
    u32 steps_per_second = 60;              ///< The fixed step is `1 / steps_per_second` seconds; 10 to 240.
    Vec3 emitter_position = Vec3(0.0f, 0.0f, 0.0f);  ///< Where the emitter is; a world-space particle is born there.
    Vec3 emitter_velocity = Vec3(0.0f, 0.0f,
                                 0.0f);      ///< How fast it moves; `inherit_velocity` of it is added to a birth.
    const CollisionWorld* planes = nullptr;  ///< The analytic set an emitter with collision `Planes` or `World` hits.
    const CollisionWorld* world = nullptr;   ///< The physics world an emitter with collision `World` hits.
    f32 spawn_scale = 1.0f;                  ///< A factor on the spawn rate (the quality level), 0 to 1.
    bool spawn_enabled = true;  ///< Whether the schedule spawns (false: a stopped emitter; manual bursts still fire).
    bool throttled = false;     ///< Whether this step's spawns are dropped and counted in `stats.throttled`.
    u32 max_steps_per_update = 4;  ///< The most steps one `AdvanceEmitter` call runs, at least 1; the rest is dropped.
    u32 forced_spawn = kScheduleSpawns;  ///< For a replay: spawn exactly this many and leave the schedule's carried
                                         ///< fraction and pending burst alone.
    Vector<ParticleStepEvent>* events = nullptr;  ///< Where the step's events are appended; not cleared.
    u8 event_mask = 0;                            ///< The kinds appended (`ParticleEventBit`).
    Span<const SpawnTrigger> triggers;            ///< Spawns asked by a parent's events, made after the schedule's.
};

/// What an emitter has done.
///
/// - Thread-safety: thread-compatible plain data.
struct EmitterStats
{
    u64 spawned = 0;          ///< Particles made.
    u64 dropped = 0;          ///< Spawns refused because the ring was full.
    u64 retired = 0;          ///< Particles that left the window after dying.
    u64 skipped_steps = 0;    ///< Steps dropped because a frame was longer than `max_steps_per_update` steps.
    u64 throttled = 0;        ///< Spawns dropped because the world was over its budget.
    u64 collisions = 0;       ///< Hits answered.
    u64 collision_kills = 0;  ///< Particles a hit killed (a kill response, or a start inside a solid).
    u64 bad_hits = 0;         ///< Answers that were not finite or out of range: the particle was killed.
};

/// The state of one emitter on the CPU.
///
/// - Thread-safety: thread-compatible; one thread at a time.
/// - Ownership: owns its buffer; movable, not copyable.
struct CpuEmitterState
{
    ParticleBuffer buffer;  ///< The particles.
    u64 step = 0;           ///< Steps taken (run or dropped) since the start.
    u64 clock_nanos = 0;    ///< Time handed to `AdvanceEmitter`, nanoseconds.
    u64 spawn_carry = 0;    ///< The fraction of a particle carried across steps, in units of 1 / (65536 * steps/s).
    u32 pending_burst = 0;  ///< Particles a host asked for that the next step spawns.
    u32 next_index = 0;     ///< The spawn index of the next particle; it wraps after 2^32 spawns.
    bool delay_skipped = false;  ///< Whether the start delay is over for the schedule (a prewarm skips it).
    SurfaceSampler surface;      ///< The mesh surface of a `ShapeKind::Surface` emitter; empty until the host sets it.
    EmitterStats stats;          ///< What happened so far.
    Vector<CollisionSegment> segments;  ///< The step's segments for the collision query (sized when it collides).
    Vector<CollisionHit> hits;          ///< The answers of the analytic set.
    Vector<CollisionHit> world_hits;    ///< The answers of the physics world.
    Vector<u32> segment_slot;           ///< The slot each segment belongs to.
    u32 segment_count = 0;              ///< How many segments the step noted.
    f32 collision_radius = 0.0f;        ///< The radius the segments are lengthened by.

    /// Makes an empty emitter with the description's capacity.
    ///
    /// - Param desc: the description; it is checked with `Validate`.
    /// - Param out: the state to fill; not null.
    /// - Returns: `Ok`, `InvalidParam` for a description that fails `Validate`, or `Budget`.
    /// - Ownership: `out` takes the buffer; the description is only read.
    /// - Aborts: `out` is null.
    /// - Fails: as returned.
    static Status Create(const EmitterDesc& desc, CpuEmitterState* out);
};

/// Returns how many particles the schedule asks for at the emitter's current step, without stepping.
///
/// It consumes the pending burst, carries the fraction of the rate and counts a throttled step's spawns in
/// `stats.throttled`; `state->step` is left as it is. `StepEmitter` calls it; a simulator that keeps the particles
/// elsewhere calls it and advances `step` itself.
///
/// - Param state: the emitter's schedule; not null. Its buffer is not read.
/// - Param desc: the description.
/// - Param params: the step's inputs.
/// - Ownership: borrowed for the call.
/// - Aborts: `state` is null.
/// - Fails: never.
u64 ScheduleSpawns(CpuEmitterState* state, const EmitterDesc& desc, const StepParams& params);

/// Takes a frame's time: returns how many steps are due, having skipped (in `step` and `stats.skipped_steps`) the ones
/// above `max_steps_per_update`. The caller runs the returned steps, as `AdvanceEmitter` does.
///
/// - Param state: the emitter; not null.
/// - Param params: `steps_per_second` and `max_steps_per_update`.
/// - Param frame_nanos: the frame's length.
/// - Ownership: borrowed for the call.
/// - Aborts: `state` is null or a parameter is out of range.
/// - Fails: never.
u32 TakeDueSteps(CpuEmitterState* state, const StepParams& params, u64 frame_nanos);

/// Starts a prewarm: skips the start delay and returns how many steps to run (0 for a description without
/// `spawn.prewarm` or a zero bound). `EndPrewarm` follows the steps.
///
/// - Param state: a fresh emitter; not null.
/// - Param desc: the description.
/// - Param params: `steps_per_second`.
/// - Param max_steps: the replay bound.
/// - Ownership: borrowed for the call.
/// - Aborts: `state` is null or has run a step, or `steps_per_second` is out of range.
/// - Fails: never.
u32 BeginPrewarm(CpuEmitterState* state, const EmitterDesc& desc, const StepParams& params, u32 max_steps);

/// Ends a prewarm: moves the emitter's clock over the steps run, so the next frame continues from there.
///
/// - Param state: the emitter; not null.
/// - Param steps_per_second: the step rate.
/// - Ownership: borrowed for the call.
/// - Aborts: `state` is null or the rate is 0.
/// - Fails: never.
void EndPrewarm(CpuEmitterState* state, u32 steps_per_second);

/// Runs one fixed step.
///
/// - Param state: the emitter; not null.
/// - Param desc: the description the state was created from, valid; its curves and spawn ranges are read.
/// - Param params: the step's inputs; `steps_per_second` within 10 to 240.
/// - Ownership: borrowed for the call.
/// - Aborts: `state` is null or `steps_per_second` is out of range.
/// - Fails: never; a full ring drops the spawns and counts them in `stats.dropped`.
void StepEmitter(CpuEmitterState* state, const EmitterDesc& desc, const StepParams& params);

/// Runs an emitter as if it had been running for its longest lifetime: the start delay is skipped and the steps run at
/// once, so the first frame shows a settled effect.
///
/// Only a description with `spawn.prewarm` set is prewarmed; the others return 0. The steps are the ones `StepEmitter`
/// runs, so the result equals running them by hand, and the emitter's clock moves with them.
///
/// - Param state: a fresh emitter (no step taken yet); not null.
/// - Param desc: the description the state was created from.
/// - Param params: the step's inputs.
/// - Param max_steps: the most steps to run (the replay bound, `particles.max_replay_steps`); a longer lifetime is
///   run for this many.
/// - Returns: the number of steps run.
/// - Ownership: borrowed for the call.
/// - Aborts: `state` is null, `steps_per_second` is out of range or a step was taken already.
/// - Fails: never.
u32 PrewarmEmitter(CpuEmitterState* state, const EmitterDesc& desc, const StepParams& params, u32 max_steps);

/// Advances an emitter by a frame: runs the whole steps that are due and keeps the remainder.
///
/// The result at a given simulated time does not depend on how the time was cut into frames. When more than
/// `max_steps_per_update` steps are due, the oldest are dropped (the emitter's time moves on, the particles do not
/// age, and the spawns of those steps, a burst among them, are lost) and counted in `stats.skipped_steps`. Below the
/// cap the cut of the time never matters.
///
/// - Param state: the emitter; not null.
/// - Param desc: the description the state was created from.
/// - Param params: the step's inputs.
/// - Param frame_nanos: the frame's length in nanoseconds.
/// - Returns: how many steps ran.
/// - Ownership: borrowed for the call.
/// - Aborts: as `StepEmitter`, or `max_steps_per_update` is 0.
/// - Fails: never.
u32 AdvanceEmitter(CpuEmitterState* state, const EmitterDesc& desc, const StepParams& params, u64 frame_nanos);

/// What a particle looks like at its age: the size and the colour with the curves and the gradient applied.
///
/// - Thread-safety: thread-compatible plain data.
struct ParticleLook
{
    f32 size = 0.0f;        ///< The width in metres.
    f32 size_y = 0.0f;      ///< The height in metres: the width times the aspect curve.
    ParticleColour colour;  ///< Linear, with the alpha curve applied.
};

/// Evaluates the look of the particle in a slot.
///
/// - Param desc: the description.
/// - Param buffer: the buffer.
/// - Param slot: a slot of the buffer, below its capacity.
/// - Aborts: `slot` is out of range.
/// - Fails: never.
ParticleLook EvaluateLook(const EmitterDesc& desc, const ParticleBuffer& buffer, u32 slot);

/// A hash of the live particles' state: every alive particle's fields, bit for bit, in spawn order.
///
/// It covers the particles only, not the counters that decide the future (the spawn index and the carried fraction), so
/// it compares what is drawn, not what will be spawned.
///
/// Equal states give equal hashes at any thread count, and a state that differs in one bit of one particle differs.
///
/// - Param state: the emitter.
/// - Fails: never.
u64 StateHash(const CpuEmitterState& state);

}  // namespace vse::particles
