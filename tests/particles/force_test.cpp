// The forces, the noise field and the curves over life on the CPU reference.
#include <catch2/catch_test_macros.hpp>

#include "lang/limits.h"
#include "lang/scalar.h"
#include "log/output.h"
#include "os/os.h"
#include "particles/particles.h"

using namespace vse;
using namespace vse::particles;

namespace
{

// One particle at a place with a velocity; the ring holds only it, born by hand so a force acts alone.
struct ForceRig
{
    EmitterDesc desc;
    CpuEmitterState state;
    StepParams params;

    ForceRig()
    {
        desc.capacity = 4;
        desc.lifetime = {1000.0f, 1000.0f};
        desc.spawn.rate = 0.0f;
        params.steps_per_second = 64;
        REQUIRE(CpuEmitterState::Create(desc, &state) == Status::Ok);
        ParticleBuffer& b = state.buffer;
        b.count = 1;
        b.lifetime[0] = 1000.0f;
        b.inv_lifetime[0] = 0.001f;
    }
    void Put(Vec3 p, Vec3 v)
    {
        ParticleBuffer& b = state.buffer;
        b.position_x[0] = p.x;
        b.position_y[0] = p.y;
        b.position_z[0] = p.z;
        b.velocity_x[0] = v.x;
        b.velocity_y[0] = v.y;
        b.velocity_z[0] = v.z;
    }
    void Run(u32 steps)
    {
        for (u32 i = 0; i < steps; ++i)
        {
            StepEmitter(&state, desc, params);
        }
    }
    Vec3 Pos() const
    {
        return Vec3(state.buffer.position_x[0], state.buffer.position_y[0], state.buffer.position_z[0]);
    }
    Vec3 Vel() const
    {
        return Vec3(state.buffer.velocity_x[0], state.buffer.velocity_y[0], state.buffer.velocity_z[0]);
    }
    void Add(const ForceDesc& f) { desc.forces[desc.force_count++] = f; }
};

f32 ForceLen(Vec3 v)
{
    return Sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
}

ForceDesc Force(ForceKind kind)
{
    ForceDesc f;
    f.kind = kind;
    return f;
}

}  // namespace

TEST_CASE("Force: gravity follows the closed form of the semi-implicit step", "[particles][force]")
{
    ForceRig r;
    ForceDesc g = Force(ForceKind::Gravity);
    g.vector = Vec3(0.0f, -8.0f, 0.0f);
    g.strength = 0.5f;  // a scale: the acceleration is -4
    r.Add(g);
    r.Put(Vec3(0, 0, 0), Vec3(1.0f, 2.0f, 0.0f));
    r.Run(64);  // one second at dt 1/64
    const f32 dt = 1.0f / 64.0f;
    CHECK(r.Vel().y == 2.0f - 4.0f * 1.0f);
    CHECK(r.Pos().x == 1.0f);
    CHECK(r.Pos().y == 2.0f * 1.0f - 4.0f * dt * dt * 64.0f * 65.0f * 0.5f);
}

TEST_CASE("Force: linear drag decays the velocity geometrically and never reverses it", "[particles][force]")
{
    ForceRig r;
    ForceDesc d = Force(ForceKind::Drag);
    d.strength = 1.0f;
    r.Add(d);
    r.Put(Vec3(0, 0, 0), Vec3(10.0f, 0.0f, 0.0f));
    r.Run(64);
    // (1 - dt)^64 is about e^-1 (a little above, the step being explicit).
    const f32 expected = 10.0f * Pow(1.0f - 1.0f / 64.0f, 64.0f);
    CHECK(Abs(r.Vel().x - expected) < 1e-4f);
    // A huge coefficient stops the particle in one step and leaves it there.
    ForceRig h;
    ForceDesc big = Force(ForceKind::Drag);
    big.strength = 1.0e6f;
    big.quadratic = 1.0e6f;
    h.Add(big);
    h.Put(Vec3(0, 0, 0), Vec3(5.0f, -3.0f, 2.0f));
    h.Run(1);
    CHECK(h.Vel().x == 0.0f);
    CHECK(h.Vel().y == 0.0f);
    CHECK(h.Vel().z == 0.0f);
    h.Run(10);
    CHECK(ForceLen(h.Vel()) == 0.0f);
}

