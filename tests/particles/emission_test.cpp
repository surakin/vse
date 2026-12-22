// Emission on the CPU reference: the shapes, the spread, the mesh surface, the schedule, prewarm and the spaces.
#include <catch2/catch_test_macros.hpp>

#include "lang/limits.h"
#include "lang/scalar.h"
#include "particles/particles.h"

using namespace vse;
using namespace vse::particles;

namespace
{

constexpr u32 kSamples = 1000000;

EmitterDesc EmisShape(ShapeKind kind, bool surface_only = false)
{
    EmitterDesc d;
    d.shape.kind = kind;
    d.shape.surface_only = surface_only;
    d.shape.radius = 2.0f;
    d.shape.extent = Vec3(1.0f, 2.0f, 3.0f);
    d.seed = 99;
    return d;
}

f32 EmisLen(const Vec3& v)
{
    return Sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
}

CpuEmitterState EmisMake(const EmitterDesc& d)
{
    CpuEmitterState s;
    REQUIRE(CpuEmitterState::Create(d, &s) == Status::Ok);
    return s;
}

u64 EmisSpawned(const EmitterDesc& d, u32 steps, const StepParams& p = StepParams())
{
    CpuEmitterState s = EmisMake(d);
    for (u32 i = 0; i < steps; ++i)
    {
        StepEmitter(&s, d, p);
    }
    return s.stats.spawned;
}

}  // namespace

TEST_CASE("Emission: the sine table is within 2e-5 of libm and wraps", "[particles][emission]")
{
    f32 worst = 0.0f;
    for (u32 i = 0; i < 100000; ++i)
    {
        const f32 turn = static_cast<f32>(i) / 100000.0f;
        f32 s = 0.0f;
        f32 c = 0.0f;
        SinCosTurn(turn, &s, &c);
        worst = FMax(worst, Abs(s - Sin(turn * 6.2831853f)));
        worst = FMax(worst, Abs(c - Cos(turn * 6.2831853f)));
        CHECK(Abs(s * s + c * c - 1.0f) < 1e-3f);
    }
    CHECK(worst < 2.0e-5f);
    f32 s = 0.0f;
    f32 c = 0.0f;
    SinCosTurn(0.0f, &s, &c);
    CHECK(s == 0.0f);
    CHECK(c == 1.0f);
    SinCosTurn(0.25f, &s, &c);
    CHECK(s == 1.0f);
    CHECK(Abs(c) < 1e-6f);
    f32 s2 = 0.0f;
    f32 c2 = 0.0f;
    SinCosTurn(2.25f, &s2, &c2);  // whole turns are dropped
    CHECK(s2 == s);
    SinCosTurn(Limits<f32>::QuietNaN(), &s2, &c2);
    CHECK(s2 == 0.0f);
    SinCosTurn(-3.0f, &s2, &c2);
    CHECK(s2 == 0.0f);
    SinCosTurn(-0.25f, &s2, &c2);  // the other way round
    CHECK(s2 == -1.0f);
    SinCosTurn(-1.0e-9f, &s2, &c2);
    CHECK(Abs(s2) < 1e-6f);
    CHECK(c2 > 0.999f);
}

TEST_CASE("Emission: a point emits from the origin along +y", "[particles][emission]")
{
    const EmitterDesc d = EmisShape(ShapeKind::Point);
    for (u32 i = 0; i < 100; ++i)
    {
        const ShapeSample s = SampleShape(d, i, nullptr);
        CHECK(EmisLen(s.position) == 0.0f);
        CHECK(s.direction.y == 1.0f);
    }
}

TEST_CASE("Emission: a sphere fills its ball, with the right mean and radius law", "[particles][emission]")
{
    const EmitterDesc d = EmisShape(ShapeKind::Sphere);
    Vec3 mean(0.0f, 0.0f, 0.0f);
    u32 inner = 0;
    f32 worst_unit = 0.0f;
    for (u32 i = 0; i < kSamples; ++i)
    {
        const ShapeSample s = SampleShape(d, i, nullptr);
        const f32 r = EmisLen(s.position);
        REQUIRE(r <= 2.0f + 1e-4f);
        worst_unit = FMax(worst_unit, Abs(EmisLen(s.direction) - 1.0f));
        mean = mean + s.position;
        if (r < 1.0f)
        {
            ++inner;
        }
    }
    CHECK(worst_unit < 1e-3f);
    CHECK(EmisLen(mean * (1.0f / static_cast<f32>(kSamples))) < 0.01f);
    // Half the radius holds an eighth of the volume.
    CHECK(Abs(static_cast<f32>(inner) / static_cast<f32>(kSamples) - 0.125f) < 0.003f);
}

