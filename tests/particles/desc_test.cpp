// The emitter description and its validation (Phase 31 Day 570): a hostile description is refused by value.
#include <catch2/catch_test_macros.hpp>

#include "lang/limits.h"
#include "particles/particles.h"

using namespace vse;
using namespace vse::particles;

namespace
{
const f32 kNaN = Limits<f32>::QuietNaN();
const f32 kInf = Limits<f32>::Infinity();
}  // namespace

TEST_CASE("EmitterDesc: the default description is valid", "[particles][desc]")
{
    const EmitterDesc desc;
    CHECK(desc.Validate() == Status::Ok);
}

TEST_CASE("EmitterDesc: a NaN or an infinity in any number is refused", "[particles][desc]")
{
    EmitterDesc d;
    d.lifetime = {kNaN, 1.0f};
    CHECK(d.Validate() == Status::InvalidParam);
    d = EmitterDesc();
    d.lifetime = {1.0f, kInf};
    CHECK(d.Validate() == Status::InvalidParam);
    d = EmitterDesc();
    d.spawn.rate = kNaN;
    CHECK(d.Validate() == Status::InvalidParam);
    d = EmitterDesc();
    d.speed = {kNaN, kNaN};
    CHECK(d.Validate() == Status::InvalidParam);
    d = EmitterDesc();
    d.size = {0.1f, kInf};
    CHECK(d.Validate() == Status::InvalidParam);
    d = EmitterDesc();
    d.shape.radius = kNaN;
    CHECK(d.Validate() == Status::InvalidParam);
    d = EmitterDesc();
    d.shape.extent = Vec3(1.0f, kInf, 1.0f);
    CHECK(d.Validate() == Status::InvalidParam);
    d = EmitterDesc();
    d.colour_max.g = kNaN;
    CHECK(d.Validate() == Status::InvalidParam);
    d = EmitterDesc();
    d.spread = kNaN;
    CHECK(d.Validate() == Status::InvalidParam);
    d = EmitterDesc();
    d.inherit_velocity = kNaN;
    CHECK(d.Validate() == Status::InvalidParam);
}

TEST_CASE("EmitterDesc: lifetimes, counts and capacities outside their limits are refused", "[particles][desc]")
{
    EmitterDesc d;
    d.lifetime = {-1.0f, 1.0f};
    CHECK(d.Validate() == Status::InvalidParam);
    d.lifetime = {0.0f, 1.0f};  // a particle that lives no time
    CHECK(d.Validate() == Status::InvalidParam);
    d.lifetime = {2.0f, 1.0f};  // min above max
    CHECK(d.Validate() == Status::InvalidParam);
    d.lifetime = {1.0f, 1.0e9f};
    CHECK(d.Validate() == Status::InvalidParam);
    d = EmitterDesc();
    d.capacity = 0;
    CHECK(d.Validate() == Status::InvalidParam);
    d.capacity = kMaxEmitterParticles + 1;
    CHECK(d.Validate() == Status::InvalidParam);
    d.capacity = 0xFFFFFFFFu;
    CHECK(d.Validate() == Status::InvalidParam);
    d.capacity = kMaxEmitterParticles;
    CHECK(d.Validate() == Status::Ok);
    d = EmitterDesc();
    d.spawn.burst_count = 1;
    d.spawn.bursts[0].count = 4000000000u;  // four billion
    CHECK(d.Validate() == Status::InvalidParam);
    d.spawn.bursts[0].count = 10;
    CHECK(d.Validate() == Status::Ok);
    d.spawn.bursts[0].repeats = 5;  // repeats need an interval
    CHECK(d.Validate() == Status::InvalidParam);
    d.spawn.bursts[0].interval = 0.5f;
    CHECK(d.Validate() == Status::Ok);
    d.spawn.burst_count = kMaxBursts + 1;
    CHECK(d.Validate() == Status::InvalidParam);
    d = EmitterDesc();
    d.spawn.duration = 0.0f;
    CHECK(d.Validate() == Status::InvalidParam);
    d = EmitterDesc();
    d.spawn.rate = -1.0f;
    CHECK(d.Validate() == Status::InvalidParam);
    d.spawn.rate = 1.0e9f;
    CHECK(d.Validate() == Status::InvalidParam);
}

