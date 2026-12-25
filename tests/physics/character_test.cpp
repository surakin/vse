// The character controller (Phase 25 Day 404): flat ground, slopes, steps, a crease, platforms, pushing and the frame
// rate.
#include <catch2/catch_test_macros.hpp>

#include "algorithm.h"
#include "lang/limits.h"
#include "lang/scalar.h"
#include "bytes/byte_writer.h"
#include "ecs/transform.h"
#include "physics/character.h"
#include "physics/character_set.h"
#include "physics/system.h"

using namespace vse;
using namespace vse::physics;

namespace
{

BodyId ChStatic(PhysicsWorld& world, const Vec3& position, const Vec3& half,
                const Quaternion& rotation = Quaternion::Identity())
{
    BodyDesc desc;
    desc.settings.type = BodyType::Static;
    desc.position = position;
    desc.orientation = rotation;
    const BodyId id = world.CreateBody(desc);
    Collider c;
    c.shape = Shape::MakeBox(half);
    REQUIRE(world.AddCollider(id, c) == BodyStatus::Ok);
    return id;
}

void ChFloor(PhysicsWorld& world)
{
    ChStatic(world, Vec3(0, -0.5f, 0), Vec3(50, 0.5f, 50));
}

struct Walker
{
    PhysicsWorld world;
    CharacterController controller;
    CharacterEvents last;
    u32 began = 0;
    u32 ended = 0;

    explicit Walker(const Vec3& at, const CharacterConfig& config = CharacterConfig())
    {
        REQUIRE(controller.Create(&world, config, at) == BodyStatus::Ok);
    }
    void Run(const Vec3& velocity, u32 steps)
    {
        const f32 dt = static_cast<f32>(1.0 / static_cast<f64>(world.GetStepConfig().step_hz));
        for (u32 i = 0; i < steps; ++i)
        {
            last = controller.Move(&world, velocity, dt);
            began += last.began_ground ? 1 : 0;
            ended += last.ended_ground ? 1 : 0;
            world.Step();
        }
    }
    Vec3 Position() const { return world.Find(controller.BodyHandle())->position.Narrow(); }
};

}  // namespace

TEST_CASE("Character: walking on flat ground keeps the height and the speed", "[physics][character]")
{
    Walker w(Vec3(0, 0.95f, 0));
    ChFloor(w.world);
    w.Run(Vec3(0, 0, 0), 20);
    CHECK(w.controller.State().on_ground);
    const Vec3 start = w.Position();
    CHECK(start.y > 0.88f);
    CHECK(start.y < 0.95f);
    w.Run(Vec3(2, 0, 0), 60);
    const Vec3 p = w.Position();
    CHECK(Abs(p.x - start.x - 2.0f) < 0.05f);
    CHECK(Abs(p.y - start.y) < 0.01f);
    CHECK(w.controller.State().on_ground);
    CHECK(w.controller.State().ground_normal.y > 0.99f);
}

TEST_CASE("Character: falling lands once, jumping leaves the ground", "[physics][character]")
{
    Walker w(Vec3(0, 2.0f, 0));
    ChFloor(w.world);
    w.Run(Vec3(0, 0, 0), 60);
    CHECK(w.controller.State().on_ground);
    CHECK(w.began == 1);
    CHECK(w.Position().y < 1.0f);
    const f32 rest = w.Position().y;
    w.controller.Jump(5.0f);
    w.Run(Vec3(0, 0, 0), 20);
    CHECK(w.Position().y > rest + 0.5f);
    CHECK(w.ended == 1);
    w.Run(Vec3(0, 0, 0), 120);
    CHECK(w.controller.State().on_ground);
    CHECK(Abs(w.Position().y - rest) < 0.02f);
    CHECK(w.began == 2);
}