TEST_CASE("Force: quadratic drag lowers the speed faster at high speed, and energy only falls", "[particles][force]")
{
    ForceRig r;
    ForceDesc d = Force(ForceKind::Drag);
    d.strength = 0.0f;
    d.quadratic = 0.5f;
    r.Add(d);
    r.Put(Vec3(0, 0, 0), Vec3(20.0f, 0.0f, 0.0f));
    f32 last = 20.0f;
    f32 first_drop = 0.0f;
    f32 last_drop = 0.0f;
    for (u32 i = 0; i < 640; ++i)
    {
        r.Run(1);
        const f32 now = r.Vel().x;
        REQUIRE(now <= last);
        REQUIRE(now > 0.0f);
        if (i == 0)
        {
            first_drop = last - now;
        }
        last_drop = last - now;
        last = now;
    }
    CHECK(first_drop > 100.0f * last_drop);
}

TEST_CASE("Force: wind pulls the velocity towards the air's, and a gust varies it", "[particles][force]")
{
    ForceRig r;
    ForceDesc w = Force(ForceKind::Wind);
    w.vector = Vec3(6.0f, 0.0f, 0.0f);
    w.strength = 4.0f;
    r.Add(w);
    r.Put(Vec3(0, 0, 0), Vec3(0.0f, 0.0f, 0.0f));
    r.Run(640);
    CHECK(Abs(r.Vel().x - 6.0f) < 1e-3f);
    // Gusting: the air's speed swings by the fraction in `rate` at `frequency` Hz, so over a period the particle's
    // speed takes values on both sides of the mean.
    ForceRig g;
    ForceDesc gw = w;
    gw.rate = 0.5f;
    gw.frequency = 1.0f;
    g.Add(gw);
    g.Put(Vec3(0, 0, 0), Vec3(6.0f, 0.0f, 0.0f));
    f32 low = 100.0f;
    f32 high = -100.0f;
    for (u32 i = 0; i < 128; ++i)
    {
        g.Run(1);
        low = FMin(low, g.Vel().x);
        high = FMax(high, g.Vel().x);
    }
    CHECK(low < 5.0f);
    CHECK(high > 7.5f);
    CHECK(high < 9.1f);
}

TEST_CASE("Force: an attractor pulls towards its point and a radial force pushes away to its radius",
          "[particles][force]")
{
    ForceRig a;
    ForceDesc at = Force(ForceKind::Attractor);
    at.origin = Vec3(10.0f, 0.0f, 0.0f);
    at.strength = 5.0f;
    at.radius = 2.0f;
    a.Add(at);
    a.Put(Vec3(0, 0, 0), Vec3(0, 0, 0));
    a.Run(8);
    CHECK(a.Vel().x > 0.0f);
    CHECK(Abs(a.Vel().y) == 0.0f);
    // Far outside the radius the pull is small: 5 * 4/(4+100) / ... compare with a point inside.
    ForceRig near_rig;
    near_rig.Add(at);
    near_rig.Put(Vec3(9.0f, 0, 0), Vec3(0, 0, 0));
    near_rig.Run(1);
    ForceRig far_rig;
    far_rig.Add(at);
    far_rig.Put(Vec3(-20.0f, 0, 0), Vec3(0, 0, 0));
    far_rig.Run(1);
    CHECK(near_rig.Vel().x > 10.0f * far_rig.Vel().x);
    // At the attractor itself nothing blows up.
    ForceRig on;
    on.Add(at);
    on.Put(Vec3(10.0f, 0, 0), Vec3(0, 0, 0));
    on.Run(4);
    CHECK(ForceLen(on.Vel()) < 1.0f);

    ForceRig rad;
    ForceDesc rf = Force(ForceKind::Radial);
    rf.origin = Vec3(0, 0, 0);
    rf.strength = 8.0f;
    rf.radius = 3.0f;
    rad.Add(rf);
    rad.Put(Vec3(1.5f, 0, 0), Vec3(0, 0, 0));
    rad.Run(1);
    CHECK(Abs(rad.Vel().x - 8.0f * 0.5f / 64.0f) < 1e-4f);  // half the strength at half the radius
    ForceRig out;
    out.Add(rf);
    out.Put(Vec3(3.5f, 0, 0), Vec3(0, 0, 0));
    out.Run(1);
    CHECK(out.Vel().x == 0.0f);
}