TEST_CASE("EmitterDesc: times too small to divide by are refused", "[particles][desc]")
{
    EmitterDesc d;
    d.lifetime = {1.0e-40f, 1.0e-40f};  // a denormal: the normalised age would be inf or NaN
    CHECK(d.Validate() == Status::InvalidParam);
    d.lifetime = {kMinSeconds, kMinSeconds};
    CHECK(d.Validate() == Status::Ok);
    d = EmitterDesc();
    d.spawn.duration = 1.0e-40f;
    CHECK(d.Validate() == Status::InvalidParam);
    d = EmitterDesc();
    d.spawn.burst_count = 1;
    d.spawn.bursts[0].count = 5;
    d.spawn.bursts[0].repeats = 2;
    d.spawn.bursts[0].interval = 1.0e-40f;
    CHECK(d.Validate() == Status::InvalidParam);
    d = EmitterDesc();
    d.angular_velocity = {-1.0e9f, 1.0e9f};
    CHECK(d.Validate() == Status::InvalidParam);
    d = EmitterDesc();
    d.colour_over_life.count = 1;
    d.colour_over_life.stops[0].colour.a = -1.0f;  // negative alpha through the gradient
    CHECK(d.Validate() == Status::InvalidParam);
}

TEST_CASE("EmitterDesc: an unknown shape or space and angles out of range are refused", "[particles][desc]")
{
    EmitterDesc d;
    d.shape.kind = static_cast<ShapeKind>(77);
    CHECK(d.Validate() == Status::InvalidParam);
    d = EmitterDesc();
    d.space = static_cast<SimulationSpace>(5);
    CHECK(d.Validate() == Status::InvalidParam);
    d = EmitterDesc();
    d.shape.angle = 3.0f;  // a cone wider than a hemisphere
    CHECK(d.Validate() == Status::InvalidParam);
    d = EmitterDesc();
    d.shape.arc = 0.0f;
    CHECK(d.Validate() == Status::InvalidParam);
    d = EmitterDesc();
    d.spread = 4.0f;
    CHECK(d.Validate() == Status::InvalidParam);
    d = EmitterDesc();
    d.size = {-0.1f, 0.1f};
    CHECK(d.Validate() == Status::InvalidParam);
    d = EmitterDesc();
    d.colour_min.r = -1.0f;
    CHECK(d.Validate() == Status::InvalidParam);
}

TEST_CASE("EmitterDesc: a curve or gradient that is hostile makes the description invalid", "[particles][desc]")
{
    EmitterDesc d;
    d.size_over_life = Curve::Linear(1.0f, 0.0f);
    CHECK(d.Validate() == Status::Ok);
    d.size_over_life.points[1].t = 0.0f;  // not increasing
    CHECK(d.Validate() == Status::InvalidParam);
    d = EmitterDesc();
    d.alpha_over_life.count = 1000000;  // a count from a damaged blob
    CHECK(d.Validate() == Status::InvalidParam);
    d = EmitterDesc();
    d.colour_over_life.count = 9;
    CHECK(d.Validate() == Status::InvalidParam);
    d = EmitterDesc();
    d.speed_over_life = Curve::Constant(kNaN);
    CHECK(d.Validate() == Status::InvalidParam);
}

TEST_CASE("Handles: a default handle is null, equal handles compare equal and a slot's generations differ",
          "[particles][types]")
{
    const ParticleHandle none;
    CHECK_FALSE(none.IsValid());
    ParticleHandle a;
    a.index = 4;
    a.generation = 1;
    ParticleHandle b = a;
    CHECK(a.IsValid());
    CHECK(a == b);
    b.generation = 2;  // the slot was reused
    CHECK(a != b);
    const EmitterId id;
    CHECK_FALSE(id.IsValid());
    EmitterId two;
    two.value = 2;
    CHECK(two.IsValid());
    CHECK(StringView(StatusName(Status::Budget)) == StringView("Budget"));
    CHECK(StringView(StatusName(static_cast<Status>(200))) == StringView("Unknown"));
    CHECK(Succeeded(Status::Ok));
    CHECK_FALSE(Succeeded(Status::Stale));
}