TEST_CASE("Emission: the surface of a sphere and a hemisphere", "[particles][emission]")
{
    EmitterDesc d = EmisShape(ShapeKind::Sphere, true);
    EmitterDesc h = EmisShape(ShapeKind::Hemisphere, true);
    f32 sum_y = 0.0f;
    for (u32 i = 0; i < 200000; ++i)
    {
        const ShapeSample s = SampleShape(d, i, nullptr);
        REQUIRE(Abs(EmisLen(s.position) - 2.0f) < 1e-3f);
        const ShapeSample t = SampleShape(h, i, nullptr);
        REQUIRE(Abs(EmisLen(t.position) - 2.0f) < 1e-3f);
        REQUIRE(t.position.y >= 0.0f);
        sum_y += t.direction.y;
    }
    CHECK(Abs(sum_y / 200000.0f - 0.5f) < 0.01f);  // the mean height of a hemisphere's surface is half the radius
}

TEST_CASE("Emission: a box fills its volume and its surface follows the faces' areas", "[particles][emission]")
{
    const EmitterDesc d = EmisShape(ShapeKind::Box);
    const EmitterDesc f = EmisShape(ShapeKind::Box, true);
    u32 face[3] = {0, 0, 0};
    for (u32 i = 0; i < kSamples; ++i)
    {
        const ShapeSample s = SampleShape(d, i, nullptr);
        REQUIRE(Abs(s.position.x) <= 1.0f);
        REQUIRE(Abs(s.position.y) <= 2.0f);
        REQUIRE(Abs(s.position.z) <= 3.0f);
        const ShapeSample t = SampleShape(f, i, nullptr);
        const bool x = Abs(Abs(t.position.x) - 1.0f) < 1e-6f;
        const bool y = Abs(Abs(t.position.y) - 2.0f) < 1e-6f;
        const bool z = Abs(Abs(t.position.z) - 3.0f) < 1e-6f;
        REQUIRE((x || y || z));
        REQUIRE(Abs(t.position.x) <= 1.0f);
        REQUIRE(Abs(t.position.y) <= 2.0f);
        REQUIRE(Abs(t.position.z) <= 3.0f);
        face[x ? 0 : (y ? 1 : 2)]++;
    }
    // Areas 4*(ey*ez, ex*ez, ex*ey) = 6 : 3 : 2 of 11.
    CHECK(Abs(static_cast<f32>(face[0]) / kSamples - 6.0f / 11.0f) < 0.004f);
    CHECK(Abs(static_cast<f32>(face[1]) / kSamples - 3.0f / 11.0f) < 0.004f);
    CHECK(Abs(static_cast<f32>(face[2]) / kSamples - 2.0f / 11.0f) < 0.004f);
}

TEST_CASE("Emission: a disc lies in its plane, inside its radius and its arc", "[particles][emission]")
{
    EmitterDesc d = EmisShape(ShapeKind::Disc);
    d.shape.arc = 3.1415927f;  // half a disc: z >= 0
    f32 sum_r2 = 0.0f;
    for (u32 i = 0; i < kSamples; ++i)
    {
        const ShapeSample s = SampleShape(d, i, nullptr);
        REQUIRE(s.position.y == 0.0f);
        REQUIRE(s.position.z >= -1e-4f);
        const f32 r = EmisLen(s.position);
        REQUIRE(r <= 2.0f + 1e-4f);
        sum_r2 += r * r;
    }
    CHECK(Abs(sum_r2 / static_cast<f32>(kSamples) - 2.0f) < 0.02f);  // R^2 / 2
    d.shape.surface_only = true;
    for (u32 i = 0; i < 1000; ++i)
    {
        CHECK(Abs(EmisLen(SampleShape(d, i, nullptr).position) - 2.0f) < 1e-4f);
    }
}

