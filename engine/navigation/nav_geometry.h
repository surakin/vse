#pragma once

//! What the baker reads: triangles in world space, from every kind of source a level has. A source emits the
//! triangles inside a bound into a `TriangleSet`, which cleans them (a triangle that is not finite or has no area is
//! dropped and counted, never an abort) and refuses a set past its limits. Sources are listed in a `GeometryList`; a
//! triangle is named by its source's position in the list and its index in the source, which is the order every later
//! stage uses, so a bake does not depend on how many threads ran it.
//!
//! The winding is the source's: a triangle faces the side its corners `a, b, c` turn counter-clockwise toward (its
//! normal is `(b - a) x (c - a)`), and the baker walks on the faces whose normal points up.

#include "containers/shared_ptr.h"
#include "containers/vector.h"
#include "math/geometry.h"
#include "math/transform.h"
#include "math/vector.h"
#include "navigation/nav_math.h"
#include "navigation/nav_types.h"
#include "navigation/status.h"
#include "types.h"

#include "renderer/instance_set.h"
#include "renderer/mesh.h"

namespace vse::asset
{
class HeightMapView;
}  // namespace vse::asset

namespace vse::nav
{

/// The most triangles a `TriangleSet` holds by default (about 4 million: 176 MB).
inline constexpr u32 kDefaultMaxTriangles = 1u << 22;

/// The most triangles any `TriangleSet` may be given as its limit.
inline constexpr u32 kMaxTriangleLimit = 1u << 26;

/// The largest coordinate a vertex may have, in metres (1,000 km): a vertex beyond it is a source that is refused,
/// because the bake's integer arithmetic assumes it.
inline constexpr f32 kMaxWorldCoordinate = 1.0e6f;

/// One triangle of a source, in world space.
///
/// - Thread-safety: thread-compatible plain data.
struct SourceTriangle
{
    Vec3 a;                     ///< The first corner.
    Vec3 b;                     ///< The second corner.
    Vec3 c;                     ///< The third corner.
    u32 source = 0;             ///< The position of its source in the `GeometryList`.
    u32 index = 0;              ///< The triangle's index in its source (the order the source emits them in).
    AreaId area = kAreaGround;  ///< The area the source gives the surface this triangle is on.
};

/// What cleaning removed from a `TriangleSet`.
///
/// - Thread-safety: thread-compatible plain data.
struct CleanStats
{
    u32 dropped_non_finite = 0;  ///< Triangles with a corner that is NaN or infinite.
    u32 dropped_degenerate = 0;  ///< Triangles with no area (equal or collinear corners).
};

/// A list of cleaned world-space triangles with a size limit.
///
/// - Thread-safety: thread-compatible.
/// - Ownership: owns the triangles.
class TriangleSet
{
public:
    /// Makes an empty set.
    ///
    /// - Param max_triangles: the most triangles the set holds, 1 to `kMaxTriangleLimit` (clamped).
    /// - Fails: never.
    explicit TriangleSet(u32 max_triangles = kDefaultMaxTriangles);

    /// Adds a triangle unless cleaning drops it.
    ///
    /// - Param a: the first corner.
    /// - Param b: the second corner.
    /// - Param c: the third corner.
    /// - Param area: the area of the surface.
    /// - Param source: the source's position in the list.
    /// - Param index: the triangle's index in its source.
    /// - Returns: `Ok` when the triangle was added or dropped by cleaning (see `Stats`), `InvalidParam` when a finite
    ///   corner is beyond `kMaxWorldCoordinate` or the area is not below `kMaxAreas`, `Budget` when the set is full.
    /// - Fails: `InvalidParam` and `Budget` as above; nothing is added.
    Status Add(const Vec3& a, const Vec3& b, const Vec3& c, AreaId area, u32 source, u32 index);

    /// Returns the number of triangles.
    ///
    /// - Fails: never.
    u32 Count() const { return static_cast<u32>(triangles_.Size()); }

