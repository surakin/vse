#include "navigation/nav_bake.h"

#include "lang/utility.h"

namespace vse::nav
{

Status BakeTileCompact(const TileGrid& grid, TileCoord tile, const TriangleSet& triangles, Span<const u32> binned,
                       const AgentType& agent, const BakeOptions& options, CompactHeightField* out)
{
    SolidHeightField solid;
    Status s = SolidHeightField::Create(grid, tile, agent, options.max_spans, &solid);
    if (s != Status::Ok)
    {
        return s;
    }
    s = solid.Rasterize(triangles, binned);
    if (s != Status::Ok)
    {
        return s;
    }
    solid.FilterLowHangingObstacles();
    solid.FilterLedges();
    solid.FilterLowHeadroom();
    s = CompactHeightField::Build(solid, out);
    if (s != Status::Ok)
    {
        return s;
    }
    out->ErodeWalkableArea(RadiusCells(agent, grid.Desc().cell_size));
    return Status::Ok;
}

Status BakeTileFromCompact(const TileGrid& grid, TileCoord tile, const CompactHeightField& eroded,
                           Span<const AreaVolume> volumes, const BakeOptions& options, TileMesh* out)
{
    *out = TileMesh();
    CompactHeightField compact;
    eroded.Clone(&compact);
    compact.PaintVolumes(volumes);
    if (options.median_filter)
    {
        compact.MedianFilterAreas();
    }
    Status s = Status::Ok;
    RegionOptions ro;
    ro.method = options.region_method;
    ro.border_cells = grid.Desc().border_cells;
    ro.min_region_cells = options.min_region_cells;
    ro.merge_region_cells = options.merge_region_cells;
    RegionField regions;
    s = RegionField::Build(compact, ro, &regions);
    if (s != Status::Ok)
    {
        return s;
    }
    ContourSet contours;
    s = ContourSet::Build(compact, regions, options.contour, &contours);
    if (s != Status::Ok)
    {
        return s;
    }
    TileMesh mesh;
    mesh.tile = tile;
    s = PolyMesh::Build(contours, compact, grid.Desc().border_cells, options.max_poly_verts, &mesh.polys);
    if (s != Status::Ok)
    {
        return s;
    }
    if (options.build_detail)
    {
        s = DetailMesh::Build(mesh.polys, compact, regions, grid.Desc().border_cells, options.detail, &mesh.detail);
        if (s != Status::Ok)
        {
            return s;
        }
    }
    *out = Move(mesh);
    return Status::Ok;
}

Status BakeTileMesh(const TileGrid& grid, TileCoord tile, const TriangleSet& triangles, Span<const u32> binned,
                    const AgentType& agent, Span<const AreaVolume> volumes, const BakeOptions& options, TileMesh* out)
{
    *out = TileMesh();
    CompactHeightField compact;
    const Status s = BakeTileCompact(grid, tile, triangles, binned, agent, options, &compact);
    if (s != Status::Ok)
    {
        return s;
    }
    return BakeTileFromCompact(grid, tile, compact, volumes, options, out);
}

}  // namespace vse::nav
