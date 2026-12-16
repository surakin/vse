#pragma once

//! The random stream of the navigation queries: a seed gives the same points on every machine. Nothing here is global.

#include "types.h"

namespace vse::nav
{

/// A SplitMix64 stream: integer arithmetic only, so the same bits on every machine.
///
/// - Thread-safety: thread-compatible; one stream per user, never shared.
/// - Ownership: plain data.
class NavRandom
{
public:
    /// Makes a stream from a seed.
    ///
    /// - Param seed: any value.
    /// - Fails: never.
    explicit NavRandom(u64 seed = 1) : state_(seed) {}

    /// Returns the next 64 random bits.
    ///
    /// - Fails: never.
    u64 Next()
    {
        state_ += 0x9E3779B97F4A7C15ull;
        u64 z = state_;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }

    /// Returns the next number from 0 up to but not including 1 (24 random bits).
    ///
    /// - Fails: never.
    f32 NextFloat() { return static_cast<f32>(Next() >> 40) * (1.0f / 16777216.0f); }

private:
    u64 state_;
};

}  // namespace vse::nav