    /// Returns a triangle.
    ///
    /// - Param i: below `Count()`.
    /// - Aborts: `i` is not below `Count()`.
    const SourceTriangle& At(u32 i) const;

    /// Returns the limit.
    ///
    /// - Fails: never.
    u32 Limit() const { return limit_; }

    /// Returns what cleaning dropped.
    ///
    /// - Fails: never.
    const CleanStats& Stats() const { return stats_; }

    /// Empties the set and resets the counts, keeping the limit.
    ///
    /// - Fails: never.
    void Clear();

private:
    Vector<SourceTriangle> triangles_;
    CleanStats stats_;
    u32 limit_;
};

/// A source of triangles: a mesh, a terrain, a set of instances, a list of colliders.
///
/// - Thread-safety: thread-compatible. `Emit` and `GetBounds` are const and may be called from several threads when
///   nothing changes the data the source reads.
/// - Ownership: a height map source borrows the view it reads, which must outlive it; the others share what they read.
class GeometrySource
{
public:
    virtual ~GeometrySource() = default;

    /// Returns the box that holds every triangle of the source.
    ///
    /// - Param out: receives the box; not null.
    /// - Returns: `Ok`; `NotFound` when the source holds nothing (a list skips such a source); `InvalidParam` when it
    ///   cannot give one (a vertex that is not finite).
    /// - Ownership: the output is written during the call; nothing is kept.
    /// - Fails: `NotFound` and `InvalidParam` as above.
    virtual Status GetBounds(Aabb* out) const = 0;

    /// Adds to `out` the triangles whose box overlaps `bound`, in the source's own order (ascending index).
    ///
    /// - Param bound: the region of interest in world space.
    /// - Param source: the position of this source in the list, stored in each triangle.
    /// - Param out: the set to add to; not null.
    /// - Returns: `Ok`, `Budget` when `out` is full, `InvalidParam` for a vertex beyond `kMaxWorldCoordinate` or an
    /// area
    ///   out of range, `Unsupported` for a topology or shape the source cannot read.
    /// - Ownership: the output is written during the call; nothing is kept.
    /// - Fails: as the return says; what was added before stays in `out`.
    virtual Status Emit(const Aabb& bound, u32 source, TriangleSet* out) const = 0;
};

/// A triangle mesh at a transform. Reads triangle lists only.
///
/// - Thread-safety: thread-compatible.
/// - Ownership: shares the mesh.
class MeshSource final : public GeometrySource
{
public:
    /// Makes a source.
    ///
    /// - Param mesh: the mesh; a null pointer makes a source that refuses everything.
    /// - Param placement: where the mesh is in the world (scale, then rotation, then translation).
    /// - Param area: the area of the mesh's surfaces.
    /// - Ownership: shares the mesh.
    MeshSource(const renderer::MeshDataConstPtr& mesh, const Transform& placement, AreaId area = kAreaGround);

    /// Returns the box of the transformed mesh.
    ///
    /// - Ownership: the output is written during the call; nothing is kept.
    /// - Fails: `InvalidParam` for an empty mesh or a placement that is not finite.
    Status GetBounds(Aabb* out) const override;

    /// Adds the mesh's triangles that overlap `bound`.
    ///
    /// - Ownership: the output is written during the call; nothing is kept.
    /// - Fails: `Unsupported` for a strip or a line topology; the statuses of the interface.
    Status Emit(const Aabb& bound, u32 source, TriangleSet* out) const override;

private:
    renderer::MeshDataConstPtr mesh_;
    Transform placement_;
    AreaId area_;
};

/// A height map (the terrain's `HGHT` data) read in place: the same two triangles per cell as the renderer and the
/// height-field collider, so the drawn terrain, the physics surface and the navigation surface are one set of samples.
///
/// - Thread-safety: thread-compatible.
/// - Ownership: borrows the view.
class HeightMapSource final : public GeometrySource
{
public:
    /// Makes a source.
    ///
    /// - Param map: an opened height map; not null; it must outlive the source.
    /// - Param origin: the world position of the first sample (its height is added to the sample heights).
    /// - Param area: the area of the surface.
    /// - Ownership: `map` is borrowed.
    HeightMapSource(const asset::HeightMapView* map, const Vec3& origin, AreaId area = kAreaGround);

