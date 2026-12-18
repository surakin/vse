#pragma once

// The polygon mesh of one tile: the contours cut into convex polygons with their neighbours.

#include "containers/span.h"
#include "containers/vector.h"
#include "navigation/nav_compact.h"
#include "navigation/nav_contours.h"
#include "navigation/nav_types.h"
#include "navigation/status.h"
#include "types.h"

namespace vse::nav
{

/// The most corners a polygon may have.
inline constexpr u32 kMaxPolyVerts = 6;

/// The most polygons a tile may hold (a neighbour index keeps one bit for the portal flag).
inline constexpr u32 kMaxTilePolys = 0x7FFF;

/// The most vertices a tile may hold.
inline constexpr u32 kMaxTileVerts = 0xFFFE;

/// The neighbour value of an edge with no polygon across it.
inline constexpr u16 kNoNeighbor = 0xFFFF;

/// Set in the neighbour value of an edge on the tile's border that no polygon of this tile covers; the low bits name
/// the side (0 for -X, 1 for +Z, 2 for +X, 3 for -Z), and the polygon across is in the neighbouring tile.
inline constexpr u16 kPortalFlag = 0x8000;

/// A corner of a polygon: cells of the tile from its low corner (the border is cut off) and voxels of height.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: plain data.
struct PolyVertex
{
    u16 x = 0;  ///< The column coordinate, 0 to the tile's width in cells.
    u16 y = 0;  ///< The height in voxels.
    u16 z = 0;  ///< The row coordinate, 0 to the tile's depth in cells.
};

/// One convex polygon.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: plain data.
struct MeshPoly
{
    u16 verts[kMaxPolyVerts] = {};  ///< The corners, as indices into the mesh's vertices, in winding order.
    u16 neighbors[kMaxPolyVerts] =
        {};          ///< For the edge from corner i to i+1: a polygon index, `kNoNeighbor`, or a portal.
    u8 count = 0;    ///< The number of corners, 3 to `kMaxPolyVerts`.
    u8 area = 0;     ///< The area of the surface.
    u16 flags = 0;   ///< The flags an agent needs to use it (`kFlagWalk` and the like).
    u16 region = 0;  ///< The region of the contour it was cut from.
};

/// The polygons of a tile.
///
/// Corners are shared between polygons (welded when they lie on the same column corner within two voxels of height);
/// two polygons that share an edge list each other as neighbours. Polygons run in contour order (by region id), and
/// in each contour from its triangulation, so the same input gives the same mesh.
///
/// - Thread-safety: thread-compatible; separate meshes are independent.
/// - Ownership: owns its polygons and vertices.
class PolyMesh
{
public:
    /// Makes an empty mesh.
    ///
    /// - Fails: never.
    PolyMesh() = default;

    /// Cuts the contours into convex polygons.
    ///
    /// - Param contours: the contours of `compact`'s regions; read during the call only.
    /// - Param compact: the field the contours were traced in (its size gives the tile's extent); read only.
    /// - Param border_cells: the width of the band around the tile in the field, cut off the coordinates.
    /// - Param max_verts: the most corners of a polygon, 3 to `kMaxPolyVerts`.
    /// - Param out: receives the mesh; not null; left empty on a failure.
    /// - Returns: `Ok`; `InvalidParam` for a band that leaves no tile, a vertex outside the tile or `max_verts` out of
    ///   range; `Budget` for more than `kMaxTilePolys` polygons or `kMaxTileVerts` vertices.
    /// - Ownership: the output is written during the call.
    /// - Fails: as the return says.
    static Status Build(const ContourSet& contours, const CompactHeightField& compact, u32 border_cells, u32 max_verts,
                        PolyMesh* out);

    /// Returns the number of polygons.
    ///
    /// - Fails: never.
    u32 PolyCount() const { return static_cast<u32>(polys_.Size()); }
    /// Returns the number of vertices.
    ///
    /// - Fails: never.
    u32 VertexCount() const { return static_cast<u32>(verts_.Size()); }
    /// Returns the width of the tile in cells.
    ///
    /// - Fails: never.
    u32 TileCellsX() const { return cells_x_; }
    /// Returns the depth of the tile in cells.
    ///
    /// - Fails: never.
    u32 TileCellsZ() const { return cells_z_; }
    /// Returns how many contours could not be cut completely (an outline that touches itself leaves no ear to clip):
    /// the part of such a contour that was cut is in the mesh, the rest of its surface is missing.
    ///
    /// - Fails: never.
    u32 IncompleteContours() const { return incomplete_; }
    /// Returns a polygon.
    ///
    /// - Param index: below `PolyCount()`.
    /// - Returns: the polygon.
    /// - Aborts: `index` is out of range.
    const MeshPoly& At(u32 index) const;
    /// Returns a vertex.
    ///
    /// - Param index: below `VertexCount()`.
    /// - Returns: the vertex.
    /// - Aborts: `index` is out of range.
    const PolyVertex& Vertex(u32 index) const;

private:
    u32 cells_x_ = 0;
    u32 cells_z_ = 0;
    u32 incomplete_ = 0;
    Vector<MeshPoly> polys_;
    Vector<PolyVertex> verts_;
};

}  // namespace vse::nav
