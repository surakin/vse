#pragma once

// The whole bake of one tile: triangles in, polygons and detail out.

#include "containers/span.h"
#include "navigation/nav_contours.h"
#include "navigation/nav_detail.h"
#include "navigation/nav_geometry.h"
#include "navigation/nav_polymesh.h"
#include "navigation/nav_regions.h"
#include "navigation/tile_grid.h"
#include "types.h"

namespace vse::nav
{

/// What `BakeTileMesh` is asked to do, beyond the grid and the agent.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: plain data.
struct BakeOptions
{
    RegionMethod region_method = RegionMethod::Watershed;  ///< How the surface is divided.
    u32 min_region_cells = 8;     ///< Islands of fewer cells than this that touch no border are removed.
    u32 merge_region_cells = 20;  ///< Regions of at most this many cells are merged into a neighbour when they can.
    ContourOptions contour;       ///< The contour error and edge limits.
    u32 max_poly_verts = 6;       ///< The most corners of a polygon, 3 to `kMaxPolyVerts`.
    DetailOptions detail;         ///< The detail sampling.
    bool build_detail = true;     ///< Whether the detail mesh is made.
    bool median_filter = false;   ///< Whether single-cell area noise is smoothed before the regions.
    u32 max_spans = kDefaultMaxSpans;  ///< The span budget of the voxel stage.
};

/// The result of baking one tile.
///
/// - Thread-safety: thread-compatible; separate values are independent.
/// - Ownership: owns its meshes.
struct TileMesh
{
    TileCoord tile;     ///< Which tile of the grid this is.
    PolyMesh polys;     ///< The polygons and their neighbours.
    DetailMesh detail;  ///< The detail of each polygon (empty when `build_detail` is off).
};

/// Does the first stages of a bake: the voxels, the filters, the compact field and the erosion by the agent's radius.
/// What it gives is what a later change of area volumes starts from (`BakeTileFromCompact`).
///
/// - Param grid: the tile grid.
/// - Param tile: a coordinate inside the grid.
/// - Param triangles: the geometry.
/// - Param binned: the triangles of this tile, from the grid's bins.
/// - Param agent: a valid agent type.
/// - Param options: valid options.
/// - Param out: receives the field; not null.
/// - Returns: `Ok`, or what `BakeTileMesh` returns for the same stages.
/// - Ownership: nothing is kept.
/// - Fails: as the return says.
Status BakeTileCompact(const TileGrid& grid, TileCoord tile, const TriangleSet& triangles, Span<const u32> binned,
                       const AgentType& agent, const BakeOptions& options, CompactHeightField* out);

/// Does the rest of a bake from an eroded field: it paints the volumes, divides the surface and makes the polygons and
/// the detail. `BakeTileMesh` is `BakeTileCompact` and this, and gives the same bytes.
///
/// - Param grid: the tile grid.
/// - Param tile: the tile the field is of.
/// - Param eroded: a field from `BakeTileCompact`; not changed.
/// - Param volumes: the area volumes to paint, in order.
/// - Param options: the options given to `BakeTileCompact`.
/// - Param out: receives the tile; not null.
/// - Returns: `Ok`, or what `BakeTileMesh` returns for the same stages.
/// - Ownership: nothing is kept.
/// - Fails: as the return says.
Status BakeTileFromCompact(const TileGrid& grid, TileCoord tile, const CompactHeightField& eroded,
                           Span<const AreaVolume> volumes, const BakeOptions& options, TileMesh* out);

/// Bakes one tile: voxelizes the triangles binned to it, filters, packs, erodes by the agent's radius, paints the
/// volumes, divides into regions, traces contours and cuts polygons with their detail. A tile with no walkable surface
/// gives an empty mesh and `Ok`.
///
/// - Param grid: the tile grid; not empty.
/// - Param tile: a tile of the grid.
/// - Param triangles: every triangle of the source, indexed by `binned`.
/// - Param binned: the indices of the triangles that touch the tile (from `BinTriangles`).
/// - Param agent: the agent type the mesh is made for; valid.
/// - Param volumes: area volumes painted after erosion, in order.
/// - Param options: the stage settings.
/// - Param out: receives the mesh; not null; left empty on a failure.
/// - Returns: `Ok`, or the first stage's failure (`InvalidParam`, `Budget`).
/// - Ownership: nothing is kept; the output is written during the call.
/// - Fails: as the return says.
Status BakeTileMesh(const TileGrid& grid, TileCoord tile, const TriangleSet& triangles, Span<const u32> binned,
                    const AgentType& agent, Span<const AreaVolume> volumes, const BakeOptions& options, TileMesh* out);

}  // namespace vse::nav
