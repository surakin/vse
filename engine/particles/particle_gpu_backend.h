#pragma once

//! What the particle world asks of a simulator that keeps an emitter's particles on the GPU. The world keeps the
//! schedule and a short history of the steps; the backend keeps the particles.

#include "math/vector.h"
#include "containers/span.h"
#include "particles/emitter_desc.h"
#include "particles/particle_events.h"
#include "particles/particle_collision.h"
#include "particles/particle_settings.h"
#include "types.h"

namespace vse::particles
{

/// Which simulator an emitter runs on.
enum class SimulatorKind : u8
{
    Cpu = 0,  ///< The CPU simulator, the reference.
    Gpu = 1,  ///< The GPU simulator.
};

/// Why an emitter runs on the CPU.
enum class SimulatorReason : u8
{
    None = 0,              ///< It runs on the GPU.
    Setting = 1,           ///< `particles.simulation` is `cpu`.
    NoBackend = 2,         ///< The world has no GPU backend.
    NoCompute = 3,         ///< The device runs no compute shaders, or takes none of ours.
    SurfaceShape = 4,      ///< It emits from a mesh's surface.
    WorldCollision = 5,    ///< It collides with the physics world.
    TooManySolids = 6,     ///< The analytic set holds more solids than the shader does.
    AllocationFailed = 7,  ///< The device refused its buffers, or lost them and could not make them again.
    CollisionSet = 8,      ///< It collides with a set that is not an `AnalyticCollision`.
    Events,                ///< Its events are read: the GPU keeps them to itself.
    Linked,                ///< It is linked to an emitter that cannot run on the GPU.
};

/// Returns a short name of a reason, for a log or an overlay.
///
/// - Ownership: a static string.
/// - Fails: never.
const char* SimulatorReasonName(SimulatorReason reason);

/// The inputs of one GPU step.
///
/// - Thread-safety: thread-compatible plain data.
struct GpuStepRequest
{
    u32 spawn = 0;                           ///< The particles the schedule asks for.
    u64 step = 0;                            ///< The schedule's step number.
    Vec3 gravity = Vec3(0.0f, 0.0f, 0.0f);   ///< Added to every velocity.
    Vec3 position = Vec3(0.0f, 0.0f, 0.0f);  ///< Where the emitter is.
    Vec3 velocity = Vec3(0.0f, 0.0f, 0.0f);  ///< How fast it moves.
    bool replay = false;                     ///< A step run again: every spawn is taken, at the cost of the oldest.
    Vec3 trigger_offset = Vec3(0.0f, 0.0f, 0.0f);  ///< For a child: from its parent's space to its own.
    bool throttled = false;                        ///< For a child: the world is over budget, so nothing is spawned.
};

/// One link of a parent emitter as the backend takes it.
///
/// - Thread-safety: thread-compatible plain data.
struct GpuSubEmitter
{
    u32 child_slot = 0;   ///< The child's slot.
    SubEmitterLink link;  ///< When and how many; its `emitter` is not used.
};

/// A GPU simulator as the world sees it. An emitter is named by the world's slot number.
///
/// - Thread-safety: owner-thread-only; the world calls it from the thread it is updated on.
class ParticleGpuBackend
{
public:
    virtual ~ParticleGpuBackend() = default;

    /// Returns `None` when an emitter of this description can run here, else why not.
    virtual SimulatorReason Supports(const EmitterDesc& desc, const AnalyticCollision* planes) const = 0;
    /// Makes (or makes again) the emitter of a slot, empty. Returns false when it cannot; nothing is kept then.
    ///
    /// - Fails: as returned.
    virtual bool Create(u32 slot, const EmitterDesc& desc, const ParticleConfig& config,
                        const AnalyticCollision* planes) = 0;
    /// Gives a slot's emitter a changed description or collision set; its particles stay.
    ///
    /// - Fails: false when it cannot; the emitter is then not to be stepped here.
    virtual bool Update(u32 slot, const EmitterDesc& desc, const AnalyticCollision* planes) = 0;
    /// Frees the emitter of a slot.
    virtual void Destroy(u32 slot) = 0;
    /// Empties a slot's emitter and makes `next_index` the spawn index of its next particle, for a replay.
    virtual void Restart(u32 slot, u32 next_index) = 0;
    /// Plans one step and returns how many spawns it accepted.
    virtual u32 Step(u32 slot, const GpuStepRequest& request) = 0;
    /// Returns how many particles the slot's window holds (dead ones included).
    virtual u32 WindowCount(u32 slot) const = 0;
    /// Returns whether the slot's particles can still be simulated (false after a lost allocation).
    ///
    /// - Fails: false for a slot without an emitter.
    virtual bool Alive(u32 slot) const = 0;
    /// Returns true once after the device lost the slot's particles: the world replays them.
    ///
    /// - Fails: false for a slot without an emitter.
    virtual bool TakeReplayRequest(u32 slot) = 0;
    /// Says which emitters an emitter's events spawn into, and whether it is such a child itself. A child has no
    /// schedule: each of its `Step`s spawns what its parents' events of their last `Step` ask, and it must follow them
    /// in the order of the calls.
    ///
    /// - Param slot: a slot `Create` accepted.
    /// - Param links: at most `kMaxSubEmitterLinks`, each with a child slot `Create` accepted.
    /// - Param child: whether another emitter's links name this one.
    /// - Returns: false when the backend cannot; the world then runs the group on the CPU.
    /// - Ownership: borrows `links` for the call.
    /// - Fails: as returned.
    virtual bool SetLinks(u32 slot, Span<const GpuSubEmitter> links, bool child)
    {
        (void)slot;
        return links.Size() == 0 && !child;
    }
};

}  // namespace vse::particles
