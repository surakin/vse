#pragma once

//! The physics implementation of the particle collision query: a particle's segment is a ray cast into a physics world.

#include "math/vector.h"
#include "particles/particle_collision.h"
#include "physics/query.h"
#include "physics/world.h"
#include "types.h"

namespace vse::particles_physics
{

/// Answers particle segments from a physics world (every collider, the height fields of terrain included).
///
/// The world is borrowed and must outlive the object and not change while a batch is being answered. The segment's
/// start is in single precision (the particles' own), widened for the cast.
///
/// - Thread-safety: thread-compatible; the queries are const and may run on many threads while the world is not
///   stepped.
/// - Ownership: borrows the world.
class PhysicsCollision final : public particles::CollisionWorld
{
public:
    /// Makes the query over `world`.
    ///
    /// - Param world: the physics world; may be null (then nothing is ever hit).
    /// - Param filter: which colliders count; the default is every solid one (no triggers).
    /// - Ownership: borrowed, not kept beyond the object's life.
    explicit PhysicsCollision(const physics::PhysicsWorld* world, const physics::PhysicsQueryFilter& filter = {})
        : world_(world), filter_(filter)
    {
    }

    void Raycast(const particles::CollisionSegment& segment, particles::CollisionHit* hit) const override;

private:
    const physics::PhysicsWorld* world_;
    physics::PhysicsQueryFilter filter_;
};

}  // namespace vse::particles_physics
