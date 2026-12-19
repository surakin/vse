// Curves and gradients (Phase 31 Day 570).
#include <catch2/catch_test_macros.hpp>

#include "lang/limits.h"
#include "lang/scalar.h"
#include "particles/particles.h"

using namespace vse;
using namespace vse::particles;

TEST_CASE("Curve: an empty curve is 1, a constant is constant and a line is linear", "[particles][curve]")
{
    const Curve empty;
    CHECK(empty.Evaluate(0.0f) == 1.0f);
    CHECK(empty.Evaluate(0.7f) == 1.0f);
    const Curve constant = Curve::Constant(3.0f);
    CHECK(constant.Evaluate(0.0f) == 3.0f);
    CHECK(constant.Evaluate(1.0f) == 3.0f);
    const Curve line = Curve::Linear(2.0f, 6.0f);
    CHECK(line.Evaluate(0.0f) == 2.0f);
    CHECK(line.Evaluate(0.5f) == 4.0f);
    CHECK(line.Evaluate(1.0f) == 6.0f);
}

TEST_CASE("Curve: it clamps outside its range, holds the end values and treats a NaN age as zero", "[particles][curve]")
{
    Curve c;
    REQUIRE(c.Add(0.25f, 1.0f) == Status::Ok);
    REQUIRE(c.Add(0.75f, 3.0f) == Status::Ok);
    CHECK(c.Evaluate(-5.0f) == 1.0f);
    CHECK(c.Evaluate(0.0f) == 1.0f);
    CHECK(c.Evaluate(0.5f) == 2.0f);
    CHECK(c.Evaluate(1.0f) == 3.0f);
    CHECK(c.Evaluate(9.0f) == 3.0f);
    CHECK(c.Evaluate(Limits<f32>::QuietNaN()) == 1.0f);
}

TEST_CASE("Curve: Add refuses an unsorted, out-of-range or non-finite point and a full curve", "[particles][curve]")
{
    Curve c;
    CHECK(c.Add(0.5f, 1.0f) == Status::Ok);
    CHECK(c.Add(0.5f, 2.0f) == Status::InvalidParam);  // not after the last
    CHECK(c.Add(0.2f, 2.0f) == Status::InvalidParam);
    CHECK(c.Add(1.5f, 2.0f) == Status::InvalidParam);
    CHECK(c.Add(0.6f, Limits<f32>::Infinity()) == Status::InvalidParam);
    CHECK(c.Add(0.6f, Limits<f32>::QuietNaN()) == Status::InvalidParam);
    CHECK(c.count == 1);
    for (u32 i = 1; i < kMaxCurvePoints; ++i)
    {
        REQUIRE(c.Add(0.5f + 0.03f * static_cast<f32>(i), 1.0f) == Status::Ok);
    }
    CHECK(c.count == kMaxCurvePoints);
    CHECK(c.Add(0.999f, 1.0f) == Status::Budget);
}

TEST_CASE("Curve: Validate refuses a hostile curve and never reads past the table", "[particles][curve]")
{
    Curve c = Curve::Linear(0.0f, 1.0f);
    CHECK(c.Validate() == Status::Ok);
    c.points[1].t = 0.0f;  // equal to the first: not increasing
    CHECK(c.Validate() == Status::InvalidParam);
    c = Curve::Linear(0.0f, 1.0f);
    c.points[1].value = Limits<f32>::QuietNaN();
    CHECK(c.Validate() == Status::InvalidParam);
    c = Curve::Linear(0.0f, 1.0f);
    c.points[0].value = 1.0e30f;
    CHECK(c.Validate() == Status::InvalidParam);
    c = Curve::Linear(0.0f, 1.0f);
    c.count = 1000000;  // a count from a damaged blob
    CHECK(c.Validate() == Status::InvalidParam);
    // evaluating it reads at most kMaxCurvePoints points: the last of them is the value at the end
    CHECK(c.Evaluate(1.0f) == c.points[kMaxCurvePoints - 1].value);
    CHECK(c.Add(0.9f, 1.0f) == Status::InvalidParam);  // and adding to it never reads through the damaged count
    Curve full;
    for (u32 i = 0; i < kMaxCurvePoints; ++i)
    {
        REQUIRE(full.Add(0.05f * static_cast<f32>(i), 1.0f) == Status::Ok);
    }
    CHECK(full.Add(0.99f, 1.0f) == Status::Budget);
    Gradient damaged;
    damaged.count = 1000000;
    CHECK(damaged.Add(0.5f, ParticleColour()) == Status::InvalidParam);
}

TEST_CASE("Gradient: white when empty, interpolates every component and holds the ends", "[particles][gradient]")
{
    const Gradient none;
    CHECK(none.Evaluate(0.3f).r == 1.0f);
    CHECK(none.Evaluate(0.3f).a == 1.0f);
    Gradient g;
    REQUIRE(g.Add(0.0f, ParticleColour{1.0f, 0.0f, 0.0f, 1.0f}) == Status::Ok);
    REQUIRE(g.Add(1.0f, ParticleColour{0.0f, 0.0f, 2.0f, 0.0f}) == Status::Ok);
    const ParticleColour mid = g.Evaluate(0.5f);
    CHECK(mid.r == 0.5f);
    CHECK(mid.g == 0.0f);
    CHECK(mid.b == 1.0f);
    CHECK(mid.a == 0.5f);
    CHECK(g.Evaluate(-1.0f).r == 1.0f);
    CHECK(g.Evaluate(2.0f).b == 2.0f);
    CHECK(g.Add(0.5f, ParticleColour()) == Status::InvalidParam);
    CHECK(g.Validate() == Status::Ok);
    g.stops[0].colour.g = Limits<f32>::Infinity();
    CHECK(g.Validate() == Status::InvalidParam);
    g.stops[0].colour.g = -1.0f;  // a factor on a colour is not negative
    CHECK(g.Validate() == Status::InvalidParam);
    CHECK(Gradient().Add(0.5f, ParticleColour{-1.0f, 0.0f, 0.0f, 1.0f}) == Status::InvalidParam);
    g.stops[0].colour.g = 0.0f;
    g.count = 99;
    CHECK(g.Validate() == Status::InvalidParam);
}
