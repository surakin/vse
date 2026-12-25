#include "physics/joint_sync.h"

#include "algorithm.h"
#include "containers/vector.h"
#include "ecs/query.h"
#include "physics/snapshot_io.h"
#include "physics/sync.h"

namespace vse::physics
{

namespace
{

struct Found
{
    ecs::Entity entity;
    Joint joint;
    JointLink link;
};

// The body of an entity: an invalid entity is the world (valid, a null body); a body that does not exist yet is not.
bool BodyOf(const ecs::World& ecs, ecs::Entity entity, BodyId* out)
{
    *out = BodyId();
    if (!entity.IsValid())
    {
        return true;
    }
    const BodyLink* link = ecs.Exists(entity) ? ecs.Get<BodyLink>(entity) : nullptr;
    if (link == nullptr)
    {
        return false;
    }
    *out = link->id;
    return true;
}

// Whether the entities a joint names exist (an invalid entity is the world).
bool EntitiesAlive(const ecs::World& ecs, const Joint& joint)
{
    return (!joint.entity_a.IsValid() || ecs.Exists(joint.entity_a)) &&
           (!joint.entity_b.IsValid() || ecs.Exists(joint.entity_b));
}

JointDesc Describe(const PhysicsWorld& physics, const Joint& joint, BodyId a, BodyId b)
{
    JointDesc desc;
    switch (joint.type)
    {
    case JointType::Ball: desc = physics.MakeBallJoint(a, b, joint.point_a); break;
    case JointType::Distance:
        desc = physics.MakeDistanceJoint(a, b, joint.point_a, joint.point_b);
        if (joint.min_length >= 0.0f)
        {
            desc.min_length = joint.min_length;
        }
        if (joint.max_length >= 0.0f)
        {
            desc.max_length = joint.max_length;
        }
        break;
    case JointType::Fixed: desc = physics.MakeFixedJoint(a, b, joint.point_a); break;
    case JointType::Hinge: desc = physics.MakeHingeJoint(a, b, joint.point_a, joint.axis); break;
    }
    desc.hertz = joint.hertz;
    desc.damping_ratio = joint.damping_ratio;
    desc.break_force = joint.break_force;
    desc.break_torque = joint.break_torque;
    desc.collide_connected = joint.collide_connected;
    desc.enable_limit = joint.enable_limit;
    desc.lower_angle = joint.lower_angle;
    desc.upper_angle = joint.upper_angle;
    desc.enable_motor = joint.enable_motor;
    desc.motor_speed = joint.motor_speed;
    desc.max_motor_torque = joint.max_motor_torque;
    return desc;
}

bool SameVec3(const Vec3& a, const Vec3& b)
{
    return a.x == b.x && a.y == b.y && a.z == b.z;
}

// Whether a component still describes the joint that was made from `made`: any field changed makes it again.
bool SameJoint(const Joint& a, const Joint& b)
{
    return a.entity_a == b.entity_a && a.entity_b == b.entity_b && a.type == b.type && SameVec3(a.point_a, b.point_a) &&
           SameVec3(a.point_b, b.point_b) && SameVec3(a.axis, b.axis) && a.min_length == b.min_length &&
           a.max_length == b.max_length && a.hertz == b.hertz && a.damping_ratio == b.damping_ratio &&
           a.break_force == b.break_force && a.break_torque == b.break_torque &&
           a.collide_connected == b.collide_connected && a.enable_limit == b.enable_limit &&
           a.lower_angle == b.lower_angle && a.upper_angle == b.upper_angle && a.enable_motor == b.enable_motor &&
           a.motor_speed == b.motor_speed && a.max_motor_torque == b.max_motor_torque;
}

struct Kept
{
    ecs::Entity entity;
    JointLink link;
};

bool ReadKeptJoints(ByteSpan data, Vector<Kept>* out)
{
    SnapshotIn r(data);
    const u64 count = r.Count(r.Remaining() / 64);  // an entry is longer than that
    for (u64 i = 0; i < count && r.Ok(); ++i)
    {
        Kept k;
        k.entity = ecs::Entity::FromU64(r.U64());
        k.link.id.index = r.U32();
        k.link.id.generation = r.U32();
        Joint& j = k.link.made_from;
        j.entity_a = ecs::Entity::FromU64(r.U64());
        j.entity_b = ecs::Entity::FromU64(r.U64());
        j.type = static_cast<JointType>(r.U8());
        j.point_a = r.V3();
        j.point_b = r.V3();
        j.axis = r.V3();
        j.min_length = r.F32();
        j.max_length = r.F32();
        j.hertz = r.F32();
        j.damping_ratio = r.F32();
        j.break_force = r.F32();
        j.break_torque = r.F32();
        j.collide_connected = r.Bool();
        j.enable_limit = r.Bool();
        j.lower_angle = r.F32();
        j.upper_angle = r.F32();
        j.enable_motor = r.Bool();
        j.motor_speed = r.F32();
        j.max_motor_torque = r.F32();
        if (r.Ok() && j.Validate() != Validation::Ok)
        {
            return false;
        }
        // One joint an entity and one entity a joint: a second would be a joint nothing can remove.
        for (const Kept& other : *out)
        {
            if (other.entity == k.entity || other.link.id == k.link.id)
            {
                return false;
            }
        }
        out->Push(k);
    }
    return r.Ok() && r.Remaining() == 0;
}

}  // namespace

void SnapshotJoints(ecs::World& ecs, bytes::ByteWriter* out)
{
    Vector<Kept> kept;
    ecs.Query<ecs::Read<JointLink>>().ForEach([&](ecs::Entity entity, const JointLink& link)
                                              { kept.Push(Kept{entity, link}); });
    Sort(Span<Kept>(kept.Data(), kept.Size()),
         [](const Kept& x, const Kept& y) { return x.entity.ToU64() < y.entity.ToU64(); });
    SnapshotOut w(out);
    w.Count(kept.Size());
    for (usize i = 0; i < kept.Size(); ++i)
    {
        const Joint& j = kept[i].link.made_from;
        w.U64(kept[i].entity.ToU64());
        w.Id(kept[i].link.id.index, kept[i].link.id.generation);
        w.U64(j.entity_a.ToU64());
        w.U64(j.entity_b.ToU64());
        w.U8(static_cast<u32>(j.type));
        w.V3(j.point_a);
        w.V3(j.point_b);
        w.V3(j.axis);
        w.F32(j.min_length);
        w.F32(j.max_length);
        w.F32(j.hertz);
        w.F32(j.damping_ratio);
        w.F32(j.break_force);
        w.F32(j.break_torque);
        w.Bool(j.collide_connected);
        w.Bool(j.enable_limit);
        w.F32(j.lower_angle);
        w.F32(j.upper_angle);
        w.Bool(j.enable_motor);
        w.F32(j.motor_speed);
        w.F32(j.max_motor_torque);
    }
}

bool ValidJointSnapshot(ByteSpan data)
{
    Vector<Kept> kept;
    return ReadKeptJoints(data, &kept);
}

bool RestoreJoints(ecs::World& ecs, PhysicsWorld& physics, ByteSpan data)
{
    Vector<Kept> kept;
    if (!ReadKeptJoints(data, &kept))
    {
        return false;
    }
    Vector<ecs::Entity> linked;
    ecs.Query<ecs::Read<JointLink>>().ForEach([&](ecs::Entity entity, const JointLink&) { linked.Push(entity); });
    for (usize i = 0; i < linked.Size(); ++i)
    {
        ecs.Remove<JointLink>(linked[i]);
    }
    for (usize i = 0; i < kept.Size(); ++i)
    {
        const Kept& k = kept[i];
        if (physics.FindJoint(k.link.id) == nullptr)
        {
            continue;
        }
        if (!ecs.Exists(k.entity))
        {
            physics.DestroyJoint(k.link.id);  // its holder was destroyed since: nothing could ever remove it
            continue;
        }
        if (Joint* joint = ecs.Get<Joint>(k.entity))
        {
            *joint = k.link.made_from;
        }
        else
        {
            ecs.Add(k.entity, k.link.made_from);
        }
        ecs.Add(k.entity, k.link);
    }
    return true;
}

Validation Joint::Validate() const
{
    if (type != JointType::Ball && type != JointType::Distance && type != JointType::Fixed && type != JointType::Hinge)
    {
        return Validation::UnknownKind;
    }
    // The description the sync would make, with stand-in bodies at the origin: every rule that does not depend on
    // where the bodies are is checked by `JointDesc::Validate` itself.
    const PhysicsWorld empty;
    const BodyId a = entity_a.IsValid() ? BodyId{0, 1} : BodyId();
    const BodyId b = entity_b.IsValid() ? (entity_b == entity_a ? BodyId{0, 1} : BodyId{1, 1}) : BodyId();
    return Describe(empty, *this, a, b).Validate();
}

JointSyncReport SyncJoints(ecs::World& ecs, PhysicsWorld& physics)
{
    JointSyncReport report;
    Vector<Found> found;
    auto with_joint = ecs.Query<ecs::Read<Joint>, ecs::Optional<JointLink>>();
    with_joint.ForEach(
        [&](ecs::Entity entity, const Joint& joint, const JointLink* link)
        {
            Found f;
            f.entity = entity;
            f.joint = joint;
            if (link != nullptr)
            {
                f.link = *link;
            }
            found.Push(f);
        });
    // A link whose `Joint` was removed: its physics joint goes.
    auto link_only = ecs.Query<ecs::Read<JointLink>, ecs::Without<Joint>>();
    link_only.ForEach(
        [&](ecs::Entity entity, const JointLink& link)
        {
            Found f;
            f.entity = entity;
            f.link = link;
            found.Push(f);
        });
    Sort(Span<Found>(found.Data(), found.Size()),
         [](const Found& x, const Found& y)
         {
             return x.entity.index != y.entity.index ? x.entity.index < y.entity.index
                                                     : x.entity.generation < y.entity.generation;
         });
    for (usize i = 0; i < found.Size(); ++i)
    {
        const Found& f = found[i];
        const bool has_joint = ecs.Has<Joint>(f.entity);
        const bool has_link = ecs.Has<JointLink>(f.entity);
        if (has_link)
        {
            const JointRecord* record = physics.FindJoint(f.link.id);
            BodyId a;
            BodyId b;
            const bool ready = has_joint && BodyOf(ecs, f.joint.entity_a, &a) && BodyOf(ecs, f.joint.entity_b, &b);
            const bool same = record != nullptr && ready && record->desc.body_a == a && record->desc.body_b == b &&
                              SameJoint(f.joint, f.link.made_from);
            if (same)
            {
                continue;
            }
            if (record != nullptr && ready && record->desc.body_a == a && record->desc.body_b == b)
            {
                // The component was edited: the joint is made again from it, at the poses the bodies have now.
                physics.DestroyJoint(f.link.id);
                ecs.Remove<JointLink>(f.entity);
                ++report.destroyed;
                ++report.remade;
                BodyStatus remade_status = BodyStatus::Ok;
                const JointId remade = physics.CreateJoint(Describe(physics, f.joint, a, b), &remade_status);
                if (!remade.IsValid())
                {
                    ++report.refused;
                    continue;
                }
                ecs.Add(f.entity, JointLink{remade, f.joint});
                ++report.created;
                continue;
            }
            if (record != nullptr)
            {
                physics.DestroyJoint(f.link.id);
                ++report.destroyed;
            }
            else if (has_joint && (ready || !EntitiesAlive(ecs, f.joint)))
            {
                // Both bodies are there and the joint is not: the step removed it, it broke. It is not made again. A
                // joint whose entity is destroyed is dropped the same way.
                ecs.Remove<Joint>(f.entity);
                ++report.broken;
            }
            // else a body was destroyed while its entity lives (a removed component: its joints went with it): the link
            // goes and the component stays, so the joint is made again when both bodies exist.
            ecs.Remove<JointLink>(f.entity);
            if (!has_joint || record == nullptr)
            {
                continue;
            }
        }
        if (!has_joint)
        {
            continue;
        }
        BodyId a;
        BodyId b;
        if (!BodyOf(ecs, f.joint.entity_a, &a) || !BodyOf(ecs, f.joint.entity_b, &b))
        {
            ++report.pending;
            continue;
        }
        BodyStatus status = BodyStatus::Ok;
        const JointId id = physics.CreateJoint(Describe(physics, f.joint, a, b), &status);
        if (!id.IsValid())
        {
            ++report.refused;
            continue;
        }
        ecs.Add(f.entity, JointLink{id, f.joint});
        ++report.created;
    }
    return report;
}

}  // namespace vse::physics