TEST_CASE("Emission: a cone's directions stay within its angle and the points lie on its rays", "[particles][emission]")
{
    EmitterDesc d = EmisShape(ShapeKind::Cone);
    d.shape.angle = 0.5f;
    const f32 limit = Cos(0.5f) - 1e-3f;
    f32 sum_cos = 0.0f;
    for (u32 i = 0; i < kSamples; ++i)
    {
        const ShapeSample s = SampleShape(d, i, nullptr);
        REQUIRE(s.direction.y >= limit);
        REQUIRE(EmisLen(s.position) <= 2.0f + 1e-4f);
        sum_cos += s.direction.y;
        // The point is along the direction.
        const f32 along = EmisLen(s.position);
        REQUIRE(Abs(s.position.x - s.direction.x * along) < 1e-3f);
    }
    CHECK(Abs(sum_cos / static_cast<f32>(kSamples) - (1.0f + Cos(0.5f)) * 0.5f) < 0.002f);
}

TEST_CASE("Emission: an edge lies on the x axis", "[particles][emission]")
{
    EmitterDesc d = EmisShape(ShapeKind::Edge);
    f32 low = 1.0f;
    f32 high = -1.0f;
    for (u32 i = 0; i < 10000; ++i)
    {
        const ShapeSample s = SampleShape(d, i, nullptr);
        REQUIRE(s.position.y == 0.0f);
        REQUIRE(s.position.z == 0.0f);
        low = FMin(low, s.position.x);
        high = FMax(high, s.position.x);
    }
    CHECK(low < -0.99f);
    CHECK(high > 0.99f);
}

TEST_CASE("Emission: the spread deviates the direction uniformly within its angle", "[particles][emission]")
{
    EmitterDesc d = EmisShape(ShapeKind::Point);
    d.spread = 0.8f;
    f32 sum_cos = 0.0f;
    f32 worst_unit = 0.0f;
    for (u32 i = 0; i < kSamples; ++i)
    {
        const ShapeSample s = SampleShape(d, i, nullptr);
        REQUIRE(s.direction.y >= Cos(0.8f) - 1e-3f);
        worst_unit = FMax(worst_unit, Abs(EmisLen(s.direction) - 1.0f));
        sum_cos += s.direction.y;
    }
    CHECK(worst_unit < 1e-3f);
    CHECK(Abs(sum_cos / static_cast<f32>(kSamples) - (1.0f + Cos(0.8f)) * 0.5f) < 0.002f);
    // Straight down (the pole) still gets a direction: the basis does not degenerate.
    d.shape.kind = ShapeKind::Surface;
    const f32 pos[9] = {0, 0, 0, 1, 0, 0, 0, 0, 1};
    const u32 down[3] = {0, 1, 2};  // winding that faces -y
    SurfaceSampler s;
    REQUIRE(SurfaceSampler::Build(pos, 9, down, 3, &s) == Status::Ok);
    for (u32 i = 0; i < 1000; ++i)
    {
        const ShapeSample t = SampleShape(d, i, &s);
        REQUIRE(Abs(EmisLen(t.direction) - 1.0f) < 1e-3f);
        REQUIRE(t.direction.y <= -Cos(0.8f) + 1e-3f);
    }
}

