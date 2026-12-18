#pragma once

// The detail mesh of one tile: extra height samples inside each polygon so the surface follows the ground between the
// polygon's corners. The search does not use it; the height query and the debug draw do.

#include "containers/span.h"
#include "containers/vector.h"
#include "navigation/nav_compact.h"
#include "navigation/nav_polymesh.h"
#include "navigation/nav_regions.h"
#include "navigation/status.h"
#include "types.h"

namespace vse::nav
{

/// The most vertices of one polygon's detail (its corners and the samples added).
inline constexpr u32 kMaxDetailVerts = 255;

/// What `DetailMesh::Build` is asked to do.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: plain data.
struct DetailOptions
{
    u32 sample_distance = 6;  ///< The spacing in cells of the heights that are looked at; 1 to 64.
    f32 max_error = 0.25f;    ///< The farthest the mesh may be above or below a sampled height, in metres; 0 to 100.
};

/// A triangle of a polygon's detail: indices into that polygon's detail vertices.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: plain data.
struct DetailTri
{
    u8 a = 0;  ///< The first corner.
    u8 b = 0;  ///< The second corner.
    u8 c = 0;  ///< The third corner.
};

/// Where the detail of one polygon lies in the mesh's tables.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: plain data.
struct DetailPoly
{
    u32 vertex_first = 0;  ///< The first of its vertices in the vertex table.
    u32 vertex_count = 0;  ///< Its vertices: the polygon's corners in order, then the samples added.
    u32 tri_first = 0;     ///< The first of its triangles in the triangle table.
    u32 tri_count = 0;     ///< Its triangles.
};

/// The detail of every polygon of a tile, in world coordinates.
///
/// Each polygon starts as a fan over its corners; the sampled height that is farthest from the surface is added as a
/// vertex (splitting the triangle, or the two triangles beside the edge it lies on) until every sample is within
/// `max_error` or the polygon holds `kMaxDetailVerts` vertices. A polygon that would have more than 4,096 samples is
/// sampled at a wider spacing (doubled until it fits), which bounds the cost of a bake. The edges of a polygon stay
/// straight between its corners, so neighbouring polygons meet without a gap.
///
/// - Thread-safety: thread-compatible; separate meshes are independent.
/// - Ownership: owns its tables.
class DetailMesh
{
public:
    /// Makes an empty mesh.
    ///
    /// - Fails: never.
    DetailMesh() = default;

    /// Builds the detail of every polygon.
    ///
    /// - Param mesh: the polygons; read during the call only.
    /// - Param compact: the field the polygons came from, for the heights; read only.
    /// - Param regions: the regions of `compact`; a polygon samples the spans of its own region.
    /// - Param border_cells: the band cut off the polygons' coordinates.
    /// - Param options: the spacing and the error.
    /// - Param out: receives the mesh; not null; left empty on a failure.
    /// - Returns: `Ok`; `InvalidParam` for options out of range or inputs that do not belong together.
    /// - Ownership: the output is written during the call.
    /// - Fails: as the return says.
    static Status Build(const PolyMesh& mesh, const CompactHeightField& compact, const RegionField& regions,
                        u32 border_cells, const DetailOptions& options, DetailMesh* out);

    /// Returns the number of polygons.
    ///
    /// - Fails: never.
    u32 PolyCount() const { return static_cast<u32>(polys_.Size()); }
    /// Returns the table entry of a polygon.
    ///
    /// - Param poly: below `PolyCount()`.
    /// - Returns: its entry.
    /// - Aborts: `poly` is out of range.
    const DetailPoly& At(u32 poly) const;
    /// Returns the vertices of a polygon's detail.
    ///
    /// - Param poly: the polygon.
    /// - Returns: the world positions, empty for an index out of range.
    /// - Fails: never.
    Span<const Vec3> Vertices(u32 poly) const;
    /// Returns the triangles of a polygon's detail.
    ///
    /// - Param poly: the polygon.
    /// - Returns: indices into `Vertices(poly)`, empty for an index out of range.
    /// - Fails: never.
    Span<const DetailTri> Triangles(u32 poly) const;

    /// Finds the height of the surface of a polygon at a place.
    ///
    /// - Param poly: the polygon.
    /// - Param x: the world X.
    /// - Param z: the world Z.
    /// - Param y: receives the height; not null.
    /// - Returns: true when the place is on or inside one of the polygon's triangles.
    /// - Ownership: `y` is written during the call.
    /// - Fails: returns false for an index out of range.
    bool HeightAt(u32 poly, f32 x, f32 z, f32* y) const;

private:
    Vector<DetailPoly> polys_;
    Vector<Vec3> verts_;
    Vector<DetailTri> tris_;
};

}  // namespace vse::nav