TEST_CASE("Force: a vortex turns the particle about its axis and its radius stays within a bound", "[particles][force]")
{
    ForceRig r;
    ForceDesc v = Force(ForceKind::Vortex);
    v.vector = Vec3(0.0f, 1.0f, 0.0f);
    v.origin = Vec3(0, 0, 0);
    v.strength = 3.0f;
    v.radius = 10000.0f;
    v.rate = 8.0f;
    r.Add(v);
    r.Put(Vec3(2.0f, 0.0f, 0.0f), Vec3(0.0f, 0.0f, 0.0f));
    const f32 r0 = 2.0f;
    f32 worst = 0.0f;
    f32 turned = 0.0f;
    for (u32 i = 0; i < 640; ++i)
    {
        r.Run(1);
        const Vec3 p = r.Pos();
        const f32 radius = Sqrt(p.x * p.x + p.z * p.z);
        const f32 t = static_cast<f32>(i + 1) / 64.0f;
        // The velocity across the axis stays within the swirl speed, so the radius grows no faster than that.
        worst = FMax(worst, radius - (r0 + 3.0f * t));
        REQUIRE(p.y == 0.0f);
        turned = p.z;
    }
    CHECK(worst < 1e-3f);
    CHECK(turned != 0.0f);  // it went round the axis
    // The velocity settled at the swirl speed, tangential.
    CHECK(Abs(ForceLen(r.Vel()) - 3.0f) < 0.05f);
}

TEST_CASE("Force: forces apply in the order listed", "[particles][force]")
{
    ForceRig a;
    ForceDesc g = Force(ForceKind::Gravity);
    g.vector = Vec3(0.0f, 0.0f, 0.0f);
    ForceDesc w = Force(ForceKind::Wind);
    w.vector = Vec3(10.0f, 0.0f, 0.0f);
    w.strength = 32.0f;
    ForceDesc d = Force(ForceKind::Drag);
    d.strength = 16.0f;
    a.Add(w);
    a.Add(d);
    ForceRig b;
    b.Add(d);
    b.Add(w);
    a.Put(Vec3(0, 0, 0), Vec3(0, 0, 0));
    b.Put(Vec3(0, 0, 0), Vec3(0, 0, 0));
    a.Run(1);
    b.Run(1);
    CHECK(a.Vel().x != b.Vel().x);
}

TEST_CASE("Noise: value noise is bounded, continuous, seeded and varies", "[particles][force][noise]")
{
    f32 lo = 1.0f;
    f32 hi = -1.0f;
    f32 worst_step = 0.0f;
    f32 prev = ValueNoise(5, 0, 0.0f, 0.3f, 0.7f);
    for (u32 i = 1; i < 20000; ++i)
    {
        const f32 x = static_cast<f32>(i) * 0.01f;
        const f32 n = ValueNoise(5, 0, x, 0.3f, 0.7f);
        lo = FMin(lo, n);
        hi = FMax(hi, n);
        worst_step = FMax(worst_step, Abs(n - prev));
        prev = n;
    }
    CHECK(lo >= -1.0f);
    CHECK(hi <= 1.0f);
    CHECK(lo < -0.5f);
    CHECK(hi > 0.5f);
    CHECK(worst_step < 0.05f);  // a step of 0.01 changes it by little
    // Another seed or field gives another field; the same inputs the same number.
    CHECK(ValueNoise(5, 0, 1.3f, 2.1f, 3.9f) == ValueNoise(5, 0, 1.3f, 2.1f, 3.9f));
    CHECK(ValueNoise(5, 0, 1.3f, 2.1f, 3.9f) != ValueNoise(6, 0, 1.3f, 2.1f, 3.9f));
    CHECK(ValueNoise(5, 0, 1.3f, 2.1f, 3.9f) != ValueNoise(5, 1, 1.3f, 2.1f, 3.9f));
    // Hostile coordinates give a number, not undefined behaviour.
    CHECK(Abs(ValueNoise(1, 0, 1.0e30f, -1.0e30f, Limits<f32>::QuietNaN())) <= 1.0f);
    // At a lattice point the value is the lattice's own.
    CHECK(Abs(ValueNoise(5, 0, 3.0f, 4.0f, 5.0f)) <= 1.0f);
}