TEST_CASE("Emission: a mesh surface is sampled by area", "[particles][emission][surface]")
{
    // A strip in the xz plane: a triangle of area 0.5 and one of area 1.5, and a third with no area.
    const f32 pos[] = {0, 0, 0, 1, 0, 0, 0, 0, 1,   // area 0.5, normal +y... order below
                       0, 0, 0, 3, 0, 0, 0, 0, 1,   // area 1.5
                       5, 0, 0, 5, 0, 0, 5, 0, 0};  // none
    const u32 idx[] = {0, 2, 1, 3, 4, 5, 6, 7, 8};
    SurfaceSampler s;
    REQUIRE(SurfaceSampler::Build(pos, 27, idx, 9, &s) == Status::Ok);
    CHECK(s.TriangleCount() == 3);
    for (u32 i = 0; i < 400000; ++i)
    {
        Vec3 p;
        Vec3 n;
        s.Sample(Random::Unit(1, i, 0), Random::Unit(1, i, 1), Random::Unit(1, i, 2), &p, &n);
        REQUIRE(p.y == 0.0f);
        REQUIRE(Abs(n.y) > 0.999f);
        REQUIRE(p.x >= -1e-6f);
        REQUIRE(p.z >= -1e-6f);
        REQUIRE(p.x < 4.9f);  // the triangle with no area is never picked
    }
    // The first triangle's winding faces one way and the second's the other, so the normal tells them apart.
    u32 up = 0;
    for (u32 i = 0; i < 400000; ++i)
    {
        Vec3 p;
        Vec3 n;
        s.Sample(Random::Unit(1, i, 0), Random::Unit(1, i, 1), Random::Unit(1, i, 2), &p, &n);
        up += n.y > 0.0f ? 1 : 0;
    }
    const f32 first = static_cast<f32>(up) / 400000.0f;
    const f32 second = 1.0f - first;
    CHECK(Abs(first - 0.25f) < 0.01f);  // areas 0.5 : 1.5
    CHECK(Abs(second - 0.75f) < 0.01f);
    // An emitter without a table emits from the origin.
    EmitterDesc d = EmisShape(ShapeKind::Surface);
    CHECK(EmisLen(SampleShape(d, 3, nullptr).position) == 0.0f);
}

TEST_CASE("Emission: a surface table refuses bad meshes", "[particles][emission][surface]")
{
    const f32 pos[9] = {0, 0, 0, 1, 0, 0, 0, 0, 1};
    const u32 ok[3] = {0, 1, 2};
    const u32 out_of_range[3] = {0, 1, 3};
    const u32 flat[3] = {0, 0, 0};
    SurfaceSampler s;
    CHECK(SurfaceSampler::Build(pos, 9, ok, 3, &s) == Status::Ok);
    CHECK(SurfaceSampler::Build(pos, 9, out_of_range, 3, &s) == Status::InvalidParam);
    CHECK(s.Empty());
    CHECK(SurfaceSampler::Build(pos, 9, flat, 3, &s) == Status::InvalidParam);
    CHECK(SurfaceSampler::Build(pos, 9, ok, 2, &s) == Status::InvalidParam);
    CHECK(SurfaceSampler::Build(pos, 8, ok, 3, &s) == Status::InvalidParam);
    CHECK(SurfaceSampler::Build(pos, 0, ok, 3, &s) == Status::InvalidParam);
    CHECK(SurfaceSampler::Build(nullptr, 9, ok, 3, &s) == Status::InvalidParam);
    f32 bad[9] = {0, 0, 0, 1, 0, 0, 0, 0, 1};
    bad[4] = Limits<f32>::QuietNaN();
    CHECK(SurfaceSampler::Build(bad, 9, ok, 3, &s) == Status::InvalidParam);
    bad[4] = 1.0e30f;
    CHECK(SurfaceSampler::Build(bad, 9, ok, 3, &s) == Status::InvalidParam);
}

TEST_CASE("Emission: bursts fire in one step, repeat, and loop at the period", "[particles][emission][schedule]")
{
    EmitterDesc d;
    d.capacity = 10000;
    d.lifetime = {100.0f, 100.0f};
    d.spawn.rate = 0.0f;
    d.spawn.duration = 2.0f;
    d.spawn.burst_count = 2;
    d.spawn.bursts[0] = {0.5f, 10, 0.0f, 0};  // once, at 0.5 s
    d.spawn.bursts[1] = {1.0f, 3, 0.25f, 2};  // at 1.0, 1.25, 1.5 s
    StepParams p;
    CpuEmitterState s = EmisMake(d);
    u64 per_step[240] = {};
    for (u32 i = 0; i < 240; ++i)
    {
        const u64 before = s.stats.spawned;
        StepEmitter(&s, d, p);
        per_step[i] = s.stats.spawned - before;
    }
    // A step n spawns at the end of step n: step 30 is 0.5 s, 60 is 1.0, 75 is 1.25, 90 is 1.5; the loop is 120 steps.
    for (u32 loop = 0; loop < 2; ++loop)
    {
        const u32 base = loop * 120;
        CHECK(per_step[base + 30] == 10);
        CHECK(per_step[base + 60] == 3);
        CHECK(per_step[base + 75] == 3);
        CHECK(per_step[base + 90] == 3);
    }
    CHECK(s.stats.spawned == 2 * (10 + 9));
    // A burst of the first step's own time fires at step 0.
    d.spawn.burst_count = 1;
    d.spawn.bursts[0] = {0.0f, 7, 0.0f, 0};
    CHECK(EmisSpawned(d, 1) == 7);
}

