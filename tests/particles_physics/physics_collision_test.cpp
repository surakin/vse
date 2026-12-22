// The physics implementation of the particle collision query: a box, a height field, an empty world, and a
// particle emitter bouncing on a physics floor.
#include <catch2/catch_test_macros.hpp>

#include "lang/limits.h"
#include "lang/scalar.h"
#include "particles/particles.h"
#include "particles_physics/physics_collision.h"
#include "physics/height_field.h"

using namespace vse;
using namespace vse::particles;
using namespace vse::particles_physics;

namespace
{

void PhysBox(physics::PhysicsWorld& world, Vec3 at, Vec3 half)
{
    physics::BodyDesc desc;
    desc.settings.type = physics::BodyType::Static;
    desc.position = at;
    const physics::BodyId id = world.CreateBody(desc);
    physics::Collider c;
    c.shape = physics::Shape::MakeBox(half);
    REQUIRE(world.AddCollider(id, c) == physics::BodyStatus::Ok);
}

CollisionHit PhysQuery(const PhysicsCollision& q, Vec3 a, Vec3 b)
{
    CollisionSegment s;
    s.from = a;
    s.to = b;
    CollisionHit h;
    q.Raycast(s, &h);
    return h;
}

}  // namespace

TEST_CASE("PhysicsCollision: a box answers with the fraction, point and normal", "[particles_physics]")
{
    physics::PhysicsWorld world;
    PhysBox(world, Vec3(5, 0, 0), Vec3(1, 1, 1));
    const PhysicsCollision q(&world);
    const CollisionHit h = PhysQuery(q, Vec3(0, 0.5f, 0), Vec3(10, 0.5f, 0));
    REQUIRE(h.hit);
    CHECK(!h.inside);
    CHECK(Abs(h.fraction - 0.4f) < 1e-4f);
    CHECK(Abs(h.point.x - 4.0f) < 1e-4f);
    CHECK(Abs(h.normal.x + 1.0f) < 1e-4f);
    CHECK(!PhysQuery(q, Vec3(0, 5, 0), Vec3(10, 5, 0)).hit);
    CHECK(!PhysQuery(q, Vec3(0, 0.5f, 0), Vec3(3, 0.5f, 0)).hit);  // stops short
}

TEST_CASE("PhysicsCollision: no world and bad segments hit nothing", "[particles_physics]")
{
    const PhysicsCollision none(nullptr);
    CHECK(!PhysQuery(none, Vec3(0, 0, 0), Vec3(1, 0, 0)).hit);
    physics::PhysicsWorld world;
    PhysBox(world, Vec3(5, 0, 0), Vec3(1, 1, 1));
    const PhysicsCollision q(&world);
    CHECK(!PhysQuery(q, Vec3(1, 1, 1), Vec3(1, 1, 1)).hit);
    const f32 nan = Limits<f32>::QuietNaN();
    CHECK(!PhysQuery(q, Vec3(nan, 0, 0), Vec3(10, 0, 0)).hit);
}

TEST_CASE("PhysicsCollision: a height field is hit from above", "[particles_physics]")
{
    physics::PhysicsWorld world;
    Vector<u16> samples;
    for (u32 i = 0; i < 21 * 21; ++i)
    {
        samples.Push(static_cast<u16>(32768));
    }
    physics::Validation v = physics::Validation::Ok;
    physics::HeightFieldConstPtr field = physics::HeightField::CreateFromSamples(
        Span<const u16>(samples.Data(), samples.Size()), 21, 21, 0.0f, 10.0f, 1.0f, &v);
    REQUIRE(field);
    physics::BodyDesc desc;
    desc.settings.type = physics::BodyType::Static;
    desc.position = Vec3(10, 0, 10);  // the collider is centred on its body
    const physics::BodyId id = world.CreateBody(desc);
    physics::Collider c;
    c.shape = physics::Shape::MakeHeightField(world.HeightFields().Add(field), field->Extent());
    REQUIRE(world.AddCollider(id, c) == physics::BodyStatus::Ok);
    const PhysicsCollision q(&world);
    const CollisionHit h = PhysQuery(q, Vec3(10, 20, 10), Vec3(10, 0, 10));
    REQUIRE(h.hit);
    CHECK(Abs(h.normal.y - 1.0f) < 1e-3f);
    CHECK(h.point.y > 4.0f);
    CHECK(h.point.y < 6.0f);
}

TEST_CASE("PhysicsCollision: particles bounce on a physics floor and never end up under it", "[particles_physics]")
{
    physics::PhysicsWorld world;
    PhysBox(world, Vec3(0, -1, 0), Vec3(50, 1, 50));  // its top is y = 0
    const PhysicsCollision q(&world);
    EmitterDesc d;
    d.capacity = 500;
    d.seed = 3;
    d.lifetime = {2.0f, 3.0f};
    d.spawn.rate = 200.0f;
    d.shape.kind = ShapeKind::Disc;
    d.shape.radius = 2.0f;
    d.collision.mode = CollisionMode::World;
    d.collision.response = CollisionResponse::Bounce;
    d.collision.restitution = 0.5f;
    StepParams p;
    p.gravity = Vec3(0.0f, -9.8f, 0.0f);
    p.emitter_position = Vec3(0.0f, 3.0f, 0.0f);
    p.world = &q;
    CpuEmitterState s;
    REQUIRE(CpuEmitterState::Create(d, &s) == Status::Ok);
    for (u32 i = 0; i < 480; ++i)
    {
        StepEmitter(&s, d, p);
    }
    CHECK(s.stats.collisions > 50);
    for (u32 i = 0; i < s.buffer.count; ++i)
    {
        const u32 slot = s.buffer.Slot(i);
        if ((s.buffer.flags[slot] & kParticleDead) == 0)
        {
            REQUIRE(s.buffer.position_y[slot] > -0.01f);
        }
    }
}