TEST_CASE("Noise: the curl is nearly divergence-free and bounded", "[particles][force][noise]")
{
    f32 largest = 0.0f;
    f32 worst_div = 0.0f;
    const f32 h = 0.05f;
    for (u32 i = 0; i < 20000; ++i)
    {
        const f32 x = Random::Unit(3, i, 0) * 20.0f - 10.0f;
        const f32 y = Random::Unit(3, i, 1) * 20.0f - 10.0f;
        const f32 z = Random::Unit(3, i, 2) * 20.0f - 10.0f;
        const Vec3 c = CurlNoise(9, x, y, z);
        largest = FMax(largest, FMax(Abs(c.x), FMax(Abs(c.y), Abs(c.z))));
        const f32 div = (CurlNoise(9, x + h, y, z).x - CurlNoise(9, x - h, y, z).x + CurlNoise(9, x, y + h, z).y -
                         CurlNoise(9, x, y - h, z).y + CurlNoise(9, x, y, z + h).z - CurlNoise(9, x, y, z - h).z) /
                        (2.0f * h);
        worst_div = FMax(worst_div, Abs(div));
    }
    CHECK(largest <= 6.0f);
    CHECK(largest > 1.0f);
    // The potential's second differences cancel; what is left is the finite-difference error of the value noise's
    // kinks (its derivative is continuous but not smooth), small against the field's own size of a few units.
    CHECK(worst_div < 30.0f);
}

TEST_CASE("Noise: the noise force moves particles, scrolls with time and repeats exactly", "[particles][force][noise]")
{
    auto run = [](f32 scroll)
    {
        ForceRig r;
        ForceDesc n = Force(ForceKind::Noise);
        n.strength = 5.0f;
        n.frequency = 0.7f;
        n.vector = Vec3(0.0f, scroll, 0.0f);
        r.desc.seed = 77;
        r.Add(n);
        r.Put(Vec3(1.0f, 2.0f, 3.0f), Vec3(0, 0, 0));
        r.Run(128);
        return r.Pos();
    };
    const Vec3 a = run(0.0f);
    const Vec3 b = run(0.0f);
    const Vec3 c = run(3.0f);
    CHECK(a.x == b.x);
    CHECK(a.y == b.y);
    CHECK(a.z == b.z);
    CHECK(ForceLen(a - Vec3(1.0f, 2.0f, 3.0f)) > 0.01f);
    CHECK(ForceLen(a - c) > 0.001f);
}

TEST_CASE("Curves: the rotation curve scales the spin and the height curve the aspect", "[particles][force][curves]")
{
    ForceRig r;
    r.desc.rotation_over_life = Curve::Constant(0.5f);
    r.desc.size_y_over_life = Curve::Constant(3.0f);
    r.desc.size_over_life = Curve::Constant(2.0f);
    r.state.buffer.angular_velocity[0] = 4.0f;
    r.state.buffer.size[0] = 1.0f;
    r.state.buffer.colour_a[0] = 1.0f;
    r.Put(Vec3(0, 0, 0), Vec3(0, 0, 0));
    r.Run(64);
    CHECK(r.state.buffer.rotation[0] == 2.0f);  // 4 rad/s * 0.5 for a second
    const ParticleLook look = EvaluateLook(r.desc, r.state.buffer, 0);
    CHECK(look.size == 2.0f);
    CHECK(look.size_y == 6.0f);
}