TEST_CASE("Character: a gentle ramp is climbed and a steep one is a wall", "[physics][character]")
{
    for (const f32 degrees : {30.0f, 65.0f})
    {
        const f32 angle = degrees * 0.0174532925f;
        // The ramp's surface passes through the origin, rising toward +x.
        const Quaternion turn = Quaternion::FromAxisAngle(Vec3(0, 0, 1), angle);
        const f32 s = Sin(angle);
        const f32 c = Cos(angle);
        Walker w(Vec3(0, 1.2f, 0));
        ChStatic(w.world, Vec3(0.5f * s, -0.5f * c, 0), Vec3(15, 0.5f, 5), turn);
        w.Run(Vec3(0, 0, 0), 40);
        const Vec3 start = w.Position();
        w.Run(Vec3(2, 0, 0), 90);
        const Vec3 p = w.Position();
        if (degrees < 45.0f)
        {
            CHECK(p.y > start.y + 0.5f);
            CHECK(w.controller.State().on_ground);
        }
        else
        {
            CHECK(p.y < start.y + 0.3f);
        }
    }
}

TEST_CASE("Character: stairs of 15 cm are climbed with a 20 cm step height and not with 10", "[physics][character]")
{
    for (const f32 step : {0.2f, 0.1f})
    {
        CharacterConfig config;
        config.step_height = step;
        config.min_ground_y = 0.8f;  // a 15 cm edge under a round capsule is then a wall, not a slope
        Walker w(Vec3(0, 0.95f, 0), config);
        ChFloor(w.world);
        for (u32 i = 0; i < 5; ++i)
        {
            const f32 top = 0.15f * static_cast<f32>(i + 1);
            ChStatic(w.world, Vec3(2.0f + 0.5f * static_cast<f32>(i), 0.5f * top, 0), Vec3(0.25f, 0.5f * top, 3));
        }
        w.Run(Vec3(0, 0, 0), 20);
        f32 highest = 0.0f;
        for (u32 i = 0; i < 240; ++i)
        {
            w.Run(Vec3(1.5f, 0, 0), 1);
            highest = Max(highest, w.Position().y);
        }
        const Vec3 p = w.Position();
        if (step > 0.15f)
        {
            CHECK(p.x > 4.0f);
            CHECK(highest > 0.9f + 0.6f);
        }
        else
        {
            CHECK(p.x < 2.0f);
        }
    }
}

TEST_CASE("Character: a rejected step leaves the wall normal of the horizontal move", "[physics][character]")
{
    Walker w(Vec3(0, 0.95f, 0));
    ChFloor(w.world);
    ChStatic(w.world, Vec3(1.5f, 2.0f, 0), Vec3(0.25f, 2.0f, 3));  // a 4 m wall
    w.Run(Vec3(0, 0, 0), 20);
    w.Run(Vec3(3.0f, 0, 0), 120);
    CHECK(w.last.wall_hits > 0);
    CHECK(w.last.wall_normal.x < -0.99f);
}

TEST_CASE("Character: a character that is not moved stops", "[physics][character]")
{
    Walker w(Vec3(0, 0.95f, 0));
    ChFloor(w.world);
    w.Run(Vec3(0, 0, 0), 20);
    w.Run(Vec3(2.0f, 0, 0), 10);
    w.controller.Stop(&w.world);
    for (u32 i = 0; i < 3; ++i)
    {
        w.world.Step();
    }
    const f32 x = w.Position().x;
    for (u32 i = 0; i < 60; ++i)
    {
        w.world.Step();
    }
    CHECK(w.Position().x == x);
}

TEST_CASE("Character: a second Create does not leak the first body", "[physics][character]")
{
    Walker w(Vec3(0, 0.95f, 0));
    const u32 before = w.world.Stats().bodies;
    CHECK(w.controller.Create(&w.world, CharacterConfig(), Vec3(5, 0.95f, 0)) == BodyStatus::Ok);
    CHECK(w.world.Stats().bodies == before);
}