TEST_CASE("Emission: a delay holds the start and a non-looping emitter stops after its duration",
          "[particles][emission][schedule]")
{
    EmitterDesc d;
    d.capacity = 10000;
    d.lifetime = {100.0f, 100.0f};
    d.spawn.rate = 60.0f;  // one per step
    d.spawn.looping = false;
    d.spawn.duration = 1.0f;
    d.spawn.start_delay = 0.5f;
    CHECK(EmisSpawned(d, 30) == 0);  // the delay is 30 steps
    CHECK(EmisSpawned(d, 31) == 1);
    CHECK(EmisSpawned(d, 30 + 60) == 60);
    CHECK(EmisSpawned(d, 600) == 60);  // and then nothing
    d.spawn.looping = true;
    CHECK(EmisSpawned(d, 30 + 120) == 120);
}

TEST_CASE("Emission: the number spawned over 10 s is the integral of the rate to within one",
          "[particles][emission][schedule]")
{
    EmitterDesc d;
    d.capacity = 100000;
    d.lifetime = {100.0f, 100.0f};
    d.spawn.duration = 3.0f;
    for (f32 rate : {0.3f, 7.0f, 33.3f, 1000.0f})
    {
        d.spawn.rate = rate;
        const f32 expected = rate * 10.0f;
        const f32 got = static_cast<f32>(EmisSpawned(d, 600));
        CHECK(Abs(got - expected) <= 1.0f);
    }
}

TEST_CASE("Emission: prewarm equals running the steps and skips the delay", "[particles][emission][prewarm]")
{
    EmitterDesc d;
    d.capacity = 5000;
    d.seed = 5;
    d.lifetime = {1.0f, 2.0f};
    d.spawn.rate = 300.0f;
    d.spawn.prewarm = true;
    d.spawn.start_delay = 4.0f;
    d.speed = {1.0f, 2.0f};
    StepParams p;
    CpuEmitterState warm = EmisMake(d);
    const u32 steps = PrewarmEmitter(&warm, d, p, 600);
    CHECK(steps == 121);  // the longest lifetime (2 s) plus one step
    CHECK(warm.step == 121);
    // By hand: the same description without the delay and without prewarm, run the same number of steps.
    EmitterDesc plain = d;
    plain.spawn.prewarm = false;
    plain.spawn.start_delay = 0.0f;
    CpuEmitterState manual = EmisMake(plain);
    for (u32 i = 0; i < 121; ++i)
    {
        StepEmitter(&manual, plain, p);
    }
    CHECK(StateHash(warm) == StateHash(manual));
    CHECK(warm.buffer.count > 100);
    // A frame afterwards continues from the clock: exactly one more step per 1/60 s.
    CHECK(AdvanceEmitter(&warm, d, p, 16666667ull) == 1);
    CHECK(warm.step == 122);
    // The bound caps the replay; without prewarm nothing runs.
    CpuEmitterState bounded = EmisMake(d);
    CHECK(PrewarmEmitter(&bounded, d, p, 10) == 10);
    EmitterDesc cold = d;
    cold.spawn.prewarm = false;
    CpuEmitterState none = EmisMake(cold);
    CHECK(PrewarmEmitter(&none, cold, p, 600) == 0);
    CHECK(none.step == 0);
}

