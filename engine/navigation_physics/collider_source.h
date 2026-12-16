#pragma once

//! Physics colliders as a source of navigation triangles, for hand-made levels: a box, a sphere, a capsule, a convex
//! hull and a triangle mesh become triangles at their world placement. This is the one place that names both the
//! navigation module and the physics module (as `audio_physics` is for audio).
//!
//! The round shapes are cut at 30-degree steps with fixed constants (12 segments around, 6 rings from pole to pole),
//! so the triangles, and with them a baked mesh, are the same on every machine.

#include "containers/vector.h"
#include "math/transform.h"
#include "navigation/nav_geometry.h"
#include "physics/hull.h"
#include "physics/shapes.h"
#include "physics/triangle_mesh.h"

namespace vse::nav_physics
{

/// A collider and where it is in the world.
///
/// - Thread-safety: thread-compatible plain data.
struct PlacedCollider
{
    physics::Shape shape;  ///< The shape, in its own space (centred on the origin, a capsule's axis along Y).
    Transform placement;   ///< Where the shape is in the world: scale, then rotation, then translation.
    nav::AreaId area = nav::kAreaGround;  ///< The area of the shape's surface.
};

/// A list of placed colliders as one navigation source.
///
/// Boxes, spheres, capsules and hulls are cut with their faces outward. A mesh collider keeps its own winding, so a
/// floor that is wound clockwise seen from above is not walkable: wind a hand-made level's meshes counter-clockwise. A
/// mirrored placement (a negative product of the scale) keeps the faces on their side.
///
/// - Thread-safety: thread-compatible.
/// - Ownership: owns the list; borrows the libraries, which must outlive the source.
class ColliderListSource final : public nav::GeometrySource
{
public:
    /// Makes an empty source.
    ///
    /// - Param hulls: the library the hull shapes name; may be null when no hull is added.
    /// - Param meshes: the library the mesh shapes name; may be null when no mesh is added.
    /// - Ownership: the libraries are borrowed.
    ColliderListSource(const physics::HullLibrary* hulls, const physics::MeshLibrary* meshes);

    /// Adds a collider.
    ///
    /// - Param collider: a shape of kind sphere, box, capsule, hull or mesh that passes `Shape::Validate`, with a
    ///   hull or mesh the library holds, a finite placement and an area below `nav::kMaxAreas`.
    /// - Returns: `Ok`, `InvalidParam` for a bad shape, placement or area or an unknown library id, `Unsupported` for a
    ///   compound or a height field (a terrain is a `HeightMapSource`).
    /// - Fails: as the return says; nothing is added.
    nav::Status Add(const PlacedCollider& collider);

    /// Returns the number of colliders.
    ///
    /// - Fails: never.
    u32 Count() const { return static_cast<u32>(colliders_.Size()); }

    /// Returns the box of every collider's triangles.
    ///
    /// - Ownership: the output is written during the call; nothing is kept.
    /// - Fails: `NotFound` for an empty list.
    nav::Status GetBounds(Aabb* out) const override;

    /// Adds the triangles that overlap `bound`: the colliders in order, each one's triangles in the order its shape
    /// defines.
    ///
    /// - Ownership: the output is written during the call; nothing is kept.
    /// - Fails: the statuses of the interface.
    nav::Status Emit(const Aabb& bound, u32 source, nav::TriangleSet* out) const override;

private:
    const physics::HullLibrary* hulls_;
    const physics::MeshLibrary* meshes_;
    Vector<PlacedCollider> colliders_;
};

}  // namespace vse::nav_physics
