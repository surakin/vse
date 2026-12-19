#include "particles_physics/physics_collision.h"

#include "lang/scalar.h"

namespace vse::particles_physics
{

void PhysicsCollision::Raycast(const particles::CollisionSegment& segment, particles::CollisionHit* hit) const
{
    *hit = particles::CollisionHit();
    if (world_ == nullptr)
    {
        return;
    }
    const Vec3 delta(segment.to.x - segment.from.x, segment.to.y - segment.from.y, segment.to.z - segment.from.z);
    const f32 length = Sqrt(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);
    if (!IsFinite(length) || !(length > 1.0e-9f))
    {
        return;
    }
    const Vec3 direction(delta.x / length, delta.y / length, delta.z / length);
    physics::PhysicsHit found;
    const Vec3d origin(static_cast<f64>(segment.from.x), static_cast<f64>(segment.from.y),
                       static_cast<f64>(segment.from.z));
    if (!physics::RayCast(*world_, origin, direction, length, filter_, &found))
    {
        return;
    }
    hit->hit = true;
    hit->fraction = found.distance / length;
    hit->inside = !(found.distance > 0.0f);
    hit->point = Vec3(static_cast<f32>(found.point.x), static_cast<f32>(found.point.y),
                      static_cast<f32>(found.point.z));
    hit->normal = found.normal;
}

}  // namespace vse::particles_physics