TEST_CASE("Character: a crease corner holds the capsule without jitter", "[physics][character]")
{
    Walker w(Vec3(0, 0.95f, 0));
    ChFloor(w.world);
    ChStatic(w.world, Vec3(4.5f, 3, 0), Vec3(0.5f, 3, 10));  // a wall at x = 4
    ChStatic(w.world, Vec3(0, 3, 4.5f), Vec3(10, 3, 0.5f));  // a wall at z = 4
    w.Run(Vec3(0, 0, 0), 20);
    w.Run(Vec3(2, 0, 2), 180);
    const Vec3 a = w.Position();
    CHECK(a.x < 4.0f - 0.4f + 0.05f);
    CHECK(a.z < 4.0f - 0.4f + 0.05f);
    CHECK(a.x > 3.0f);
    CHECK(a.z > 3.0f);
    w.Run(Vec3(2, 0, 2), 30);
    const Vec3 b = w.Position();
    CHECK(Abs(b.x - a.x) < 0.01f);
    CHECK(Abs(b.z - a.z) < 0.01f);
    CHECK(w.last.wall_hits > 0);
}

TEST_CASE("Character: a lift and a conveyor carry the character", "[physics][character]")
{
    for (const bool lift : {true, false})
    {
        Walker w(Vec3(0, 0.95f, 0));
        BodyDesc desc;
        desc.settings.type = BodyType::Kinematic;
        desc.position = Vec3(0, -0.5f, 0);
        const BodyId platform = w.world.CreateBody(desc);
        Collider c;
        c.shape = Shape::MakeBox(Vec3(30, 0.5f, 30));
        REQUIRE(w.world.AddCollider(platform, c) == BodyStatus::Ok);
        w.Run(Vec3(0, 0, 0), 20);
        const Vec3 start = w.Position();
        Velocity v;
        v.linear = lift ? Vec3(0, 1, 0) : Vec3(1, 0, 0);
        REQUIRE(w.world.SetVelocity(platform, v) == BodyStatus::Ok);
        w.Run(Vec3(0, 0, 0), 60);
        const Vec3 p = w.Position();
        if (lift)
        {
            CHECK(Abs(p.y - start.y - 1.0f) < 0.08f);
            CHECK(Abs(p.x - start.x) < 0.05f);
        }
        else
        {
            CHECK(Abs(p.x - start.x - 1.0f) < 0.1f);
            CHECK(Abs(p.y - start.y) < 0.05f);
        }
        CHECK(w.controller.State().on_ground);
    }
}

TEST_CASE("Character: it pushes a crate and a crate does not push it", "[physics][character]")
{
    Walker w(Vec3(0, 0.95f, 0));
    ChFloor(w.world);
    BodyDesc desc;
    desc.position = Vec3(2, 0.5f, 0);
    desc.settings.mass = 10.0f;
    const BodyId crate = w.world.CreateBody(desc);
    Collider c;
    c.shape = Shape::MakeBox(Vec3(0.5f, 0.5f, 0.5f));
    REQUIRE(w.world.AddCollider(crate, c) == BodyStatus::Ok);
    w.Run(Vec3(0, 0, 0), 20);
    w.Run(Vec3(1.0f, 0, 0), 180);
    CHECK(w.world.Find(crate)->position.x > 3.0f);  // pushed along
    CHECK(w.Position().x > 2.0f);

    // A crate thrown at a standing character.
    Walker still(Vec3(0, 0.95f, 0));
    ChFloor(still.world);
    BodyDesc thrown;
    thrown.position = Vec3(3, 0.5f, 0);
    thrown.velocity.linear = Vec3(-6, 0, 0);
    thrown.settings.mass = 10.0f;
    const BodyId missile = still.world.CreateBody(thrown);
    REQUIRE(still.world.AddCollider(missile, c) == BodyStatus::Ok);
    still.Run(Vec3(0, 0, 0), 20);
    const Vec3 before = still.Position();
    still.Run(Vec3(0, 0, 0), 120);
    CHECK(Abs(still.Position().x - before.x) < 1e-3f);
    CHECK(still.world.Find(missile)->position.x > before.x);  // it did not pass through, it stopped or bounced back
}

