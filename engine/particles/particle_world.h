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
#include "containers/span.h"
#include "particles/emitter_desc.h"
#include "particles/particle_cpu.h"
#include "particles/particle_events.h"
#include "particles/particle_gpu_backend.h"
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
    bool playing = true;  ///< False makes it stopped: nothing is born and nothing is prewarmed until `Play`.
    bool prewarm = true;  ///< False skips the description's prewarm.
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
    u32 gpu_emitters = 0;   ///< Emitters on the GPU simulator.
    u32 cpu_emitters = 0;   ///< Emitters on the CPU simulator.
};

/// An event an emitter of the world raised, in the emitter's own space (world coordinates for a world-space one).
///
/// - Thread-safety: thread-compatible plain data.
struct ParticleEvent
{
    ParticleHandle emitter;   ///< Who raised it.
    ParticleStepEvent event;  ///< What happened.
};

/// The emitters of a scene, on the GPU simulator where a backend allows it and on the CPU simulator otherwise.
///
/// The world keeps each emitter's schedule and, when it has a GPU backend, a short history of its steps (the spawns,
/// the gravity, the position and velocity; at most `particles.max_replay_steps`), so that either simulator can rebuild
/// the particles by replaying it: on a change of simulator, after a device reset, or when the GPU cannot go on. A
/// particle older than the history is lost by a replay. CPU emitters step as jobs; GPU emitters are planned one after
/// another.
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

    /// Gives the world a GPU simulator. Call before the first `Create`.
    ///
    /// - Param backend: the simulator, or null for none.
    /// - Ownership: borrowed; it must outlive the world's emitters.
    /// - Aborts: the world holds emitters.
    /// - Fails: never.
    void SetGpuBackend(ParticleGpuBackend* backend);

    /// Keeps each emitter's step history without a simulator, so that one given later can take the particles over.
    /// Call before the first `Create`.
    ///
    /// - Fails: never.
    void KeepHistory() { keep_history_ = true; }

    /// Changes the GPU simulator of a world that may hold emitters: those on the old one move to the CPU with their
    /// particles replayed, then every emitter is put where the settings choose. Needs `KeepHistory` for emitters made
    /// without a simulator to keep their particles.
    ///
    /// - Param backend: the new simulator, or null for none; the old one must still be usable during the call.
    /// - Ownership: borrowed; it must outlive the world's emitters or be replaced first.
    /// - Fails: an emitter the new one cannot take stays on the CPU (see `Reason`).
    void ReplaceGpuBackend(ParticleGpuBackend* backend);

    /// Takes new settings: every emitter is put on the simulator they now choose, its particles replayed there. The
    /// step rate and the replay bound stay what the world was made with.
    ///
    /// - Param config: the settings.
    /// - Fails: an emitter the GPU cannot take stays on the CPU (see `Reason`).
    void ApplyConfig(const ParticleConfig& config);

    /// Returns the simulator an emitter runs on (`Cpu` for a stale handle).
    ///
    /// - Fails: never.
    SimulatorKind Simulator(ParticleHandle handle) const;

    /// Returns why an emitter runs on the CPU, `None` for one on the GPU (and for a stale handle).
    ///
    /// - Fails: never.
    SimulatorReason Reason(ParticleHandle handle) const;

    /// Sets how fast an emitter's time runs against the frame's: 0 freezes it, 1 is real time.
    ///
    /// - Param handle: the emitter.
    /// - Param scale: 0 to 100.
    /// - Returns: `Ok`, `Stale`, or `InvalidParam` for a scale out of range.
    /// - Fails: as returned.
    Status SetTimeScale(ParticleHandle handle, f32 scale);

    /// Sets a factor on an emitter's spawn rate (level of detail), on top of the quality setting.
    ///
    /// - Param handle: the emitter.
    /// - Param scale: 0 to 1.
    /// - Returns: `Ok`, `Stale`, or `InvalidParam` for a scale out of range.
    /// - Fails: as returned.
    Status SetSpawnScale(ParticleHandle handle, f32 scale);

    /// Runs an emitter forward by a time it slept through, in fixed steps, at most `particles.max_replay_steps` of them
    /// (the rest is forgotten).
    ///
    /// - Param handle: the emitter.
    /// - Param nanos: the time.
    /// - Param report_finish: whether an emitter that finishes in that time raises `Finished` (no other event of the
    ///   time made up is raised). False for an emitter that is made again with the age it had: it was reported then.
    /// - Returns: `Ok` or `Stale`.
    /// - Fails: as returned.
    Status CatchUp(ParticleHandle handle, u64 nanos, bool report_finish = true);

    /// Returns how many particles an emitter holds (on the GPU: the window, dead ones included); 0 for a stale handle.
    ///
    /// - Fails: never.
    u32 Count(ParticleHandle handle) const;

    /// Returns an emitter's description, or null for a stale handle.
    ///
    /// - Ownership: borrowed; valid until the emitter is changed or destroyed.
    /// - Fails: as returned.
    const EmitterDesc* Description(ParticleHandle handle) const;

    /// Returns the emitter whose events spawn in this one (`Link`); a default handle for an emitter that is nobody's
    /// sub-emitter, which includes one whose parent was destroyed, and for a stale handle.
    ///
    /// - Fails: as returned.
    ParticleHandle Parent(ParticleHandle handle) const;

    /// Sets how long an emitter is kept spawning when the world is over its budget (`EmitterOptions::priority`).
    ///
    /// - Param handle: the emitter.
    /// - Param priority: higher is kept longer.
    /// - Returns: `Ok`, or `Stale`.
    /// - Fails: as returned.
    Status SetPriority(ParticleHandle handle, u8 priority);

    /// Returns an emitter's priority; 0 for a stale handle.
    ///
    /// - Fails: as returned.
    u8 Priority(ParticleHandle handle) const;

    /// Returns where an emitter is (the origin of a local-space emitter's particles); zero for a stale handle.
    ///
    /// - Fails: as returned.
    Vec3 Position(ParticleHandle handle) const;

    /// Chooses the kinds of event an emitter raises for `Events`; none by default. An emitter that raises any runs
    /// on the CPU (`SimulatorReason::Events`).
    ///
    /// - Param handle: the emitter.
    /// - Param mask: `ParticleEventBit` values, at most `kAllParticleEvents`.
    /// - Returns: `Ok`, `Stale` or `InvalidParam`.
    /// - Fails: as returned.
    Status SetEvents(ParticleHandle handle, u8 mask);

    /// Makes `child` a sub-emitter of `parent`: from now on the parent's events of `link.kind` spawn in the child, and
    /// the child steps with the parent (its own time scale is not used). The child must have no schedule (no rate and
    /// no bursts) and no other parent, the links must stay acyclic and a chain at most `kMaxSubEmitterDepth` emitters.
    /// A linked child is not replayed: after a change of simulator it starts empty.
    ///
    /// - Param parent: the emitter whose particles raise the events.
    /// - Param link: the kind, count, probability and what is inherited; `emitter` is not used.
    /// - Param child: the emitter that spawns.
    /// - Returns: `Ok`, `Stale`, or `InvalidParam` for a link that breaks a rule above.
    /// - Ownership: copies `link`.
    /// - Fails: as returned.
    Status Link(ParticleHandle parent, const SubEmitterLink& link, ParticleHandle child);

    /// Returns the events raised in the update before the last one, in emitter order (they arrive one update later).
    ///
    /// - Ownership: borrows the world's list until the next `Update`.
    /// - Fails: never.
    Span<const ParticleEvent> Events() const { return Span<const ParticleEvent>(delivered_.Data(), delivered_.Size()); }

    /// Returns how many events were dropped because an update raised more than `kMaxWorldEvents`.
    ///
    /// - Fails: never.
    u64 DroppedEvents() const { return events_dropped_; }

    /// Drops the events `Events` returns, so that a frame without an update does not see them again.
    ///
    /// - Fails: never.
    void ClearEvents() { delivered_.Clear(); }

    /// Returns whether an emitter has done all it will: a one-shot that has spawned and emptied; for a linked child,
    /// which has no schedule, one that is empty now.
    ///
    /// - Param handle: the emitter.
    /// - Fails: returns false for a stale handle.
    bool Finished(ParticleHandle handle) const;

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
    /// - Returns: `Ok`, `Stale`, or `InvalidParam` for too many, or for a linked child (it has no spawns of its own).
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

    /// Returns the gravity `SetGravity` set.
    ///
    /// - Fails: never.
    Vec3 Gravity() const { return gravity_; }

    /// Returns how fast an emitter was last said to move (`SetTransform`), or zero for an unknown one.
    ///
    /// - Param handle: the emitter.
    /// - Fails: never.
    Vec3 Velocity(ParticleHandle handle) const;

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

    /// Appends the handles of all emitters, in slot order.
    ///
    /// - Param out: the handles are appended.
    /// - Fails: never.
    /// - Ownership: borrowed for the call.
    void Handles(Vector<ParticleHandle>* out) const;

    /// Returns the planes, spheres and boxes the particles collide with, or null when there are none to list (no
    /// collision world, or one that is not analytic).
    ///
    /// - Fails: never.
    /// - Ownership: borrowed from the collision world the host set.
    const AnalyticCollision* CollisionSolids() const { return Planes(); }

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
    /// The buffer of an emitter on the GPU holds no particles; its schedule and counters are kept.
    ///
    /// - Param handle: the emitter.
    /// - Ownership: borrowed; valid until the emitter is destroyed, changes simulator, or the world is.
    /// - Fails: a stale handle gives null.
    const CpuEmitterState* State(ParticleHandle handle) const;

    /// Returns one hash of the slots, the handles' generations and every emitter's particles, in slot order (the
    /// emitters' own settings, such as position or a pending burst, show in the particles they make). A GPU emitter's
    /// particles are not read back: it adds its step and spawn counters.
    ///
    /// - Fails: never.
    u64 Hash() const;

    /// Returns the totals of the counters, those of destroyed emitters included, and how many emitters each simulator
    /// runs now.
    ///
    /// - Fails: never.
    WorldStats Stats() const;

