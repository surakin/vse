// The physics step as an ECS system (Phase 25 Day 390): the fixed-step update and the write-back of the interpolated
// transforms.
#pragma once

#include "bytes/byte_writer.h"
#include "containers/span.h"
#include "ecs/schedule.h"
#include "ecs/world.h"
#include "physics/sync.h"
#include "physics/world.h"
#include "types.h"

namespace vse::physics
{

/// Writes the transform of every dynamic body that has an entity into the entity's `LocalTransform`.
///
/// The value is the blend of the
/// body's last two states by `alpha` (the position and rotation only; the scale is left alone). Kinematic and static
/// bodies are driven by the program, not by the simulation, so they are not written.
///
/// - Param ecs: the ECS world.
/// - Param physics: the physics world.
/// - Param alpha: from 0 to 1, usually `PhysicsWorld::Alpha()`.
/// - Returns: the number of transforms written.
/// - Aborts: called while the ECS world is being iterated.
/// - Fails: an entity that is gone or has no `LocalTransform` is skipped.
u32 WriteBackTransforms(ecs::World& ecs, const PhysicsWorld& physics, f32 alpha);

/// Writes where the entities of the kinematic bodies are: the program moves them, and a move the bodies have not
/// made yet is not in the physics snapshot.
///
/// - Param ecs: the ECS world.
/// - Param physics: the physics world.
/// - Param out: the writer; the bytes are appended.
/// - Ownership: nothing is kept.
/// - Aborts: called while the ECS world is being iterated.
void SnapshotKinematicTransforms(ecs::World& ecs, const PhysicsWorld& physics, bytes::ByteWriter* out);

/// Whether `data` is a whole, well-formed [[SnapshotKinematicTransforms]].
///
/// - Param data: the bytes.
/// - Returns: whether [[RestoreKinematicTransforms]] would accept them.
/// - Fails: returns false, as described.
bool ValidKinematicSnapshot(ByteSpan data);

/// Puts those entities back (position and rotation; the scale is left alone), after a snapshot restore, so that
/// [[DriveKinematicBodies]] moves each body where it was going at the time of the snapshot.
///
/// - Param ecs: the ECS world.
/// - Param physics: the restored physics world; only an entity whose `BodyLink` names the kept body, kinematic in that
/// world, is written.
/// - Param data: the bytes of [[SnapshotKinematicTransforms]].
/// - Returns: false (and nothing changes) when `ValidKinematicSnapshot` refuses them.
/// - Aborts: called while the ECS world is being iterated.
/// - Fails: an entity that is gone or has no `LocalTransform` is skipped.
bool RestoreKinematicTransforms(ecs::World& ecs, const PhysicsWorld& physics, ByteSpan data);

/// Sets the velocity of every kinematic body that has an entity so the next step carries it to the entity's
/// `LocalTransform`.
///
/// This is how a program moves a platform or a door by moving its entity: the speed is the distance (and the small
/// rotation, as an angular velocity) over `dt`, so the body pushes what is in its way and carries what stands on it
/// instead of jumping. A kinematic body whose transform equals its pose gets no change (it stays asleep). Call it
/// before `PhysicsWorld::Update`, once per update, with the update's `dt`; do not call it for a body whose velocity the
/// program sets itself (a character controller's).
///
/// - Param ecs: the ECS world.
/// - Param physics: the physics world.
/// - Param dt: the time the move should take, in seconds, above zero (usually the fixed step).
/// - Returns: the number of bodies whose velocity was set.
/// - Aborts: called while the ECS world is being iterated.
/// - Fails: a non-positive or non-finite `dt` does nothing; an entity that has no body is skipped.
u32 DriveKinematicBodies(ecs::World& ecs, PhysicsWorld& physics, f32 dt);

/// How the step system follows time.
enum class StepMode : u8
{
    Accumulate,  ///< `PhysicsWorld::Update` with the run's time: as many fixed steps as it holds.
    OnePerRun,  ///< Exactly one `PhysicsWorld::Step` a run, for a host whose clock is fixed; the result is written back
                ///< as it is, not blended.
};

/// Makes the system that steps the simulation.
///
/// It calls `PhysicsWorld::Update` on the resource `PhysicsWorld` with the
/// frame's time (`SystemContext::Dt`), and writes the interpolated transforms back to `LocalTransform` of the entities
/// with a `BodyLink`. The declared reads and writes let the scheduler order it against the systems that move kinematic
/// bodies or read the transforms. `SyncBodies` is not part of it: it changes the ECS world's structure, so the host
/// calls it between runs of the schedule.
///
/// - Param mode: how it follows time.
/// - Returns: the system, to add to an `ecs::Schedule`.
/// - Fails: never.
ecs::SystemDesc MakePhysicsStepSystem(StepMode mode = StepMode::Accumulate);

}  // namespace vse::physics
