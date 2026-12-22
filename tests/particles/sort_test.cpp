// The drawing order of a buffer's particles: the key, the modes, stability and the order of a large random set.
#include <catch2/catch_test_macros.hpp>

#include "lang/limits.h"
#include "particles/particle_sort.h"

using namespace vse;
using namespace vse::particles;

namespace
{

// A buffer whose particle i sits at depth `depths[i]` along -z from the origin.
ParticleBuffer SortBuffer(const Vector<f32>& depths)
{
    ParticleBuffer b;
    REQUIRE(ParticleBuffer::Create(static_cast<u32>(depths.Size()), &b) == Status::Ok);
    for (usize i = 0; i < depths.Size(); ++i)
    {
        b.position_z[i] = -depths[i];
        b.spawn_index[i] = static_cast<u32>(i);
        b.flags[i] = 0;
    }
    b.first = 0;
    b.count = static_cast<u32>(depths.Size());
    return b;
}

}  // namespace

TEST_CASE("The sort key orders depths, and a depth that is not a number is last", "[particles][sort]")
{
    const f32 depths[] = {-1000.0f, -2.5f, -0.0f, 0.0f, 1.0e-30f, 0.5f, 3.0f, 1.0e30f};
    for (usize i = 0; i + 1 < sizeof(depths) / sizeof(depths[0]); ++i)
    {
        CHECK(SortKeyOfDepth(depths[i]) >= SortKeyOfDepth(depths[i + 1]));  // a larger depth has a smaller key
    }
    CHECK(SortKeyOfDepth(1.0f) < SortKeyOfDepth(-1.0f));
    CHECK(SortKeyOfDepth(Limits<f32>::QuietNaN()) == 0xFFFFFFFEu);
    CHECK(SortKeyOfDepth(Limits<f32>::Infinity()) == 0xFFFFFFFEu);
    CHECK(SortKeyOfDepth(-Limits<f32>::Infinity()) == 0xFFFFFFFEu);
    CHECK(SortKeyOfDepth(-3.0e38f) < 0xFFFFFFFEu);
    CHECK(SortKeyOfDepth(-0.0f) == SortKeyOfDepth(0.0f));  // one depth: spawn order decides
}

TEST_CASE("Distance puts the farthest first, equal depths keep the spawn order, the dead are left out",
          "[particles][sort]")
{
    Vector<f32> depths;
    for (f32 d : {5.0f, 1.0f, 5.0f, 3.0f, 9.0f, 3.0f})
    {
        depths.Push(d);
    }
    ParticleBuffer b = SortBuffer(depths);
    b.flags[4] = kParticleDead;  // the farthest is dead
    SortScratch scratch;
    Vector<u32> order;
    SortView view;  // looks along -z from the origin, so the depth of z = -d is d
    REQUIRE(SortParticles(b, SortMode::Distance, view, &scratch, &order) == Status::Ok);
    const u32 expected[] = {0, 2, 3, 5, 1};
    REQUIRE(order.Size() == 5);
    for (u32 i = 0; i < 5; ++i)
    {
        CHECK(order[i] == expected[i]);
    }
}

TEST_CASE("The age modes follow the ring, from its first slot", "[particles][sort]")
{
    Vector<f32> depths;
    for (u32 i = 0; i < 6; ++i)
    {
        depths.Push(1.0f);
    }
    ParticleBuffer b = SortBuffer(depths);
    b.first = 4;  // the window wraps: slots 4, 5, 0, 1
    b.count = 4;
    b.flags[5] = kParticleDead;
    SortScratch scratch;
    Vector<u32> order;
    const SortView view;
    REQUIRE(SortParticles(b, SortMode::OldestFirst, view, &scratch, &order) == Status::Ok);
    REQUIRE(order.Size() == 3);
    CHECK(order[0] == 4);
    CHECK(order[1] == 0);
    CHECK(order[2] == 1);
    REQUIRE(SortParticles(b, SortMode::YoungestFirst, view, &scratch, &order) == Status::Ok);
    REQUIRE(order.Size() == 3);
    CHECK(order[0] == 1);
    CHECK(order[1] == 0);
    CHECK(order[2] == 4);
    REQUIRE(SortParticles(b, SortMode::None, view, &scratch, &order) == Status::Ok);
    CHECK(order.Size() == 3);
    b.count = 0;
    REQUIRE(SortParticles(b, SortMode::Distance, view, &scratch, &order) == Status::Ok);
    CHECK(order.Size() == 0);
}

TEST_CASE("A million random depths come out ordered and stable", "[particles][sort]")
{
    constexpr u32 kCount = 1000000;
    Vector<f32> depths;
    depths.Resize(kCount);
    u32 state = 12345;
    for (u32 i = 0; i < kCount; ++i)
    {
        state = state * 1664525u + 1013904223u;
        // Few distinct values among many, so that ties are common, and both signs.
        depths[i] = static_cast<f32>(static_cast<i32>(state >> 16) % 2000 - 1000) * 0.25f;
    }
    ParticleBuffer b = SortBuffer(depths);
    SortScratch scratch;
    Vector<u32> order;
    const SortView view;
    REQUIRE(SortParticles(b, SortMode::Distance, view, &scratch, &order) == Status::Ok);
    REQUIRE(order.Size() == kCount);
    for (u32 i = 0; i + 1 < kCount; ++i)
    {
        const f32 a = depths[order[i]];
        const f32 c = depths[order[i + 1]];
        REQUIRE(a >= c);
        if (a == c)
        {
            REQUIRE(order[i] < order[i + 1]);  // equal depths: spawn order
        }
    }
}