TEST_CASE("Force: a world-space force's centre moves with the emitter, a local one's does not", "[particles][force]")
{
    ForceDesc at = Force(ForceKind::Attractor);
    at.origin = Vec3(0.0f, 2.0f, 0.0f);
    at.strength = 5.0f;
    at.radius = 2.0f;
    ForceRig world;
    world.Add(at);
    world.params.emitter_position = Vec3(100.0f, 0.0f, 50.0f);
    world.Put(Vec3(100.0f, 0.0f, 50.0f), Vec3(0, 0, 0));
    world.Run(4);
    CHECK(world.Vel().y > 0.0f);  // pulled up towards 2 m above the emitter, not towards the world's origin
    CHECK(Abs(world.Vel().x) < 1e-5f);
    CHECK(Abs(world.Vel().z) < 1e-5f);
    ForceRig local;
    local.desc.space = SimulationSpace::Local;
    local.Add(at);
    local.params.emitter_position = Vec3(100.0f, 0.0f, 50.0f);
    local.Put(Vec3(0, 0, 0), Vec3(0, 0, 0));
    local.Run(4);
    CHECK(local.Vel().y > 0.0f);
    CHECK(Abs(local.Vel().x) < 1e-5f);
}

TEST_CASE("Force: a drag or a wind with a negative strength is refused and never adds energy", "[particles][force]")
{
    EmitterDesc d;
    d.force_count = 1;
    d.forces[0] = Force(ForceKind::Drag);
    d.forces[0].strength = -5.0f;
    CHECK(d.Validate() == Status::InvalidParam);
    d.forces[0] = Force(ForceKind::Wind);
    d.forces[0].strength = -2.0f;
    CHECK(d.Validate() == Status::InvalidParam);
    d.forces[0] = Force(ForceKind::Gravity);
    d.forces[0].strength = -1.0f;  // a negative gravity is a legitimate lift
    CHECK(d.Validate() == Status::Ok);
    // The kernels clamp too, for a description that skipped Validate.
    ForceRig r;
    ForceDesc bad = Force(ForceKind::Drag);
    bad.strength = -50.0f;
    r.Add(bad);
    r.Put(Vec3(0, 0, 0), Vec3(1.0f, 0.0f, 0.0f));
    r.Run(100);
    CHECK(r.Vel().x == 1.0f);
}

TEST_CASE("Force: validation refuses a bad force", "[particles][force]")
{
    EmitterDesc d;
    d.force_count = 1;
    d.forces[0] = Force(ForceKind::Attractor);
    CHECK(d.Validate() == Status::Ok);
    d.forces[0].radius = 0.0f;
    CHECK(d.Validate() == Status::InvalidParam);
    d.forces[0] = Force(ForceKind::Drag);
    d.forces[0].strength = Limits<f32>::QuietNaN();
    CHECK(d.Validate() == Status::InvalidParam);
    d.forces[0] = Force(ForceKind::Vortex);
    d.forces[0].vector = Vec3(0, 0, 0);
    CHECK(d.Validate() == Status::InvalidParam);
    d.forces[0] = Force(ForceKind::Noise);
    d.forces[0].frequency = 1.0e9f;
    CHECK(d.Validate() == Status::InvalidParam);
    d.forces[0] = Force(ForceKind::Gravity);
    d.forces[0].kind = static_cast<ForceKind>(9);
    CHECK(d.Validate() == Status::InvalidParam);
    d.forces[0] = Force(ForceKind::Gravity);
    d.force_count = kMaxForces + 1;
    CHECK(d.Validate() == Status::InvalidParam);
    d.force_count = kMaxForces;
    CHECK(d.Validate() == Status::Ok);
}

