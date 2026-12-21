#pragma once

//! The emitter description: everything an effect says about one stream of particles, as plain data.
//!
//! It is read from an asset, from a host's call or from a script, and every field is untrusted until `Validate` has
//! passed it.

#include "math/vector.h"
#include "particles/particle_curve.h"
#include "particles/particle_types.h"
#include "types.h"

namespace vse::particles
{

/// A closed range of numbers; a draw is `min + (max - min) * unit`. `min == max` is a constant.
///
/// - Thread-safety: thread-compatible plain value.
struct RangeF
{
    f32 min = 0.0f;  ///< The low end.
    f32 max = 0.0f;  ///< The high end; not below `min`.
};

/// Where a new particle appears.
enum class ShapeKind : u8
{
    Point = 0,       ///< At the emitter's origin.
    Sphere = 1,      ///< In (or on) a ball of `radius`.
    Hemisphere = 2,  ///< In (or on) the upper half of a ball of `radius` (y up).
    Box = 3,         ///< In (or on) a box of half sizes `extent`.
    Disc = 4,        ///< On a disc of `radius` in the xz plane, over `arc` radians.
    Cone = 5,        ///< From the apex, spread within `angle` of the +y axis, out to `radius` along it.
    Edge = 6,        ///< On a line along x of half length `extent.x`.
    Surface = 7,     ///< On the surface of a mesh the host gives the emitter, along the triangle's normal.
};

/// The shape of the emitting region.
///
/// - Thread-safety: thread-compatible plain value.
struct ShapeDesc
{
    ShapeKind kind = ShapeKind::Point;     ///< Which shape.
    Vec3 extent = Vec3(0.5f, 0.5f, 0.5f);  ///< Half sizes of a box; `x` is the half length of an edge.
    f32 radius = 0.5f;                     ///< Radius of a sphere, hemisphere, disc or cone.
    f32 angle = 0.4363323f;                ///< Half angle of a cone in radians, 0 to pi/2.
    f32 arc = 6.2831853f;                  ///< The arc of a disc in radians, above 0 to 2 pi.
    bool surface_only = false;             ///< Whether particles start on the surface, not inside.
};

/// A burst: `count` particles at `time` seconds into the loop, repeated `repeats` more times every `interval`.
///
/// - Thread-safety: thread-compatible plain value.
struct BurstDesc
{
    f32 time = 0.0f;      ///< Seconds after the start (after the delay), below the loop's `duration`.
    u32 count = 0;        ///< How many particles; at most `kMaxEmitterParticles`.
    f32 interval = 0.0f;  ///< Seconds between repeats; at least `kMinSeconds` when `repeats` is above 0.
    u32 repeats = 0;      ///< How many more times; at most 65535.
};

/// When particles are made.
///
/// - Thread-safety: thread-compatible plain value.
struct SpawnDesc
{
    f32 rate = 10.0f;              ///< Particles per second, 0 to 1,000,000.
    BurstDesc bursts[kMaxBursts];  ///< The bursts, the first `burst_count`.
    u32 burst_count = 0;           ///< How many bursts.
    bool looping = true;           ///< Whether the emitter starts again after `duration`.
    f32 duration = 5.0f;           ///< Seconds of one loop, `kMinSeconds` to `kMaxSeconds`.
    f32 start_delay = 0.0f;        ///< Seconds before the first spawn.
    bool prewarm = false;          ///< Whether the emitter starts as if it had already run for its lifetime.
};

/// Whether particles move with the emitter.
enum class SimulationSpace : u8
{
    World = 0,  ///< Particles stay where they were born when the emitter moves.
    Local = 1,  ///< Particles move with the emitter.
};

/// What a force does. Every force changes a particle's velocity once per step, in the order they are listed.
enum class ForceKind : u8
{
    Gravity = 0,  ///< Accelerates by `vector * strength` metres per second squared.
    Drag = 1,  ///< Slows the particle: the velocity loses `(strength + quadratic * speed) * dt` of itself, never more
               ///< than all.
    Wind = 2,  ///< Pulls the velocity towards `vector` (the air's velocity) at `strength` per second, gusting by `rate`
               ///< at `frequency` Hz.
    Attractor = 3,  ///< Accelerates towards `origin` by `strength` metres per second squared, fading with the distance
                    ///< over `radius`.
    Vortex = 4,  ///< Pulls the velocity across the axis `vector` through `origin` towards a swirl of `strength` metres
                 ///< per second at `rate` per second, fading over `radius`; the velocity along the axis is left alone.
    Radial = 5,  ///< Accelerates away from `origin` by `strength`, falling linearly to 0 at `radius`.
    Noise = 6,   ///< A curl-noise acceleration of amplitude `strength` at `frequency` cycles per metre, the field
                 ///< scrolling along `vector` lattice units per second.
};

/// One force of an emitter. Which fields a kind reads is named on `ForceKind`; the others are ignored.
///
/// - Thread-safety: thread-compatible plain value.
struct ForceDesc
{
    ForceKind kind = ForceKind::Gravity;    ///< Which force.
    Vec3 vector = Vec3(0.0f, -9.8f, 0.0f);  ///< A direction, an acceleration or a velocity, by kind.
    Vec3 origin = Vec3(
        0.0f, 0.0f,
        0.0f);  ///< A centre, relative to the emitter (a world-space emitter's particles feel it where the emitter is).
    f32 strength = 1.0f;   ///< The size of the effect, by kind.
    f32 quadratic = 0.0f;  ///< For a drag, the coefficient on the speed, per metre.
    f32 radius = 1.0f;     ///< The distance of the fall-off, metres, at least 1e-4 for the kinds that use it.
    f32 rate = 0.0f;       ///< For a vortex the coupling per second, for a wind the gust's size as a fraction.
    f32 frequency = 1.0f;  ///< For noise the cycles per metre, for a wind the gusts per second.
};

/// What a particle may hit.
enum class CollisionMode : u8
{
    Off = 0,     ///< Particles go through everything.
    Planes = 1,  ///< They hit the host's analytic set (planes, spheres, boxes) only.
    World = 2,   ///< They hit that set and the physics world (terrain included).
};

/// What a particle does when it hits.
enum class CollisionResponse : u8
{
    Kill = 0,    ///< It dies.
    Bounce = 1,  ///< It reflects, losing speed by the restitution and friction.
    Stick = 2,   ///< It stops where it hit and stays until its lifetime ends.
};

/// How an emitter's particles collide. Only a world-space emitter may collide (a local one's particles are not in the
/// world's frame).
///
/// - Thread-safety: thread-compatible plain value.
struct CollisionDesc
{
    CollisionMode mode = CollisionMode::Off;               ///< What is hit.
    CollisionResponse response = CollisionResponse::Kill;  ///< What happens.
    f32 restitution = 0.5f;    ///< The share of the speed along the normal kept by a bounce, 0 to 1.
    f32 friction = 0.0f;       ///< The share of the speed along the surface lost by a bounce, 0 to 1.
    f32 radius = 0.0f;         ///< The particle's radius for the test, metres, not negative.
    f32 lifetime_loss = 0.0f;  ///< The share of the lifetime a hit uses up, 0 to 1.
};

/// The most positions a particle's trail remembers.
inline constexpr u32 kMaxTrailPoints = 32;

/// The ribbon a particle leaves behind: the positions it had, sampled at a fixed interval of its age.
///
/// - Thread-safety: thread-compatible plain value.
struct TrailDesc
{
    u32 points = 0;    ///< How many positions are remembered: 0 for no trail, else 2 to `kMaxTrailPoints`.
    f32 step = 0.05f;  ///< Seconds between two positions, `kMinSeconds` to `kMaxSeconds`; rounded to a whole number
                       ///< of simulation steps, at least one.
};

/// Returns how many simulation steps lie between two positions of a trail.
///
/// - Param trail: a trail with a `step` within its limits.
/// - Param steps_per_second: the simulation's rate.
/// - Returns: the steps, at least 1.
/// - Fails: never.
inline u32 TrailStride(const TrailDesc& trail, u32 steps_per_second)
{
    const u32 stride = static_cast<u32>(trail.step * static_cast<f32>(steps_per_second) + 0.5f);
    return stride < 1 ? 1 : stride;
}

/// One stream of particles.
///
/// A loader that fills it from bytes reads `looping`, `prewarm` and `surface_only` as bytes and refuses any other value
/// than 0 and 1 itself: a `bool` holding another bit pattern is undefined behaviour before `Validate` can see it.
///
/// - Thread-safety: thread-compatible plain data; `Validate` is const.
struct EmitterDesc
{
    u32 capacity = 1000;                     ///< The ring's size: the most live particles, 1 to `kMaxEmitterParticles`.
    u32 seed = 0;                            ///< Mixed into every random draw of this emitter.
    RangeF lifetime = {1.0f, 1.0f};          ///< Seconds a particle lives, `kMinSeconds` to `kMaxSeconds`.
    SpawnDesc spawn;                         ///< When particles are made.
    ShapeDesc shape;                         ///< Where.
    RangeF speed = {1.0f, 1.0f};             ///< Initial speed in metres per second along the direction.
    f32 spread = 0.0f;                       ///< Random deviation of the direction in radians, 0 to pi.
    RangeF angular_velocity = {0.0f, 0.0f};  ///< Rotation rate in radians per second.
    RangeF size = {0.1f, 0.1f};              ///< Initial size in metres, not negative.
    RangeF start_rotation = {0.0f, 0.0f};    ///< Initial rotation in radians.
    ParticleColour colour_min;               ///< Low end of the start colour; each component is drawn alone.
    ParticleColour colour_max;               ///< High end of the start colour.
    SimulationSpace space = SimulationSpace::World;  ///< Whether particles follow the emitter.
    f32 inherit_velocity = 0.0f;   ///< The fraction of the emitter's velocity a new particle starts with.
    Curve size_over_life;          ///< A factor on the size over the normalised age.
    Curve speed_over_life;         ///< A factor on the velocity over the normalised age.
    Curve alpha_over_life;         ///< A factor on the alpha over the normalised age.
    Curve size_y_over_life;        ///< A further factor on the height of the quad over the normalised age (the aspect).
    Curve rotation_over_life;      ///< A factor on the rotation rate over the normalised age.
    ForceDesc forces[kMaxForces];  ///< The forces, the first `force_count` of them.
    u32 force_count = 0;           ///< How many forces.
    CollisionDesc collision;       ///< How the particles collide.
    TrailDesc trail;               ///< The ribbon behind each particle, if any.
    Gradient colour_over_life;     ///< A factor on the colour over the normalised age.

    /// Checks every field.
    ///
    /// Numbers are finite and within the limits, ranges have `min <= max`, the capacity is within
    /// `kMaxEmitterParticles`, lifetimes within `kMaxSeconds`, there are at most `kMaxBursts` bursts, and the curves
    /// and the gradient are valid.
    ///
    /// - Returns: `Ok`, or `InvalidParam` for the first field that fails (a NaN, an infinity, a negative lifetime, a
    ///   count of four billion, an unsorted curve).
    /// - Fails: as returned; never aborts and never allocates.
    Status Validate() const;
};

}  // namespace vse::particles