TEST_CASE("Emission: a world particle is born at the emitter and inherits its velocity, a local one does not",
          "[particles][emission][space]")
{
    EmitterDesc d;
    d.capacity = 10;
    d.lifetime = {10.0f, 10.0f};
    d.spawn.rate = 60.0f;
    d.speed = {0.0f, 0.0f};
    d.inherit_velocity = 0.5f;
    StepParams p;
    p.emitter_position = Vec3(10.0f, 20.0f, 30.0f);
    p.emitter_velocity = Vec3(4.0f, 0.0f, -2.0f);
    CpuEmitterState w = EmisMake(d);
    StepEmitter(&w, d, p);
    const u32 s0 = w.buffer.Slot(0);
    CHECK(w.buffer.position_x[s0] == 10.0f);
    CHECK(w.buffer.position_y[s0] == 20.0f);
    CHECK(w.buffer.position_z[s0] == 30.0f);
    CHECK(w.buffer.velocity_x[s0] == 2.0f);
    CHECK(w.buffer.velocity_z[s0] == -1.0f);
    d.space = SimulationSpace::Local;
    CpuEmitterState l = EmisMake(d);
    StepEmitter(&l, d, p);
    CHECK(l.buffer.position_x[l.buffer.Slot(0)] == 0.0f);
    CHECK(l.buffer.velocity_x[l.buffer.Slot(0)] == 0.0f);
}

TEST_CASE("Emission: the pinned hash of a scene with a cone, a spread, bursts and a mesh",
          "[particles][emission][determinism]")
{
    EmitterDesc d = EmisShape(ShapeKind::Cone);
    d.capacity = 2000;
    d.lifetime = {0.5f, 2.0f};
    d.spawn.rate = 100.0f;
    d.spawn.burst_count = 1;
    d.spawn.bursts[0] = {1.0f, 50, 1.0f, 3};
    d.spawn.duration = 3.0f;
    d.speed = {1.0f, 3.0f};
    d.spread = 0.3f;
    StepParams p;
    p.gravity = Vec3(0.0f, -9.8f, 0.0f);
    CpuEmitterState s = EmisMake(d);
    for (u32 i = 0; i < 400; ++i)
    {
        StepEmitter(&s, d, p);
    }
    CHECK(StateHash(s) == 0xba7643eb1ceb5a8eull);
    CpuEmitterState t = EmisMake(d);
    for (u32 i = 0; i < 400; ++i)
    {
        StepEmitter(&t, d, p);
    }
    CHECK(StateHash(t) == StateHash(s));
}

TEST_CASE("Emission: the pinned hash of a loop with prewarm", "[particles][emission][determinism]")
{
    EmitterDesc d = EmisShape(ShapeKind::Sphere);
    d.capacity = 3000;
    d.lifetime = {1.0f, 1.5f};
    d.spawn.rate = 400.0f;
    d.spawn.duration = 2.0f;
    d.spawn.prewarm = true;
    d.spawn.burst_count = 1;
    d.spawn.bursts[0] = {0.5f, 20, 0.0f, 0};
    d.speed = {0.5f, 1.0f};
    StepParams p;
    CpuEmitterState s = EmisMake(d);
    PrewarmEmitter(&s, d, p, 600);
    for (u32 i = 0; i < 200; ++i)
    {
        StepEmitter(&s, d, p);
    }
    CHECK(StateHash(s) == 0xbbee17661ad3f7b2ull);
}

TEST_CASE("Emission: a burst time at or past the duration is refused, and one that rounds to the end still fires",
          "[particles][emission][schedule]")
{
    EmitterDesc d;
    d.capacity = 100;
    d.lifetime = {100.0f, 100.0f};
    d.spawn.rate = 0.0f;
    d.spawn.duration = 2.0f;
    d.spawn.burst_count = 1;
    d.spawn.bursts[0] = {2.5f, 50, 0.0f, 0};
    CHECK(d.Validate() == Status::InvalidParam);
    d.spawn.bursts[0].time = 2.0f;
    CHECK(d.Validate() == Status::InvalidParam);
    d.spawn.bursts[0].time = 1.999f;  // 119.94 steps: rounds to the loop's 120th step, which does not exist
    REQUIRE(d.Validate() == Status::Ok);
    CHECK(EmisSpawned(d, 120) == 50);
    CHECK(EmisSpawned(d, 240) == 100);
}

TEST_CASE("Emission: a prewarm with no steps allowed leaves the delay alone", "[particles][emission][prewarm]")
{
    EmitterDesc d;
    d.spawn.prewarm = true;
    d.spawn.start_delay = 1.0f;
    StepParams p;
    CpuEmitterState s = EmisMake(d);
    CHECK(PrewarmEmitter(&s, d, p, 0) == 0);
    CHECK(!s.delay_skipped);
}
