#pragma once

//! Seeing what the particle system is doing: line segments for the emitters (the same `spatial::DebugLine` as the
//! spatial, physics and navigation drawings), the statistics of a frame and their overlay text. The module holds no
//! renderer type: a program turns the lines into a line pass and draws the text itself.

#include "containers/vector.h"
#include "particles/particle_world.h"
#include "spatial/spatial_debug.h"
#include "types.h"

namespace vse::particles
{

inline constexpr u32 kDebugCpuColor = 0xFF40C0FFu;       ///< An emitter simulated on the CPU.
inline constexpr u32 kDebugGpuColor = 0xFF40FF40u;       ///< An emitter simulated on the GPU.
inline constexpr u32 kDebugCapacityColor = 0xFF404040u;  ///< The capacity behind the live count.
inline constexpr u32 kDebugPlaneColor = 0xFFFF8040u;     ///< A collision plane, sphere or box.
inline constexpr u32 kDebugMotionColor = 0xFFE0E0E0u;    ///< A particle's velocity.

/// What `DebugDraw` draws.
///
/// - Thread-safety: thread-compatible plain value.
/// - Ownership: plain data.
struct ParticleDebugOptions
{
    bool bounds = true;         ///< A box round each emitter's particles (on the GPU: round all they could reach).
    bool shapes = true;         ///< The region each emitter spawns in.
    bool counts = true;         ///< An upright bar of 1 m: the live part of it in the emitter's colour.
    bool planes = true;         ///< The planes, spheres and boxes the particles collide with.
    bool velocities = true;     ///< The velocity of a sample of the particles (CPU emitters only).
    u32 velocity_samples = 32;  ///< The most velocity lines per emitter.
    f32 velocity_scale = 0.1f;  ///< Metres of line per metre per second.
    f32 plane_size = 4.0f;      ///< The side of the square that stands for a collision plane, in metres.
    u32 max_lines = 100000;     ///< Stops adding lines past this many.
};

/// Returns how far from its birth a particle of a description can be: a generous bound, not a tight one.
///
/// - Param desc: the description; borrowed for the call.
/// - Returns: a length in metres, without the emitter's offset or the entity's scale.
/// - Fails: never.
/// - Thread-safety: thread-safe.
/// - Ownership: borrowed for the call.
f32 EmitterReach(const EmitterDesc& desc);

/// Draws the emitters of a world as line segments.
///
/// - Param world: the world; only read.
/// - Param options: what to draw.
/// - Param lines: lines are appended; not cleared.
/// - Returns: how many lines were added.
/// - Fails: never.
/// - Thread-safety: thread-compatible: not during an update of `world`.
/// - Ownership: borrowed for the call.
u32 DebugDraw(const ParticleWorld& world, const ParticleDebugOptions& options, Vector<spatial::DebugLine>* lines);

/// What the renderer did in a frame, for `GatherStats`; all zero for a world that is not drawn.
///
/// - Thread-safety: thread-compatible plain value.
/// - Ownership: plain data.
struct ParticleRenderNumbers
{
    u32 gpu_steps = 0;         ///< Simulation steps recorded for the GPU.
    u32 draws = 0;             ///< Draw calls.
    u32 sorted_draws = 0;      ///< Emitters sorted this frame.
    u64 sorted_particles = 0;  ///< Particles in them: the cost of the sorting.
    u64 bytes_uploaded = 0;    ///< Bytes the CPU wrote for the GPU.
};

/// The figures of one frame.
///
/// - Thread-safety: thread-compatible plain value.
/// - Ownership: plain data.
struct ParticleStats
{
    u32 emitters = 0;              ///< Emitters in the world.
    u32 gpu_emitters = 0;          ///< Of them, on the GPU.
    u32 cpu_emitters = 0;          ///< Of them, on the CPU.
    u64 live = 0;                  ///< Live particles (a GPU emitter counts its window).
    u64 spawned = 0;               ///< Spawned since the earlier figures.
    u64 dropped = 0;               ///< Refused since then, by a full ring or by the world's budget.
    ParticleRenderNumbers render;  ///< What the renderer did.
};

/// Takes the figures of a frame.
///
/// - Param world: the world; only read.
/// - Param before: `world.Stats()` as it was a frame ago (a default value for the totals since the start).
/// - Param render: the renderer's numbers.
/// - Fails: never.
/// - Thread-safety: thread-compatible: not during an update of `world`.
/// - Ownership: borrowed for the call.
ParticleStats GatherStats(const ParticleWorld& world, const WorldStats& before, const ParticleRenderNumbers& render);

/// Writes the figures as the lines of an overlay.
///
/// - Param stats: the figures.
/// - Param out: receives the text, NUL terminated and cut to fit; may be null when `size` is 0.
/// - Param size: the bytes `out` holds.
/// - Returns: the length of the whole text, without the NUL.
/// - Fails: never.
/// - Thread-safety: thread-safe.
/// - Ownership: borrowed for the call.
usize StatsText(const ParticleStats& stats, char* out, usize size);

}  // namespace vse::particles