TEST_CASE("Character: the walk does not depend on the frame rate", "[physics][character]")
{
    f32 end[2] = {0, 0};
    for (u32 run = 0; run < 2; ++run)
    {
        Walker w(Vec3(0, 0.95f, 0));
        ChFloor(w.world);
        StepConfig config = w.world.GetStepConfig();
        config.step_hz = run == 0 ? 60.0f : 120.0f;
        REQUIRE(w.world.SetStepConfig(config) == BodyStatus::Ok);
        w.Run(Vec3(0, 0, 0), run == 0 ? 20 : 40);
        const f32 start = w.Position().x;
        w.Run(Vec3(2, 0, 0), run == 0 ? 60 : 120);
        end[run] = w.Position().x - start;
    }
    CHECK(Abs(end[0] - 2.0f) < 0.05f);
    CHECK(Abs(end[1] - 2.0f) < 0.05f);
    CHECK(Abs(end[0] - end[1]) < 0.02f);
}

TEST_CASE("Character: a bad config is refused and a stale body moves nothing", "[physics][character]")
{
    PhysicsWorld world;
    CharacterController c;
    CharacterConfig bad;
    bad.height = 0.5f;  // less than twice the radius
    CHECK(c.Create(&world, bad, Vec3(0, 1, 0)) == BodyStatus::Invalid);
    CHECK(c.BodyHandle().IsValid() == false);
    const CharacterEvents events = c.Move(&world, Vec3(1, 0, 0), 1.0f / 60.0f);
    CHECK(events.wall_hits == 0);
    REQUIRE(c.Create(&world, CharacterConfig(), Vec3(0, 1, 0)) == BodyStatus::Ok);
    c.Destroy(&world);
    CHECK(world.Stats().bodies == 0);
}

TEST_CASE("Character: a ceiling ends the rise of a jump", "[physics][character]")
{
    Walker w(Vec3(0, 2.0f, 0));
    ChFloor(w.world);
    ChStatic(w.world, Vec3(0, 3.5f, 0), Vec3(5, 0.5f, 5));  // a ceiling whose underside is 3 m above the floor
    w.Run(Vec3(0, 0, 0), 60);
    REQUIRE(w.controller.State().on_ground);
    w.controller.Jump(8.0f);
    w.Run(Vec3(0, 0, 0), 12);                            // reaches the ceiling in about six steps
    CHECK(w.controller.State().vertical_speed <= 0.0f);  // it does not keep the speed it had against the ceiling
    CHECK(w.Position().y < 3.0f);
}

TEST_CASE("Character: a skin width too small to probe the ground is refused", "[physics][character]")
{
    PhysicsWorld world;
    ChFloor(world);
    CharacterController controller;
    CharacterConfig config;
    config.skin_width = 0.0f;
    CHECK(controller.Create(&world, config, Vec3(0, 2, 0)) == BodyStatus::Invalid);
    config.skin_width = 1e-6f;
    CHECK(controller.Create(&world, config, Vec3(0, 2, 0)) == BodyStatus::Invalid);
    config.skin_width = 0.001f;
    CHECK(controller.Create(&world, config, Vec3(0, 2, 0)) == BodyStatus::Ok);
}

TEST_CASE("Character: the pre-step hook runs once per fixed step, before the step", "[physics][character]")
{
    PhysicsWorld world;
    struct Count
    {
        u32 calls = 0;
        f32 dt = 0.0f;
    } count;
    world.SetPreStepHook(
        [](void* user, PhysicsWorld*, f32 dt)
        {
            Count* c = static_cast<Count*>(user);
            ++c->calls;
            c->dt = dt;
        },
        &count);
    CHECK(world.Update(3.0f / 60.0f + 0.001f) == 3);
    CHECK(count.calls == 3);
    CHECK(Abs(count.dt - 1.0f / 60.0f) < 1e-6f);
    world.Step();
    CHECK(count.calls == 4);
    world.SetPreStepHook(nullptr, nullptr);
    world.Step();
    CHECK(count.calls == 4);
}