private:
    struct HistoryStep
    {
        u64 step;
        u32 spawned;
        Vec3 gravity;
        Vec3 position;
        Vec3 velocity;
    };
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
        f32 time_scale = 1.0f;
        f32 spawn_scale = 1.0f;
        SimulatorKind simulator = SimulatorKind::Cpu;
        SimulatorReason reason = SimulatorReason::NoBackend;
        Vector<HistoryStep> history;  ///< A ring of the newest steps; empty without a backend.
        u32 history_next = 0;
        u32 history_count = 0;
        u8 events_mask = 0;  ///< The kinds it raises for the host.
        bool finished = false;
        ParticleHandle parent;  ///< The emitter whose events spawn in this one; invalid for a root.
        ParticleHandle children[kMaxSubEmitterLinks];
        SubEmitterLink links[kMaxSubEmitterLinks];
        u32 link_count = 0;
        Vector<ParticleStepEvent> step_events;  ///< The events of the step being run.
        Vector<SpawnTrigger> triggers;          ///< What the parent's step asks of this one.
        Vector<ParticleEvent> raised;           ///< For the host, until the update ends.
        u64 raised_dropped = 0;
    };
    struct Slot
    {
        u32 generation = 1;
        UniquePtr<Emitter> emitter;
    };
    struct StepJob;

    Emitter* Find(ParticleHandle handle);
    void StepGroup(u32 slot, Emitter* e, const StepParams& params);
    SimulatorReason OwnReason(const Emitter& e) const;
    SimulatorReason TreeReason(Emitter* e);
    Emitter* Root(Emitter* e);
    void Tree(u32 slot, Vector<u32>* out);
    void PlaceTree(u32 slot);
    void SendLinks(u32 slot);
    void Unify(u32 slot);
    static void Raise(Emitter* e, const ParticleEvent& event);
    static void AddCounters(const EmitterStats& from, WorldStats* to);
    static void StepRange(void* user, usize begin, usize end);
    StepParams ParamsOf(const Emitter& e) const;
    static void Remember(Emitter* e, const HistoryStep& step);
    bool SizeHistory(Emitter* e, const EmitterDesc& desc) const;
    void RunStep(u32 slot, Emitter* e, const StepParams& params);
    SimulatorReason Decide(const EmitterDesc& desc) const;
    const AnalyticCollision* Planes() const;
    u64 CapacityOn(SimulatorKind kind) const;
    void LogFallback(SimulatorReason reason) const;
    void PlaceAll();
    bool MakeCpuState(const Emitter& e, CpuEmitterState* out) const;
    void Replay(u32 slot, Emitter* e, CpuEmitterState* target);
    void MoveToCpu(u32 slot, Emitter* e, SimulatorReason reason);
    void Place(u32 slot, Emitter* e);

    ParticleConfig config_;
    ParticleGpuBackend* backend_ = nullptr;
    u32 planes_revision_ = 0;
    jobs::Scheduler* scheduler_;
    Vector<Slot> slots_;
    Vector<u32> live_slots_;  ///< The occupied slots in slot order, rebuilt each update.
    Vector<u32> ranked_;      ///< The same slots in throttle order, rebuilt each update.
    u32 live_ = 0;
    u64 next_order_ = 0;
    u64 trail_total_ = 0;  ///< Trail samples of all emitters.
    Vec3 gravity_ = Vec3(0.0f, 0.0f, 0.0f);
    const CollisionWorld* planes_ = nullptr;
    const CollisionWorld* world_ = nullptr;
    Vector<ParticleEvent> pending_;    ///< Raised in the last update.
    Vector<ParticleEvent> delivered_;  ///< Raised in the one before: what `Events` returns.
    bool keep_history_ = false;
    u64 events_dropped_ = 0;
    WorldStats retired_;  ///< The counters of the emitters destroyed: the totals never go down with them.
};

}  // namespace vse::particles
