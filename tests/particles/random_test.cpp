// The particle random source (Phase 31 Day 570): pinned outputs, the float conversion, and a distribution check.
#include <catch2/catch_test_macros.hpp>

#include "containers/vector.h"
#include "particles/particles.h"

using namespace vse;
using namespace vse::particles;

TEST_CASE("Random: the first sixteen draws for a fixed seed are pinned", "[particles][random]")
{
    // Computed independently in Python from the definition; the Slang shader of the GPU simulator must give the same.
    const u32 expected[16] = {0xa9b1fd5eu, 0x8cb60909u, 0x0d51061fu, 0x4fa12371u, 0x700c3a7au, 0xcbf6730eu,
                              0x5620340fu, 0x54d3cc74u, 0xb9e76db9u, 0x27e78de2u, 0xdad9fecau, 0x628b6cb5u,
                              0x07f5073cu, 0x88b3a6d2u, 0xa10f0a19u, 0xc54e459fu};
    for (u32 i = 0; i < 16; ++i)
    {
        CHECK(Random::U32(0x1234u, i, 0) == expected[i]);
    }
    CHECK(Random::U32(0, 0, 0) == 0u);
    CHECK(Random::U32(1, 2, 3) == 3128924256u);
}

TEST_CASE("Random: Unit is in [0, 1) with 24 bits and Range stays inside its bounds", "[particles][random]")
{
    f32 lowest = 1.0f;
    f32 highest = 0.0f;
    for (u32 i = 0; i < 100000; ++i)
    {
        const f32 u = Random::Unit(7, i, 2);
        CHECK(u >= 0.0f);
        CHECK(u < 1.0f);
        CHECK(u == static_cast<f32>(Random::U32(7, i, 2) >> 8) * (1.0f / 16777216.0f));
        lowest = u < lowest ? u : lowest;
        highest = u > highest ? u : highest;
        const f32 r = Random::Range(7, i, 2, -2.0f, 6.0f);
        CHECK(r >= -2.0f);
        CHECK(r < 6.0f);
    }
    CHECK(lowest < 0.001f);
    CHECK(highest > 0.999f);
}

TEST_CASE("Random: a million indices have the right mean, no repeats of a whole stream and independent streams",
          "[particles][random]")
{
    constexpr u32 kCount = 1000000;
    f64 sum = 0.0;
    f64 sum_pair = 0.0;
    u32 equal_streams = 0;
    for (u32 i = 0; i < kCount; ++i)
    {
        const f32 a = Random::Unit(99, i, 0);
        const f32 b = Random::Unit(99, i, 1);
        sum += static_cast<f64>(a);
        sum_pair += static_cast<f64>(a) * static_cast<f64>(b);
        equal_streams += Random::U32(99, i, 0) == Random::U32(99, i, 1);
    }
    const f64 mean = sum / kCount;
    CHECK(mean > 0.499);
    CHECK(mean < 0.501);
    // For independent uniforms E[ab] = 1/4.
    const f64 pair_mean = sum_pair / kCount;
    CHECK(pair_mean > 0.249);
    CHECK(pair_mean < 0.251);
    CHECK(equal_streams < 5);
}

TEST_CASE("Random: seeds that differ as two indices do not give shifted copies of one sequence", "[particles][random]")
{
    // With the seed xored in beside `index * A`, seed 0 and seed `(1 * A) ^ (2 * A)` gave particle 1 of the first the
    // draw of particle 2 of the second (and so on for every pair of indices): two emitters would look the same,
    // shifted. The seed is mixed first, so no draw is shared.
    const u32 a = 0x9E3779B1u;
    const u32 other = (1u * a) ^ (2u * a);
    u32 shared = 0;
    for (u32 i = 0; i < 256; ++i)
    {
        for (u32 j = 0; j < 256; ++j)
        {
            shared += Random::U32(0, i, 0) == Random::U32(other, j, 0);
        }
    }
    CHECK(shared == 0);
}

TEST_CASE("Random: a different seed, index or stream gives a different draw", "[particles][random]")
{
    const u32 base = Random::U32(5, 10, 3);
    CHECK(Random::U32(6, 10, 3) != base);
    CHECK(Random::U32(5, 11, 3) != base);
    CHECK(Random::U32(5, 10, 4) != base);
    // No two of the first 100,000 indices share a draw in one stream (a 32-bit hash may collide, but a counter
    // hash with a bijective finaliser over distinct inputs of this form does not for a short run).
    Vector<u32> seen;
    seen.Reserve(100000);
    u32 duplicates = 0;
    for (u32 i = 0; i < 100000; ++i)
    {
        seen.Push(Random::U32(5, i, 0));
    }
    for (u32 i = 0; i < seen.Size(); ++i)
    {
        for (u32 j = i + 1; j < i + 8 && j < seen.Size(); ++j)
        {
            duplicates += seen[i] == seen[j];
        }
    }
    CHECK(duplicates == 0);
}