TEST_CASE("Character: SetHeight keeps the feet, the ground state and the speed", "[physics][character]")
{
    Walker w(Vec3(0, 0.95f, 0));
    ChFloor(w.world);
    w.Run(Vec3(0, 0, 0), 30);
    REQUIRE(w.controller.State().on_ground);
    const f32 feet = w.Position().y - 0.9f;
    CHECK(w.controller.SetHeight(&w.world, 1.0f) == BodyStatus::Ok);
    CHECK(Abs(w.controller.Config().height - 1.0f) < 1e-6f);
    CHECK(Abs((w.Position().y - 0.5f) - feet) < 1e-4f);
    CHECK(w.controller.State().on_ground);
    w.Run(Vec3(0, 0, 0), 10);
    CHECK(w.controller.State().on_ground);
    CHECK(w.controller.SetHeight(&w.world, 0.5f) == BodyStatus::Invalid);  // under twice the radius
    CHECK(w.controller.SetHeight(&w.world, Limits<f32>::QuietNaN()) == BodyStatus::Invalid);
    CHECK(Abs(w.controller.Config().height - 1.0f) < 1e-6f);
    CharacterController none;
    CHECK(none.SetHeight(&w.world, 1.0f) == BodyStatus::StaleId);
}

TEST_CASE("Character: SetHeight refuses to stand up into a ceiling", "[physics][character]")
{
    CharacterConfig config;
    config.height = 1.0f;
    Walker w(Vec3(0, 0.5f, 0), config);
    ChFloor(w.world);
    ChStatic(w.world, Vec3(0, 1.5f, 0), Vec3(20, 0.1f, 20));  // the underside is at 1.4
    w.Run(Vec3(0, 0, 0), 20);
    const Vec3 before = w.Position();
    CHECK(w.controller.SetHeight(&w.world, 1.8f) == BodyStatus::Invalid);
    CHECK(Abs(w.controller.Config().height - 1.0f) < 1e-6f);
    CHECK(w.world.Find(w.controller.BodyHandle()) != nullptr);
    CHECK(Abs(w.Position().y - before.y) < 1e-6f);
    CHECK(w.controller.SetHeight(&w.world, 1.2f) == BodyStatus::Ok);  // 1.2 fits under 1.4
}

TEST_CASE("Character: two moves before a step add up instead of the second overwriting the first",
          "[physics][character]")
{
    Walker w(Vec3(0, 0.95f, 0));
    ChFloor(w.world);
    w.Run(Vec3(0, 0, 0), 20);
    REQUIRE(w.controller.State().on_ground);
    const f32 dt = static_cast<f32>(1.0 / static_cast<f64>(w.world.GetStepConfig().step_hz));
    const Vec3 start = w.Position();
    for (u32 i = 0; i < 30; ++i)
    {
        w.controller.Move(&w.world, Vec3(1, 0, 0), dt);
        w.controller.Move(&w.world, Vec3(1, 0, 0), dt);
        w.world.Step();
    }
    // 60 moves of dt at 1 m/s: one metre (the second move of each step used to replace the first: half a metre).
    CHECK(Abs(w.Position().x - start.x - 1.0f) < 0.02f);
    CHECK(w.controller.State().on_ground);
}

TEST_CASE("Character: a capsule that starts touching the floor or a little inside it can still walk",
          "[physics][character]")
{
    // A capsule 1.8 m tall rests with its centre at 0.9 m: exactly there, and a few millimetres lower.
    for (const f32 height : {0.9f, 0.897f, 0.885f})
    {
        CAPTURE(height);
        Walker w(Vec3(0, height, 0));
        ChFloor(w.world);
        w.Run(Vec3(2, 0, 0), 60);
        CHECK(Abs(w.Position().x - 2.0f) < 0.1f);
        CHECK(w.Position().y > 0.89f);
        CHECK(w.Position().y < 0.93f);
        CHECK(w.controller.State().on_ground);
    }
}