TEST_CASE("Force: the pinned hashes of a smoke scene and a sparks scene", "[particles][force][determinism]")
{
    EmitterDesc smoke;
    smoke.capacity = 1500;
    smoke.seed = 31;
    smoke.lifetime = {2.0f, 4.0f};
    smoke.spawn.rate = 300.0f;
    smoke.shape.kind = ShapeKind::Cone;
    smoke.speed = {0.5f, 1.5f};
    smoke.spread = 0.2f;
    smoke.size = {0.2f, 0.4f};
    smoke.size_over_life = Curve::Linear(1.0f, 3.0f);
    smoke.alpha_over_life = Curve::Linear(1.0f, 0.0f);
    smoke.rotation_over_life = Curve::Linear(1.0f, 0.2f);
    smoke.angular_velocity = {-1.0f, 1.0f};
    smoke.force_count = 3;
    smoke.forces[0] = Force(ForceKind::Drag);
    smoke.forces[0].strength = 0.8f;
    smoke.forces[1] = Force(ForceKind::Wind);
    smoke.forces[1].vector = Vec3(1.5f, 0.0f, 0.0f);
    smoke.forces[1].strength = 0.5f;
    smoke.forces[1].rate = 0.4f;
    smoke.forces[1].frequency = 0.25f;
    smoke.forces[2] = Force(ForceKind::Noise);
    smoke.forces[2].strength = 2.0f;
    smoke.forces[2].frequency = 0.5f;
    smoke.forces[2].vector = Vec3(0.0f, 0.3f, 0.0f);
    EmitterDesc sparks;
    sparks.capacity = 800;
    sparks.seed = 8;
    sparks.lifetime = {0.4f, 1.2f};
    sparks.spawn.rate = 0.0f;
    sparks.spawn.burst_count = 1;
    sparks.spawn.bursts[0] = {0.0f, 300, 0.5f, 5};
    sparks.shape.kind = ShapeKind::Sphere;
    sparks.shape.radius = 0.1f;
    sparks.speed = {4.0f, 9.0f};
    sparks.size = {0.02f, 0.05f};
    sparks.size_over_life = Curve::Linear(1.0f, 0.0f);
    sparks.force_count = 2;
    sparks.forces[0] = Force(ForceKind::Gravity);
    sparks.forces[1] = Force(ForceKind::Drag);
    sparks.forces[1].strength = 0.5f;
    sparks.forces[1].quadratic = 0.05f;
    StepParams p;
    CpuEmitterState a;
    CpuEmitterState b;
    REQUIRE(CpuEmitterState::Create(smoke, &a) == Status::Ok);
    REQUIRE(CpuEmitterState::Create(sparks, &b) == Status::Ok);
    for (u32 i = 0; i < 400; ++i)
    {
        StepEmitter(&a, smoke, p);
        StepEmitter(&b, sparks, p);
    }
    CHECK(StateHash(a) == 0x11bd564832e7a6fbull);
    CHECK(StateHash(b) == 0x70d224ea3ae1d716ull);
}

TEST_CASE("Force: the cost of a step of 100000 particles with four forces and noise is recorded",
          "[particles][force][bench]")
{
    EmitterDesc d;
    d.capacity = 100000;
    d.lifetime = {3000.0f, 3000.0f};
    d.spawn.rate = 1000000.0f;
    d.speed = {1.0f, 3.0f};
    d.force_count = 4;
    d.forces[0] = Force(ForceKind::Gravity);
    d.forces[1] = Force(ForceKind::Drag);
    d.forces[1].strength = 0.2f;
    d.forces[2] = Force(ForceKind::Wind);
    d.forces[2].vector = Vec3(1.0f, 0.0f, 0.0f);
    d.forces[3] = Force(ForceKind::Noise);
    StepParams p;
    CpuEmitterState s;
    REQUIRE(CpuEmitterState::Create(d, &s) == Status::Ok);
    for (u32 i = 0; i < 8; ++i)
    {
        StepEmitter(&s, d, p);
    }
    REQUIRE(s.buffer.count == 100000);
    const u64 begin = os::MonotonicTimeNanos();
    for (u32 i = 0; i < 10; ++i)
    {
        StepEmitter(&s, d, p);
    }
    const u64 ns = os::MonotonicTimeNanos() - begin;
    out::Print(
        "particle cpu step with forces: 100000 particles, gravity, drag, wind and curl noise, %.3f ms per step\n",
        static_cast<double>(ns) / 1.0e6 / 10.0);
}
