#include "physics/system.h"

#include "algorithm.h"
#include "containers/vector.h"
#include "physics/check.h"
#include "physics/snapshot_io.h"

#include "ecs/query.h"
#include "ecs/transform.h"

namespace vse::physics
{

namespace
{

bool SameValue(const Vec3& a, const Vec3& b)
{
    return a.x == b.x && a.y == b.y && a.z == b.z;
}

bool SameValue(const Vec3d& a, const Vec3d& b)
{
    return a.x == b.x && a.y == b.y && a.z == b.z;
}

// Writes the interpolated pose of a dynamic body into a transform; true when the transform's value changed (a body
// at rest leaves its transform and its chunk's change stamp alone).
bool WriteOne(const PhysicsWorld& physics, f32 alpha, const BodyLink& link, ecs::LocalTransform& transform)
{
    const Body* body = physics.Find(link.id);
    if (body == nullptr || body->settings.type != BodyType::Dynamic)
    {
        return false;
    }
    Vec3d position;
    Quaternion rotation;
    if (alpha >= 1.0f)
    {
        position = body->position;  // as it is: a blend would move the last bits
        rotation = body->orientation;
    }
    else if (!physics.Interpolated(link.id, alpha, &position, &rotation))
    {
        return false;
    }
    const bool same = SameValue(transform.position, position) && transform.rotation.x == rotation.x &&
                      transform.rotation.y == rotation.y && transform.rotation.z == rotation.z &&
                      transform.rotation.w == rotation.w;
    if (same)
    {
        return false;
    }
    transform.position = position;
    transform.rotation = rotation;
    return true;
}

u32 WriteChunk(const PhysicsWorld& physics, f32 alpha, ecs::ChunkView& view)
{
    const Span<const BodyLink> links = view.Read<BodyLink>();
    const Span<ecs::LocalTransform> transforms = view.Write<ecs::LocalTransform>();
    u32 written = 0;
    for (usize i = 0; i < links.Size(); ++i)
    {
        if (WriteOne(physics, alpha, links[i], transforms[i]))
        {
            ++written;
        }
    }
    if (written > 0)
    {
        view.MarkWritten<ecs::LocalTransform>();
    }
    return written;
}

struct KeptPose
{
    ecs::Entity entity;
    BodyId body;
    Vec3d position;
    Quaternion rotation;
};

// What a kept pose may hold: the snapshot's bytes are the caller's, and are not trusted.
bool PoseInRange(const Vec3d& position, const Quaternion& rotation)
{
    return InsideWorld(position) && SnapshotFinite(rotation);
}

bool ReadKeptPoses(ByteSpan data, Vector<KeptPose>* out)
{
    SnapshotIn r(data);
    const usize count = r.Count(r.Remaining() / 56);  // an entry is 56 bytes
    for (usize i = 0; i < count && r.Ok(); ++i)
    {
        KeptPose k;
        k.entity = ecs::Entity::FromU64(r.U64());
        k.body.index = r.U32();
        k.body.generation = r.U32();
        k.position = r.V3d();
        k.rotation = r.Q();
        // Written in increasing order, so each entity once.
        if (!k.entity.IsValid() || !PoseInRange(k.position, k.rotation) ||
            (!out->Empty() && k.entity.ToU64() <= (*out)[out->Size() - 1].entity.ToU64()))
        {
            return false;
        }
        out->Push(k);
    }
    return r.Ok() && r.Remaining() == 0;
}

}  // namespace

u32 WriteBackTransforms(ecs::World& ecs, const PhysicsWorld& physics, f32 alpha)
{
    u32 written = 0;
    auto query = ecs.Query<ecs::Read<BodyLink>, ecs::LazyWrite<ecs::LocalTransform>>();
    query.ForEachChunk([&](ecs::ChunkView& view) { written += WriteChunk(physics, alpha, view); });
    return written;
}

void SnapshotKinematicTransforms(ecs::World& ecs, const PhysicsWorld& physics, bytes::ByteWriter* out)
{
    Vector<KeptPose> kept;
    ecs.Query<ecs::Read<BodyLink>, ecs::Read<ecs::LocalTransform>>().ForEach(
        [&](ecs::Entity entity, const BodyLink& link, const ecs::LocalTransform& transform)
        {
            const Body* body = physics.Find(link.id);
            // A transform the reader would refuse is left out, so the snapshot can still be restored.
            if (body != nullptr && body->settings.type == BodyType::Kinematic &&
                PoseInRange(transform.position, transform.rotation))
            {
                kept.Push(KeptPose{entity, link.id, transform.position, transform.rotation});
            }
        });
    Sort(Span<KeptPose>(kept.Data(), kept.Size()),
         [](const KeptPose& x, const KeptPose& y) { return x.entity.ToU64() < y.entity.ToU64(); });
    SnapshotOut w(out);
    w.Count(kept.Size());
    for (usize i = 0; i < kept.Size(); ++i)
    {
        w.U64(kept[i].entity.ToU64());
        w.Id(kept[i].body.index, kept[i].body.generation);
        w.V3d(kept[i].position);
        w.Q(kept[i].rotation);
    }
}

bool ValidKinematicSnapshot(ByteSpan data)
{
    Vector<KeptPose> kept;
    return ReadKeptPoses(data, &kept);
}

bool RestoreKinematicTransforms(ecs::World& ecs, const PhysicsWorld& physics, ByteSpan data)
{
    Vector<KeptPose> kept;
    if (!ReadKeptPoses(data, &kept))
    {
        return false;
    }
    for (usize i = 0; i < kept.Size(); ++i)
    {
        const Body* body = physics.Find(kept[i].body);
        // Whose body it is comes from the ECS link, which the bytes cannot change (the restored body's own entity
        // is read from the caller's bytes too): else edited bytes could move any entity.
        const BodyLink* link = ecs.Exists(kept[i].entity) ? ecs.Peek<BodyLink>(kept[i].entity) : nullptr;
        if (body == nullptr || body->settings.type != BodyType::Kinematic || link == nullptr ||
            !(link->id == kept[i].body))
        {
            continue;
        }
        if (ecs::LocalTransform* transform = ecs.Get<ecs::LocalTransform>(kept[i].entity))
        {
            transform->position = kept[i].position;
            transform->rotation = kept[i].rotation;
        }
    }
    return true;
}

u32 DriveKinematicBodies(ecs::World& ecs, PhysicsWorld& physics, f32 dt)
{
    if (!IsFinite(dt) || !(dt > 0.0f))
    {
        return 0;
    }
    u32 driven = 0;
    auto query = ecs.Query<ecs::Read<BodyLink>, ecs::Read<ecs::LocalTransform>>();
    query.ForEach(
        [&](const BodyLink& link, const ecs::LocalTransform& transform)
        {
            const Body* body = physics.Find(link.id);
            if (body == nullptr || body->settings.type != BodyType::Kinematic)
            {
                return;
            }
            Velocity velocity;
            velocity.linear = (transform.position - body->position).Narrow() * (1.0f / dt);
            // The turn from the pose to the target, as an angular velocity (twice the vector part of the quaternion:
            // exact for small turns, which is what one step makes).
            Quaternion turn = transform.rotation * body->orientation.Conjugate();
            if (turn.w < 0.0f)
            {
                turn = Quaternion(-turn.x, -turn.y, -turn.z, -turn.w);
            }
            velocity.angular = Vec3(turn.x, turn.y, turn.z) * (2.0f / dt);
            if (SameValue(velocity.linear, body->linear_velocity) &&
                SameValue(velocity.angular, body->angular_velocity))
            {
                return;
            }
            if (physics.SetVelocity(link.id, velocity) == BodyStatus::Ok)
            {
                ++driven;
            }
        });
    return driven;
}

ecs::SystemDesc MakePhysicsStepSystem(StepMode mode)
{
    return ecs::MakeSystem("physics_step",
                           [mode](ecs::SystemContext& c)
                           {
                               PhysicsWorld& physics = c.Resource<PhysicsWorld>();
                               f32 alpha = 1.0f;  // one step a run: the pose it ended with
                               if (mode == StepMode::OnePerRun)
                               {
                                   physics.Step();
                               }
                               else
                               {
                                   physics.Update(c.Dt());
                                   alpha = physics.Alpha();
                               }
                               auto query = c.Query<ecs::Read<BodyLink>, ecs::LazyWrite<ecs::LocalTransform>>();
                               query.ForEachChunk([&](ecs::ChunkView& view) { WriteChunk(physics, alpha, view); });
                           })
        .Reads<RigidBody, Collider, BodyLink>()
        .Writes<ecs::LocalTransform>()
        .WritesResource<PhysicsWorld>();
}

}  // namespace vse::physics