    /// Returns the box of the terrain.
    ///
    /// - Ownership: the output is written during the call; nothing is kept.
    /// - Fails: `InvalidParam` for an empty map.
    Status GetBounds(Aabb* out) const override;

    /// Adds the triangles of the cells that overlap `bound`; each cell is two triangles (index `2 * cell` and
    /// `2 * cell + 1`, cells numbered by rows from z = 0), cut from its minimum corner to its maximum corner.
    ///
    /// - Ownership: the output is written during the call; nothing is kept.
    /// - Fails: the statuses of the interface.
    Status Emit(const Aabb& bound, u32 source, TriangleSet* out) const override;

private:
    const asset::HeightMapView* map_;
    Vec3 origin_;
    AreaId area_;
};

/// A set of instances of one mesh: each instance's transform places a copy, emitted one after the other (never one
/// entity each).
///
/// - Thread-safety: thread-compatible.
/// - Ownership: shares the set and the mesh.
class InstanceSetSource final : public GeometrySource
{
public:
    /// Makes a source.
    ///
    /// - Param set: the instances; a null pointer makes a source that refuses everything.
    /// - Param mesh: the mesh each instance is a copy of; null likewise.
    /// - Param area: the area of the surfaces.
    /// - Ownership: shares the set and the mesh.
    InstanceSetSource(const renderer::InstanceSetConstPtr& set, const renderer::MeshDataConstPtr& mesh,
                      AreaId area = kAreaGround);

    /// Returns the box of every instance's mesh.
    ///
    /// - Ownership: the output is written during the call; nothing is kept.
    /// - Fails: `InvalidParam` for an empty set or mesh.
    Status GetBounds(Aabb* out) const override;

    /// Adds the triangles of the instances whose box overlaps `bound`; instance `n` in chunk order contributes
    /// triangles `n * mesh triangles` onward.
    ///
    /// - Ownership: the output is written during the call; nothing is kept.
    /// - Fails: `Unsupported` for a strip or a line topology; the statuses of the interface.
    Status Emit(const Aabb& bound, u32 source, TriangleSet* out) const override;

private:
    renderer::InstanceSetConstPtr set_;
    renderer::MeshDataConstPtr mesh_;
    AreaId area_;
};

/// The sources of a level in a fixed order. A source's position is its id in every `SourceTriangle`.
///
/// - Thread-safety: thread-compatible.
/// - Ownership: borrows the sources; they must outlive the list.
class GeometryList
{
public:
    /// Appends a source.
    ///
    /// - Param source: not null; it must outlive the list.
    /// - Returns: `Ok`, or `InvalidParam` for null.
    /// - Ownership: borrowed.
    Status Add(const GeometrySource* source);

    /// Returns the number of sources.
    ///
    /// - Fails: never.
    u32 Count() const { return static_cast<u32>(sources_.Size()); }

    /// Returns the box of all the sources.
    ///
    /// - Param out: receives the box; not null.
    /// - Returns: `Ok`, `NotFound` for an empty list, or a source's failure.
    /// - Ownership: the output is written during the call; nothing is kept.
    /// - Fails: as the return says.
    Status GetBounds(Aabb* out) const;

    /// Emits every source's triangles that overlap `bound` into `out`, source by source in list order.
    ///
    /// - Param bound: the region of interest.
    /// - Param out: the set to add to; not null.
    /// - Returns: `Ok` or the first source's failure (the triangles added so far stay).
    /// - Ownership: the output is written during the call; nothing is kept.
    /// - Fails: as the return says.
    Status Emit(const Aabb& bound, TriangleSet* out) const;

private:
    Vector<const GeometrySource*> sources_;
};

}  // namespace vse::nav