TEST_CASE("CharacterSet: a restore does not leave a later character holding another's body", "[character]")
{
    ecs::World ecs;
    PhysicsWorld physics;
    CharacterSet set(&physics);
    const ecs::Entity first = ecs.Create();
    const ecs::Entity second = ecs.Create();
    ecs.Add(first, ecs::LocalTransform());
    ecs.Add(second, ecs::LocalTransform());

    bytes::ByteWriter world_bytes;
    physics.Snapshot(&world_bytes);
    bytes::ByteWriter set_bytes;
    set.Snapshot(&set_bytes);
    // Made since the snapshot, in the reverse of the order `Recreate` visits them.
    REQUIRE(set.Add(second, CharacterConfig(), Vec3d(3.0, 1.0, 0.0)));
    REQUIRE(set.Add(first, CharacterConfig(), Vec3d(0.0, 1.0, 0.0)));

    REQUIRE(physics.Restore(world_bytes.Bytes()) == SnapshotStatus::Ok);
    REQUIRE(set.Restore(set_bytes.Bytes()));
    CHECK(set.Recreate(ecs) == 2);
    CHECK_FALSE(set.Find(first)->BodyHandle() == set.Find(second)->BodyHandle());
}

TEST_CASE("CharacterController: a rewound state does not continue the move of the run it left", "[character]")
{
    Walker w(Vec3(0, 0.9f, 0));
    w.Run(Vec3(0, 0, 0), 30);
    bytes::ByteWriter kept;
    w.world.Snapshot(&kept);
    const CharacterState state = w.controller.State();
    w.Run(Vec3(2, 0, 0), 1);
    const Vec3 first = w.Position();

    REQUIRE(w.world.Restore(kept.Bytes()) == SnapshotStatus::Ok);
    w.controller.RestoreState(w.controller.BodyHandle(), state);
    w.Run(Vec3(2, 0, 0), 1);
    CHECK(w.Position().x == first.x);
}

TEST_CASE("Kinematic pose snapshot: hostile bytes are refused", "[character]")
{
    const auto bytes_of = [](u64 entity, f64 x, u32 entries)
    {
        bytes::ByteWriter w;
        w.WriteVarint(entries);
        for (u32 i = 0; i < entries; ++i)
        {
            w.WriteU64(entity);
            w.WriteU32(0);
            w.WriteU32(1);
            w.WriteF64(x);
            w.WriteF64(0.0);
            w.WriteF64(0.0);
            for (u32 q = 0; q < 4; ++q)
            {
                w.WriteF32(q == 3 ? 1.0f : 0.0f);
            }
        }
        return w;
    };
    ecs::World ecs;
    const u64 key = ecs.Create().ToU64();
    CHECK(ValidKinematicSnapshot(bytes_of(key, 1.0, 1).Bytes()));
    CHECK_FALSE(ValidKinematicSnapshot(bytes_of(key, 1.0e13, 1).Bytes()));
    CHECK_FALSE(ValidKinematicSnapshot(bytes_of(key, Limits<f64>::QuietNaN(), 1).Bytes()));
    CHECK_FALSE(ValidKinematicSnapshot(bytes_of(key, 1.0, 2).Bytes()));  // the same entity twice
}

TEST_CASE("Kinematic pose snapshot: a kept body moves only its own entity", "[character]")
{
    ecs::World ecs;
    PhysicsWorld physics;
    const ecs::Entity owner = ecs.Create();
    const ecs::Entity other = ecs.Create();
    ecs.Add(owner, ecs::LocalTransform());
    ecs.Add(other, ecs::LocalTransform());
    BodyDesc desc;
    desc.settings.type = BodyType::Kinematic;
    // What a physics snapshot edited by the caller would restore: the body says it is `other`'s.
    desc.entity = other;
    const BodyId id = physics.CreateBody(desc);
    ecs.Add(owner, BodyLink{id});

    for (const ecs::Entity named : {other, owner})
    {
        bytes::ByteWriter w;
        w.WriteVarint(1);
        w.WriteU64(named.ToU64());
        w.WriteU32(id.index);
        w.WriteU32(id.generation);
        w.WriteF64(5.0);
        w.WriteF64(0.0);
        w.WriteF64(0.0);
        for (u32 q = 0; q < 4; ++q)
        {
            w.WriteF32(q == 3 ? 1.0f : 0.0f);
        }
        REQUIRE(RestoreKinematicTransforms(ecs, physics, w.Bytes()));
    }
    CHECK(ecs.Get<ecs::LocalTransform>(other)->position.x == 0.0);
    CHECK(ecs.Get<ecs::LocalTransform>(owner)->position.x == 5.0);
}
