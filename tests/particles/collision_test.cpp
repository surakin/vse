// Collision on the CPU reference: the analytic set, the responses, the radius, the batch and a hostile world.
#include <catch2/catch_test_macros.hpp>

#include "lang/limits.h"
#include "lang/scalar.h"
#include "particles/particles.h"

using namespace vse;
using namespace vse::particles;

namespace
{

// One particle above a floor; a force-free ring so only gravity and the hit act.
struct CollRig
{
    EmitterDesc desc;
    CpuEmitterState state;
    StepParams params;
    AnalyticCollision set;

    explicit CollRig(CollisionMode mode = CollisionMode::Planes)
    {
        desc.capacity = 4;
        desc.lifetime = {1000.0f, 1000.0f};
        desc.spawn.rate = 0.0f;
        desc.collision.mode = mode;
        desc.collision.response = CollisionResponse::Bounce;
        desc.collision.restitution = 0.5f;
        params.steps_per_second = 240;
        params.gravity = Vec3(0.0f, -10.0f, 0.0f);
        params.planes = &set;
    }
    void Start()
    {
        REQUIRE(CpuEmitterState::Create(desc, &state) == Status::Ok);
        state.buffer.count = 1;
        state.buffer.lifetime[0] = 1000.0f;
        state.buffer.inv_lifetime[0] = 0.001f;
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
    bool Dead() const { return (state.buffer.flags[0] & kParticleDead) != 0; }
};

// A world that answers what it is told and counts its calls.
class ScriptedWorld final : public CollisionWorld
{
public:
    void Raycast(const CollisionSegment&, CollisionHit* hit) const override { *hit = answer; }
    void RaycastBatch(const CollisionSegment* s, u32 count, CollisionHit* h) const override
    {
        ++batches;
        total += count;
        CollisionWorld::RaycastBatch(s, count, h);
    }
    CollisionHit answer;
    mutable u32 batches = 0;
    mutable u32 total = 0;
};

CollisionHit Query(const AnalyticCollision& w, Vec3 a, Vec3 b)
{
    CollisionSegment s;
    s.from = a;
    s.to = b;
    CollisionHit h;
    w.Raycast(s, &h);
    return h;
}

}  // namespace

TEST_CASE("Collision: a plane, a sphere and a box answer a segment", "[particles][collision]")
{
    AnalyticCollision w;
    REQUIRE(w.AddPlane(Vec3(0, 2, 0), 0.0f) == Status::Ok);  // the normal is normalised
    CollisionHit h = Query(w, Vec3(1, 4, 0), Vec3(1, -4, 0));
    REQUIRE(h.hit);
    CHECK(!h.inside);
    CHECK(h.fraction == 0.5f);
    CHECK(h.point.y == 0.0f);
    CHECK(h.normal.y == 1.0f);
    CHECK(!Query(w, Vec3(0, 4, 0), Vec3(0, 1, 0)).hit);  // stops short
    CHECK(!Query(w, Vec3(0, 4, 0), Vec3(5, 4, 0)).hit);  // parallel
    h = Query(w, Vec3(0, -1, 0), Vec3(0, 2, 0));         // starts inside
    CHECK(h.hit);
    CHECK(h.inside);
    CHECK(h.fraction == 0.0f);

    AnalyticCollision s;
    REQUIRE(s.AddSphere(Vec3(0, 0, 10), 2.0f) == Status::Ok);
    h = Query(s, Vec3(0, 0, 0), Vec3(0, 0, 20));
    REQUIRE(h.hit);
    CHECK(Abs(h.fraction - 0.4f) < 1e-6f);
    CHECK(Abs(h.normal.z + 1.0f) < 1e-6f);
    CHECK(!Query(s, Vec3(5, 0, 0), Vec3(5, 0, 20)).hit);
    CHECK(!Query(s, Vec3(0, 0, 20), Vec3(0, 0, 30)).hit);  // moving away
    CHECK(Query(s, Vec3(0, 0, 10), Vec3(0, 0, 20)).inside);

    AnalyticCollision b;
    REQUIRE(b.AddBox(Vec3(5, 0, 0), Vec3(1, 1, 1)) == Status::Ok);
    h = Query(b, Vec3(0, 0.5f, 0), Vec3(10, 0.5f, 0));
    REQUIRE(h.hit);
    CHECK(Abs(h.fraction - 0.4f) < 1e-6f);
    CHECK(h.normal.x == -1.0f);
    h = Query(b, Vec3(10, 0.5f, 0), Vec3(0, 0.5f, 0));
    CHECK(h.normal.x == 1.0f);
    h = Query(b, Vec3(5, 5, 0), Vec3(5, -5, 0));
    CHECK(h.normal.y == 1.0f);
    CHECK(!Query(b, Vec3(0, 3, 0), Vec3(10, 3, 0)).hit);
    CHECK(Query(b, Vec3(5, 0.2f, 0), Vec3(10, 0, 0)).inside);
    // Several solids: the nearest wins.
    REQUIRE(b.AddPlane(Vec3(-1, 0, 0), -3.0f) == Status::Ok);  // solid beyond x = 3
    h = Query(b, Vec3(0, 0.5f, 0), Vec3(10, 0.5f, 0));
    CHECK(Abs(h.fraction - 0.3f) < 1e-6f);
}

TEST_CASE("Collision: the set refuses bad solids and counts its limit", "[particles][collision]")
{
    AnalyticCollision w;
    CHECK(w.AddPlane(Vec3(0, 0, 0), 0.0f) == Status::InvalidParam);
    CHECK(w.AddPlane(Vec3(Limits<f32>::QuietNaN(), 1, 0), 0.0f) == Status::InvalidParam);
    CHECK(w.AddPlane(Vec3(0, 1, 0), Limits<f32>::Infinity()) == Status::InvalidParam);
    CHECK(w.AddSphere(Vec3(0, 0, 0), 0.0f) == Status::InvalidParam);
    CHECK(w.AddSphere(Vec3(0, 0, 0), -1.0f) == Status::InvalidParam);
    CHECK(w.AddBox(Vec3(0, 0, 0), Vec3(1, 0, 1)) == Status::InvalidParam);
    for (u32 i = 0; i < AnalyticCollision::kMaxSolids; ++i)
    {
        REQUIRE(w.AddSphere(Vec3(static_cast<f32>(i), 0, 0), 0.1f) == Status::Ok);
    }
    CHECK(w.AddSphere(Vec3(0, 0, 0), 1.0f) == Status::Budget);
    // A segment with a NaN end answers no hit.
    CHECK(!Query(w, Vec3(Limits<f32>::QuietNaN(), 0, 0), Vec3(1, 0, 0)).hit);
}

TEST_CASE("Collision: a bouncing particle returns to the closed-form height", "[particles][collision]")
{
    CollRig r;
    REQUIRE(r.set.AddPlane(Vec3(0, 1, 0), 0.0f) == Status::Ok);
    r.desc.collision.restitution = 0.8f;
    r.Start();
    r.Put(Vec3(0, 1.0f, 0), Vec3(0, 0, 0));
    // Fall 1 m, bounce at 0.8 of the speed: the apex is 0.64 m (restitution squared).
    f32 apex = 0.0f;
    bool bounced = false;
    for (u32 i = 0; i < 600; ++i)
    {
        r.Run(1);
        if (r.Vel().y > 0.0f)
        {
            bounced = true;
        }
        if (bounced)
        {
            apex = FMax(apex, r.Pos().y);
            if (r.Vel().y < 0.0f)
            {
                break;
            }
        }
    }
    CHECK(bounced);
    CHECK(Abs(apex - 0.64f) < 0.02f);
    CHECK(r.Pos().y > 0.0f);  // never through the floor
    CHECK(r.state.stats.collisions >= 1);
}

TEST_CASE("Collision: friction slows the slide of a bounce and the kill and stick responses", "[particles][collision]")
{
    CollRig r;
    REQUIRE(r.set.AddPlane(Vec3(0, 1, 0), 0.0f) == Status::Ok);
    r.desc.collision.restitution = 1.0f;
    r.desc.collision.friction = 0.25f;
    r.Start();
    r.Put(Vec3(0, 0.001f, 0), Vec3(4.0f, -4.0f, 0.0f));
    r.Run(1);
    CHECK(r.Vel().y > 0.0f);
    CHECK(Abs(r.Vel().x - 3.0f) < 0.05f);  // a quarter of the sliding speed lost
    CHECK(Abs(r.Vel().y - 4.0f) < 0.1f);

    CollRig k;
    REQUIRE(k.set.AddPlane(Vec3(0, 1, 0), 0.0f) == Status::Ok);
    k.desc.collision.response = CollisionResponse::Kill;
    k.Start();
    k.Put(Vec3(0, 0.001f, 0), Vec3(0, -5.0f, 0));
    k.Run(1);
    CHECK(k.Dead());
    CHECK(k.state.stats.collision_kills == 1);

    CollRig s;
    REQUIRE(s.set.AddPlane(Vec3(0, 1, 0), 0.0f) == Status::Ok);
    s.desc.collision.response = CollisionResponse::Stick;
    s.Start();
    s.Put(Vec3(0, 0.01f, 0), Vec3(1.0f, -5.0f, 0));
    s.Run(2);
    const Vec3 at = s.Pos();
    CHECK(at.y > 0.0f);
    CHECK(at.y < 0.01f);
    CHECK(s.Vel().x == 0.0f);
    s.Run(100);  // gravity and forces leave it where it is, and it still ages
    CHECK(s.Pos().x == at.x);
    CHECK(s.Pos().y == at.y);
    CHECK(s.state.buffer.age[0] > 0.4f);
    CHECK(!s.Dead());
}

TEST_CASE("Collision: the radius keeps the particle's surface off the floor and a hit costs lifetime",
          "[particles][collision]")
{
    CollRig r;
    REQUIRE(r.set.AddPlane(Vec3(0, 1, 0), 0.0f) == Status::Ok);
    r.desc.collision.radius = 0.2f;
    r.desc.collision.response = CollisionResponse::Stick;
    r.Start();
    r.Put(Vec3(0, 0.5f, 0), Vec3(0, -3.0f, 0));
    r.Run(240);
    CHECK(Abs(r.Pos().y - 0.2f) < 0.002f);

    CollRig l;
    REQUIRE(l.set.AddPlane(Vec3(0, 1, 0), 0.0f) == Status::Ok);
    l.desc.collision.lifetime_loss = 0.5f;
    l.Start();
    l.state.buffer.lifetime[0] = 10.0f;
    l.state.buffer.inv_lifetime[0] = 0.1f;
    l.Put(Vec3(0, 0.001f, 0), Vec3(0, -5.0f, 0));
    l.Run(1);
    CHECK(Abs(l.state.buffer.age[0] - 5.0f) < 0.01f);  // half of ten seconds
    CHECK(!l.Dead());
    l.Put(Vec3(0, 0.001f, 0), Vec3(0, -5.0f, 0));
    l.Run(1);
    CHECK(l.Dead());  // the second hit used up the rest
}

TEST_CASE("Collision: a particle that starts inside a solid is killed, never stuck", "[particles][collision]")
{
    CollRig r;
    REQUIRE(r.set.AddBox(Vec3(0, 0, 0), Vec3(2, 2, 2)) == Status::Ok);
    r.desc.collision.response = CollisionResponse::Stick;
    r.Start();
    r.Put(Vec3(0, 0, 0), Vec3(1, 0, 0));
    r.Run(1);
    CHECK(r.Dead());
    CHECK((r.state.buffer.flags[0] & kParticleStuck) == 0);
}

TEST_CASE("Collision: the modes decide which worlds are asked", "[particles][collision]")
{
    ScriptedWorld planes;
    ScriptedWorld world;
    CollRig off(CollisionMode::Off);
    off.params.planes = &planes;
    off.params.world = &world;
    off.Start();
    off.Put(Vec3(0, 1, 0), Vec3(0, -1, 0));
    off.Run(5);
    CHECK(planes.batches == 0);
    CHECK(world.batches == 0);

    CollRig p(CollisionMode::Planes);
    p.params.planes = &planes;
    p.params.world = &world;
    p.Start();
    p.Put(Vec3(0, 1, 0), Vec3(0, -1, 0));
    p.Run(5);
    CHECK(planes.batches == 5);  // one batch a step for one emitter
    CHECK(world.batches == 0);

    CollRig w(CollisionMode::World);
    w.params.planes = &planes;
    w.params.world = &world;
    w.Start();
    w.Put(Vec3(0, 1, 0), Vec3(0, -1, 0));
    w.Run(5);
    CHECK(planes.batches == 10);
    CHECK(world.batches == 5);
    CHECK(world.total == 5);  // one segment of the one moving particle each step
}

TEST_CASE("Collision: a world that answers nonsense kills the particle and is counted", "[particles][collision]")
{
    const f32 nan = Limits<f32>::QuietNaN();
    for (u32 which = 0; which < 4; ++which)
    {
        ScriptedWorld world;
        world.answer.hit = true;
        world.answer.fraction = which == 0 ? nan : (which == 1 ? 2.0f : 0.5f);
        world.answer.point = which == 2 ? Vec3(nan, 0, 0) : Vec3(0, 0, 0);
        world.answer.normal = which == 3 ? Vec3(0, 0, 0) : Vec3(0, 1, 0);
        CollRig r(CollisionMode::World);
        r.desc.collision.response = CollisionResponse::Bounce;
        r.params.planes = nullptr;
        r.params.world = &world;
        r.Start();
        r.Put(Vec3(0, 1, 0), Vec3(0, -1, 0));
        r.Run(1);
        CHECK(r.Dead());
        CHECK(r.state.stats.bad_hits == 1);
        CHECK(r.state.stats.collision_kills == 1);
    }
}

TEST_CASE("Collision: validation refuses a local emitter that collides and bad numbers", "[particles][collision]")
{
    EmitterDesc d;
    d.collision.mode = CollisionMode::Planes;
    CHECK(d.Validate() == Status::Ok);
    d.space = SimulationSpace::Local;
    CHECK(d.Validate() == Status::InvalidParam);
    d.collision.mode = CollisionMode::Off;
    CHECK(d.Validate() == Status::Ok);
    d.space = SimulationSpace::World;
    d.collision.restitution = 1.5f;
    CHECK(d.Validate() == Status::InvalidParam);
    d.collision = CollisionDesc();
    d.collision.friction = -0.1f;
    CHECK(d.Validate() == Status::InvalidParam);
    d.collision = CollisionDesc();
    d.collision.radius = Limits<f32>::QuietNaN();
    CHECK(d.Validate() == Status::InvalidParam);
    d.collision = CollisionDesc();
    d.collision.lifetime_loss = 2.0f;
    CHECK(d.Validate() == Status::InvalidParam);
    d.collision = CollisionDesc();
    d.collision.mode = static_cast<CollisionMode>(5);
    CHECK(d.Validate() == Status::InvalidParam);
    d.collision = CollisionDesc();
    d.collision.response = static_cast<CollisionResponse>(5);
    CHECK(d.Validate() == Status::InvalidParam);
}

TEST_CASE("Collision: the pinned hash of a rain of particles on a floor, a box and a ball",
          "[particles][collision][determinism]")
{
    AnalyticCollision set;
    REQUIRE(set.AddPlane(Vec3(0, 1, 0), 0.0f) == Status::Ok);
    REQUIRE(set.AddBox(Vec3(2, 1, 0), Vec3(0.5f, 1, 2)) == Status::Ok);
    REQUIRE(set.AddSphere(Vec3(-2, 1, 0), 1.0f) == Status::Ok);
    EmitterDesc d;
    d.capacity = 2000;
    d.seed = 12;
    d.lifetime = {2.0f, 4.0f};
    d.spawn.rate = 500.0f;
    d.shape.kind = ShapeKind::Box;
    d.shape.extent = Vec3(4.0f, 0.0f, 2.0f);
    StepParams p;
    p.gravity = Vec3(0.0f, -9.8f, 0.0f);
    p.planes = &set;
    p.emitter_position = Vec3(0.0f, 5.0f, 0.0f);
    d.collision.mode = CollisionMode::Planes;
    d.collision.response = CollisionResponse::Bounce;
    d.collision.restitution = 0.6f;
    d.collision.friction = 0.1f;
    d.collision.radius = 0.05f;
    d.collision.lifetime_loss = 0.1f;
    CpuEmitterState s;
    REQUIRE(CpuEmitterState::Create(d, &s) == Status::Ok);
    for (u32 i = 0; i < 600; ++i)
    {
        StepEmitter(&s, d, p);
    }
    CHECK(s.stats.collisions > 100);
    for (u32 i = 0; i < s.buffer.count; ++i)
    {
        const u32 slot = s.buffer.Slot(i);
        if ((s.buffer.flags[slot] & kParticleDead) == 0)
        {
            REQUIRE(s.buffer.position_y[slot] >= 0.0f);  // nothing is under the floor
        }
    }
    CHECK(StateHash(s) == 0xfd6f7445260ea437ull);
}

TEST_CASE("Collision: a segment that starts on a box face and goes in hits at fraction 0", "[particles][collision]")
{
    AnalyticCollision b;
    REQUIRE(b.AddBox(Vec3(0, 0, 0), Vec3(1, 1, 1)) == Status::Ok);
    const CollisionHit h = Query(b, Vec3(-1, 0.5f, 0), Vec3(1, 0.5f, 0));
    REQUIRE(h.hit);
    CHECK(h.fraction == 0.0f);
    CHECK(h.normal.x == -1.0f);
}

TEST_CASE("Collision: a stuck particle hashes differently from a stalled one", "[particles][collision]")
{
    CollRig a;
    a.Start();
    a.Put(Vec3(0, 1, 0), Vec3(0, 0, 0));
    CollRig b;
    b.Start();
    b.Put(Vec3(0, 1, 0), Vec3(0, 0, 0));
    b.state.buffer.flags[0] = static_cast<u8>(b.state.buffer.flags[0] | kParticleStuck);
    CHECK(StateHash(a.state) != StateHash(b.state));
}
