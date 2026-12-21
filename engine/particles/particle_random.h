#pragma once

//! The random source of the particle module: a counter-based generator on 32-bit integers.
//!
//! It has no state: the draw is a function of (seed, index, stream), so any thread, a replay or the GPU shader (Slang,
//! the same integer operations) gets the same bits for a particle's birth parameters.

#include "types.h"

namespace vse::particles
{

/// Which number of a new particle a random draw is for. The streams are part of the contract: the GPU shader draws the
/// same stream for the same field, so a particle is the same on both simulators. Streams of different fields never
/// share a number.
///
/// - Thread-safety: thread-safe constants.
enum SpawnStream : u32
{
    kStreamLifetime = 0,         ///< The lifetime.
    kStreamSpeed = 1,            ///< The initial speed.
    kStreamSize = 2,             ///< The initial size.
    kStreamRotation = 3,         ///< The initial rotation.
    kStreamAngularVelocity = 4,  ///< The rotation rate.
    kStreamColourR = 5,          ///< The red of the start colour.
    kStreamColourG = 6,          ///< The green of the start colour.
    kStreamColourB = 7,          ///< The blue of the start colour.
    kStreamColourA = 8,          ///< The alpha of the start colour.
    kStreamShapeA = 9,       ///< The first number of the shape's sample (a height, an angle fraction, a coordinate).
    kStreamShapeB = 10,      ///< The second number of the shape's sample.
    kStreamShapeC = 11,      ///< The third number of the shape's sample (the radius of a volume, the face of a box).
    kStreamShapeD = 12,      ///< The fourth number of the shape's sample.
    kStreamShapeE = 13,      ///< The fifth number of the shape's sample.
    kStreamSpreadCos = 14,   ///< The cosine of the deviation of the direction.
    kStreamSpreadTurn = 15,  ///< The angle around the direction of that deviation.
    kStreamSurfaceTriangle = 16,  ///< The triangle picked on a mesh surface.
    kStreamSubEmitter = 40,       ///< Whether a particle a parent's event asks for is born.
};

/// Counter-based random numbers. The integer draw is exact everywhere; `Unit` is `(hash >> 8) / 2^24`, which is exact
/// in `f32`.
///
/// - Thread-safety: thread-safe; every function is pure.
struct Random
{
    /// The `lowbias32` finaliser: a bijection of 32 bits that spreads every input bit over all the output bits.
    ///
    /// - Fails: never.
    static constexpr u32 Mix(u32 x)
    {
        x ^= x >> 16;
        x *= 0x7feb352du;
        x ^= x >> 15;
        x *= 0x846ca68bu;
        x ^= x >> 16;
        return x;
    }

    /// A 32-bit hash of the three inputs.
    ///
    /// The seed is mixed first, so that seeds which differ in a few bits do not give shifted copies of one sequence;
    /// then the index and the stream, each multiplied by an odd constant, are xored in and the result is mixed again.
    /// Different streams of one index are independent for the purposes of an effect.
    ///
    /// - Param seed: the emitter's seed.
    /// - Param index: the particle's spawn index (or any counter).
    /// - Param stream: which number of that particle (position, speed, size...).
    /// - Returns: the 32 bits.
    /// - Fails: never.
    static constexpr u32 U32(u32 seed, u32 index, u32 stream)
    {
        return Mix(Mix(seed) ^ (index * 0x9E3779B1u) ^ (stream * 0x85EBCA6Bu));
    }

    /// A number in `[0, 1)` with 24 random bits.
    ///
    /// - Fails: never.
    static constexpr f32 Unit(u32 seed, u32 index, u32 stream)
    {
        return static_cast<f32>(U32(seed, index, stream) >> 8) * (1.0f / 16777216.0f);
    }

    /// A number in `[min, max)`: `min + (max - min) * Unit(...)`.
    ///
    /// - Fails: never.
    static constexpr f32 Range(u32 seed, u32 index, u32 stream, f32 min, f32 max)
    {
        return min + (max - min) * Unit(seed, index, stream);
    }
};

}  // namespace vse::particles
