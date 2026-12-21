#pragma once

//! The world a particle may hit, as the simulator sees it: a segment goes in, the first thing it touches comes out.
//!
//! The simulator names no physics type: the physics module's implementation lives in `particles_physics`. The analytic
//! set here (planes, spheres and boxes) needs no world at all.

#include "containers/vector.h"
#include "math/vector.h"
#include "particles/particle_types.h"
#include "types.h"

namespace vse::particles
{

/// A segment to test: from where a particle was to where it would be.
///
/// - Thread-safety: thread-compatible plain data.
struct CollisionSegment
{
    Vec3 from = Vec3(0.0f, 0.0f, 0.0f);  ///< The start, in the world.
    Vec3 to = Vec3(0.0f, 0.0f, 0.0f);    ///< The end, in the world.
};

/// What a segment touched first.
///
/// - Thread-safety: thread-compatible plain data.
struct CollisionHit
{
    bool hit = false;                      ///< Whether anything was touched.
    bool inside = false;                   ///< Whether the segment started inside a solid (then `fraction` is 0).
    f32 fraction = 0.0f;                   ///< How far along the segment, 0 to 1.
    Vec3 point = Vec3(0.0f, 0.0f, 0.0f);   ///< The point touched, in the world.
    Vec3 normal = Vec3(0.0f, 1.0f, 0.0f);  ///< The unit normal of the surface there, facing the segment's start.
};

/// Something a particle can hit.
///
/// Every virtual function is inline, so a class that implements it needs nothing from the library's object file.
///
/// A segment that starts inside a solid hits it at fraction 0 with `inside` set. The answers are a function of the
/// segment and the world's state only, so the same world gives the same hits at any thread count.
///
/// - Thread-safety: thread-compatible; `Raycast` and `RaycastBatch` are const and may run on many threads at once while
///   the world does not change.
class CollisionWorld
{
public:
    virtual ~CollisionWorld() = default;

    /// Returns this as the analytic set, or null: what a simulator that needs the solids themselves asks.
    ///
    /// - Ownership: borrowed.
    /// - Fails: null for every other kind of world.
    virtual const class AnalyticCollision* AsAnalytic() const { return nullptr; }

    /// Tests one segment.
    ///
    /// - Param segment: the segment.
    /// - Param hit: receives the answer (`hit` false when nothing is touched); not null.
    /// - Ownership: `hit` is the caller's; nothing is kept.
    /// - Fails: a segment with a non-finite end answers no hit.
    virtual void Raycast(const CollisionSegment& segment, CollisionHit* hit) const = 0;

    /// Tests a batch of segments: `hits[i]` answers `segments[i]`. The default calls `Raycast` in order.
    ///
    /// - Param segments: `count` segments.
    /// - Param count: how many.
    /// - Param hits: `count` answers to fill; not null when `count` is above 0.
    /// - Ownership: borrowed for the call.
    /// - Fails: as `Raycast`.
    virtual void RaycastBatch(const CollisionSegment* segments, u32 count, CollisionHit* hits) const
    {
        for (u32 i = 0; i < count; ++i)
        {
            Raycast(segments[i], &hits[i]);
        }
    }
};

/// A set of solids described by numbers: half spaces, balls and axis-aligned boxes.
///
/// - Thread-safety: thread-compatible; the queries are const.
/// - Ownership: owns its solids.
class AnalyticCollision final : public CollisionWorld
{
public:
    /// The most solids of each kind.
    static constexpr u32 kMaxSolids = 64;

    /// Adds a half space: everything with `dot(normal, x) < offset` is solid.
    ///
    /// - Param normal: the direction out of the solid; any non-zero finite vector (it is normalised).
    /// - Param offset: the plane's distance along the normal.
    /// - Returns: `Ok`, `InvalidParam` for a zero or non-finite input, or `Budget` at `kMaxSolids`.
    /// - Fails: as returned; nothing is added.
    Status AddPlane(const Vec3& normal, f32 offset);

    /// Adds a solid ball.
    ///
    /// - Param centre: its centre.
    /// - Param radius: above 0.
    /// - Returns: as `AddPlane`.
    /// - Fails: as returned.
    Status AddSphere(const Vec3& centre, f32 radius);

    /// Adds a solid axis-aligned box.
    ///
    /// - Param centre: its centre.
    /// - Param half_extent: the half sizes, each above 0.
    /// - Returns: as `AddPlane`.
    /// - Fails: as returned.
    Status AddBox(const Vec3& centre, const Vec3& half_extent);

    void Raycast(const CollisionSegment& segment, CollisionHit* hit) const override;

    const AnalyticCollision* AsAnalytic() const override { return this; }

    /// Returns a number that changes whenever a solid is added.
    ///
    /// - Fails: never.
    u32 Revision() const { return PlaneCount() + SphereCount() + BoxCount(); }

    /// Returns how many half spaces the set holds.
    ///
    /// - Fails: never.
    u32 PlaneCount() const { return static_cast<u32>(planes_.Size()); }
    /// Returns how many balls the set holds.
    ///
    /// - Fails: never.
    u32 SphereCount() const { return static_cast<u32>(spheres_.Size()); }
    /// Returns how many boxes the set holds.
    ///
    /// - Fails: never.
    u32 BoxCount() const { return static_cast<u32>(boxes_.Size()); }

    /// Reads half space `i` (its normal is the unit one the set stores).
    ///
    /// - Param i: below `PlaneCount()`.
    /// - Param normal: receives the unit normal; not null.
    /// - Param offset: receives the offset along it; not null.
    /// - Ownership: the outputs are the caller's.
    /// - Aborts: `i` is out of range or an output is null.
    /// - Fails: never otherwise.
    void GetPlane(u32 i, Vec3* normal, f32* offset) const;
    /// Reads ball `i`.
    ///
    /// - Param i: below `SphereCount()`.
    /// - Param centre: receives the centre; not null.
    /// - Param radius: receives the radius; not null.
    /// - Ownership: the outputs are the caller's.
    /// - Aborts: `i` is out of range or an output is null.
    /// - Fails: never otherwise.
    void GetSphere(u32 i, Vec3* centre, f32* radius) const;
    /// Reads box `i`.
    ///
    /// - Param i: below `BoxCount()`.
    /// - Param centre: receives the centre; not null.
    /// - Param half_extent: receives the half sizes; not null.
    /// - Ownership: the outputs are the caller's.
    /// - Aborts: `i` is out of range or an output is null.
    /// - Fails: never otherwise.
    void GetBox(u32 i, Vec3* centre, Vec3* half_extent) const;

private:
    struct Plane
    {
        Vec3 normal;
        f32 offset;
    };
    struct Sphere
    {
        Vec3 centre;
        f32 radius;
    };
    struct Box
    {
        Vec3 centre;
        Vec3 half;
    };
    Vector<Plane> planes_;
    Vector<Sphere> spheres_;
    Vector<Box> boxes_;
};

}  // namespace vse::particles
