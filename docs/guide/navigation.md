# Navigation: walking through a world

Status: written. Tutorials: [Making a Level Walkable](../tutorials/making-a-level-walkable.md), [A Crowd That Does Not Collide](../tutorials/a-crowd-that-does-not-collide.md), [Doors and Moving Crates](../tutorials/doors-and-moving-crates.md).

**Audience:** engine programmers who make something walk from here to there, and tool authors who bake a level for it. Read [Math](foundation-math.md)
first.

The navigation module (`engine/navigation`, namespace `nav`) is the one place that knows where agents can walk. A level is baked offline into a mesh of
convex polygons; queries find routes over it; agents follow the routes and avoid each other. No game writes a private A\* or a "walk to" scan. Design and the
numbers that chose it: `docs/superpowers/specs/2026-12-16-navigation-design.md`.

The module runs on the CPU only and is deterministic: the baked bytes and the paths are the same at any thread count and on every platform the design names
(Linux, Windows, macOS x86-64). It uses `+ - * / Sqrt`, integer arithmetic and fixed orders in the baker and the queries, so a replay or a lockstep game can
rely on a path.

## The mental model

Think of four layers, each built on the one before:

1. **The bake** turns a level's triangles into a *navigation mesh* for one size of agent: the ground it can stand on, as convex polygons, with the cells near walls and ledges cut away by the agent's radius. It runs offline (the minter writes a blob) or in memory, a tile at a time, and the same input gives the same bytes anywhere.
2. **The mesh and its queries** answer "where can I stand near here?" and "how do I get from there to there?". A route is a *corridor* of polygons; the *funnel* pulls it tight into corner points. A polygon is named by a generational reference, so a tile that was rebaked makes old references fail with `Stale` instead of reading freed memory.
3. **The crowd** gives each agent a goal and steps all of them: routes through the path service (sliced over frames, within a budget), following, then avoidance, in a fixed order, so the world is the same at any thread count.
4. **A changing world** is handled by the *tile cache* (obstacles rebake the tiles they touch), *off-mesh links* (jumps, ladders and doors, switched on and off) and *streaming* (tiles loaded and dropped as the player moves).

A game rarely meets all four. A level with no moving parts needs the bake and a query; a crowd needs a mesh and `Crowd`; a script-driven world uses the ECS components and `NavSystem` and never names the rest.

## Troubleshooting

- **`FindNearestPoly` says `NotFound`.** The point is farther from the mesh than the extents you gave, or on ground the agent's size cannot reach. Widen the extents, or draw the mesh (`DebugDraw`) and look.
- **`FindPath` says `PartialPath`.** The goal is on another island: a gap, a locked link or an obstacle separates it. `NavMesh::Connected` asks the question without a search.
- **`OutOfNodes`.** The search ran out of budget or pool before it finished. Raise `SetBudget` or the pool, or give the query a `CoarseGraph` for long routes.
- **An agent ends `Blocked`.** No route reaches its goal, or it made no headway after a new search; a crush at a doorway does it too. The state is reported, not hidden: choose a new goal.
- **`Stale` after a rebake.** A reference into a replaced tile. Find the polygon again from a position.
- **An agent stops at a doorway the mesh shows as open.** The door is narrower than the agent's diameter, so the bake closed it; a wider door or a smaller agent type fixes it.

## Statuses

Every call that can fail returns a `nav::Status` (`navigation/status.h`) and never aborts on a bad number, a stale reference or a damaged blob. `Ok` is the
only success; `InvalidParam`, `OutOfNodes`, `PartialPath`, `Stale`, `Corrupt`, `Unsupported`, `NotFound` and `Budget` say what went wrong. The numbers are
stored and sent: they are never renumbered. `nav::StatusName` gives a name for a log line.

## References

A place on the mesh is named by a **generational reference** (`navigation/refs.h`):

| Type | Names | Packed as |
|---|---|---|
| `TileRef` | a tile of the mesh | salt (16 bits), tile index (24 bits) |
| `PolyRef` | a polygon | salt (16 bits), tile index (24 bits), polygon index (24 bits) |
| `NodeRef` | a node of one running search | run (32 bits), node index (32 bits) |

A tile's **salt** starts at 1 and changes each time the tile is replaced or removed, so a reference into a replaced tile compares unequal to the new one and a
query that is given it answers `Stale`; it never reads whatever took the old tile's place. The all-zero value is the null reference. References order by value, so a
sorted list of them has one answer on every machine. `Make` returns `InvalidParam` for a field out of range and leaves the output null.

## Agents, areas and filters

`nav::AgentType` (`navigation/nav_types.h`) is the shape of a walker: radius, height, the tallest step it climbs, the steepest slope it walks and how far it
drops. `nav::Validate` states what is accepted (a finite radius from 1 cm to 100 m, a height from 5 cm to 1 km, a climb up to the height, a slope below
90 degrees). A mesh is baked for each agent type it serves, at most eight (`kMaxAgentTypes`). `nav::WalkableCosine` turns the slope into the cosine a bake
compares a triangle's normal with, computed once with `Cos` (libm as it is, as in physics): a triangle exactly at the slope limit may fall either side on two machines, and the baker's other stages use integers.

An **area** (`nav::AreaId`, 0 to 63) is a kind of ground. Area 0 is not walkable and never appears in a mesh; `kAreaGround`, `kAreaWater`, `kAreaRoad`,
`kAreaDoor` and `kAreaJump` are the engine's; ids from `kFirstUserArea` are the game's. A polygon also carries 16 **flags** (`kFlagWalk`, `kFlagSwim`,
`kFlagDoor`, `kFlagJump`, `kFlagDisabled`, and eight bits from `kFlagUser` for the game).

A `nav::Filter` says what a query may cross and what it costs: a polygon is used when it has an included flag and no excluded one (`Passes`), and each area
has a cost per metre (`SetAreaCost`, `AreaCost`; costs are finite and positive, one by default). The filter names the agent type whose mesh the query uses.
`MinAreaCost` is what the search divides its heuristic by so that a cheap road cannot make the search inadmissible.

## Geometry on the ground plane

`navigation/nav_math.h` holds the small geometry the baker and the queries share. The navigation surface is read in the XZ plane (Y is up), so the `XZ`
functions ignore the height: twice the signed triangle and polygon area (`TriangleArea2XZ`, `PolygonArea2XZ`), point in polygon (any polygon, and a convex form that counts the boundary), the closest
point on a segment and on a triangle, and segment intersection. Each takes finite numbers; a function that can fail returns `InvalidParam` and leaves its output
alone, and a predicate answers false for a number that is not finite.

## Geometry sources

The baker reads triangles in world space (`navigation/nav_geometry.h`). A `nav::GeometrySource` emits the triangles that overlap a bound into a
`nav::TriangleSet`; a `nav::GeometryList` holds a level's sources in a fixed order, and a triangle is named by its source's place in the list and its index in
the source, which is the order every later stage uses.

| Source | Reads | Notes |
|---|---|---|
| `MeshSource` | a `renderer::MeshData` triangle list at a `Transform` | strips and lines are `Unsupported` |
| `HeightMapSource` | an opened `asset::HeightMapView` at an origin | the same two triangles per cell, cut from the minimum corner to the maximum corner, as the renderer and the height-field collider cut them, so the drawn terrain, the physics surface and the navigation surface are one set of samples; only the cells the bound touches are read |
| `InstanceSetSource` | a `renderer::InstanceSet` and the mesh each instance copies | one copy after another in chunk order; never an entity each |
| `nav_physics::ColliderListSource` | physics colliders (box, sphere, capsule, hull, mesh) at their placements | in `navigation_physics/collider_source.h`; the round shapes are cut at 30-degree steps with fixed constants, so the triangles are the same on every machine; a compound or a height field is `Unsupported` |

A triangle faces the side its corners turn counter-clockwise toward (its normal is `(b - a) x (c - a)`); the baker walks on faces whose normal points up.

A `TriangleSet` cleans what it is given: a triangle with a corner that is not finite, or with no area, is dropped and counted (`Stats`), never an abort. A finite
corner beyond `kMaxWorldCoordinate` (1,000 km) or an area out of range is refused with `InvalidParam`, and a set that is full answers `Budget` (the limit is
`kDefaultMaxTriangles` unless the caller chooses another, up to `kMaxTriangleLimit`). A source borrows what it reads; that must outlive it.

## The tile grid

A world is cut into square tiles of `tile_cells` voxels (`nav::TileGrid::Create`, `navigation/tile_grid.h`), starting at the minimum corner of the world box. A tile's
**build bounds** reach `border_cells` voxels past it on every side, so the two tiles on either side of an edge read the same geometry there and agree on it. The sizes
are in `TileGridDesc` (defaults: 0.3 m voxels, 64 voxels a tile, a 5-voxel border); a world that needs more than 65,535 tiles on a side or 16 million tiles in all is
`Budget`. `TilesTouching(box)` lists the tiles whose build bounds a box overlaps, rows first: the tiles to rebuild when something inside the box changes.

`nav::BinTriangles` sorts a `TriangleSet` into the tiles whose build bounds the triangles' boxes overlap; a triangle that reaches several tiles is in each. Inside a
tile the triangles run by source, then index. The work is cut into fixed blocks of 4,096 triangles that each write their own list and the lists are joined in block
order, so the bins are the same on one thread, on sixteen and with no scheduler at all.

## The solid height field

`nav::SolidHeightField` (`navigation/nav_voxel.h`) is the first stage of a bake: one tile's triangles as runs of solid voxels per column, with the surfaces an agent can stand on marked.

- **Quantisation.** A vertex is rounded once to the nearest 1/16 of a cell (`kVoxelSubsteps`) on the ground plane and 1/16 of a cell height upward, counted from the *grid's* origin in double precision with `-`, `/` and floor only. Because the lattice belongs to the grid and not to the tile, a tile of 24 columns and a tile of 16 columns round a vertex the same way, and the same level gives the same spans in every column they share.
- **Clipping.** A triangle is cut against the cell columns by integer interpolation that rounds toward minus infinity (`i64`, a coordinate may be at most 2^30 sub-steps from the field: `InvalidParam` past it). A column's span runs from the floor of the lowest cut corner to the ceiling of the highest, at least one voxel. A triangle that ends exactly on a cell line does not reach the next column; a vertical one on a line belongs to the column on its far side.
- **Spans.** Spans that touch or overlap in a column merge into one from the lowest bottom to the highest top. The merged area is the larger of the two when the tops are within the agent's climb, else that of the higher top; so two areas painted on the same floor give the larger, whichever came first.
- **Walkable.** A triangle faces up within the agent's slope when `ny > 0` and `ny^2 >= cos^2 * |n|^2` (the cosine is computed once per bake); it keeps the area of its source. Every other triangle fills voxels and has `kAreaNotWalkable`. This test uses `+ - *` and comparisons only.
- **Filters**, in this order: `FilterLowHangingObstacles` (a solid span right above a walkable one and no more than the climb higher becomes walkable: a curb, a stair edge), `FilterLedges` (a span with a neighbour column that drops by more than the climb, or whose reachable neighbours differ by more than the climb, loses its mark; the field's own edge counts as a drop, so the border of a tile is always cut) and `FilterLowHeadroom` (less than the agent's height of air above).
- **Limits.** A field holds at most `max_spans` spans (`kDefaultMaxSpans`), refused with `Budget` past it; a world taller than 65,535 voxels is `Budget` when the field is made. `Dump` writes `x z: [min,max)area ...` per column for tests.

## The compact height field

`nav::CompactHeightField` (`navigation/nav_compact.h`) packs the walkable spans of a solid field by column (rows first, spans bottom up; at most `kMaxLayers` a column) and links them.

- **Links.** Two spans in neighbouring columns (directions 0 to 3 are -X, +Z, +X, -Z) are linked when the opening between them is at least the agent's height and their floors differ by no more than its climb; a span links to the first span of the neighbour column that qualifies. A span's `y` is the height of its floor (the top of the solid span below, so a floor drawn at 1 m with 0.25 m voxels is at 5), `height` the free voxels above it.
- **Erosion.** `BorderDistances` gives every span its distance to the nearest edge of the walkable surface (a span with a missing link or a neighbour that is not walkable is the edge, distance 0) by the two-pass chamfer in integers: 2 for a step along a column, 3 for a diagonal one, saturating at 255. `ErodeWalkableArea(radius_cells)` clears every span closer than twice the radius in cells; `RadiusCells` rounds the agent's radius up. The edge of the field counts as an edge, which is why a tile is built with a border of the radius plus three cells.
- **Volumes.** `MakeBoxVolume`, `MakeCylinderVolume` and `MakePolygonVolume` (convex, 3 to 16 corners, either winding) describe a region and an area. `PaintVolumes` applies a list in order, so a later volume overwrites an earlier one; a span is inside when the middle of its column and its floor height are. A span that is not walkable (never was, or was eroded) is never painted back to life. Paint no-go volumes before erosion when they should widen by the radius, after when they should not.
- **Median filter.** `MedianFilterAreas` replaces each walkable span's area with the median of the nine areas around it (a missing or non-walkable neighbour counts as the span's own), which removes a single odd cell and keeps the middle of a block.

## Regions

`nav::RegionField::Build` (`navigation/nav_regions.h`) divides the walkable surface of a compact field into numbered regions that the contour stage turns into polygons. Ids run 1 to `RegionCount()` in scan order, so they are the same on every run; 0 is a span in no region (not walkable).

- **Methods.** `RegionMethod::Watershed` (the default) smooths the distance field of the open space and grows regions from its peaks downward, level by level, a ring at a time: round regions, short fat polygons. `RegionMethod::Monotone` sweeps rows and gives long thin regions on open ground, but needs no distance field and bakes faster. Both keep spans of different areas apart.
- **Border band.** `RegionOptions::border_cells` columns around the field are painted with ids 1 to 4 (-X, +X, -Z, +Z; later bands win the corners) plus `kBorderRegion`; `IsBorderRegion` tells them apart. No region grows into the band, and a region that touches it is never removed for being small, since its size cannot be known from one tile.
- **Filtering and merging.** A connected group of regions with fewer than `min_region_cells` spans that touches no band is removed. A region with at most `merge_region_cells` spans (or one that touches no wall or drop) joins its smallest neighbour of the same area when the two share one stretch of border and no column; a ring therefore stays in two or more pieces.
- **Layers.** Regions that share a column (a bridge over a road, a floor over a floor) are in different layers; a region joins the lowest layer of a neighbour that holds nothing over it, or opens a new one. `LayerOf` and `LayerCount` give them; a tile holds at most `kMaxRegionLayers`. `Build` returns `Budget` for more than `kMaxRegions` regions or that many layers.
- **Threads.** A tile is built by one job; the result does not depend on the number of threads, and separate fields are independent.

## Contours

`nav::ContourSet::Build` (`navigation/nav_contours.h`) traces the outline of every region along the cell edges and simplifies it. Vertices are cell corners: X and Z in cells from the field's first column, Y in voxels (the highest floor of the four cells around the corner). Contours are listed by region id; the loop of an outline winds one way (positive `x*z` cross sum) and a hole the other. A region whose outline falls below three corners has no contour, which a one-cell region does at the default error.

- **Neighbours.** Each vertex's `flags` low 16 bits name the region across the edge to the next vertex (0 for a wall or a drop, a border id for the tile band); `kContourAreaBorder` marks an edge between two areas and `kContourBorderVertex` a corner where band regions meet interior ones. A vertex is kept wherever the neighbour changes, so two regions list the same corners along their common edge.
- **Simplification.** Edges against walls and between areas are cut at the raw corner farthest from the chord while it is more than `max_error` cells away (the test is in integers, the error rounded to sixteenths of a cell); edges against another region stay straight. Walls longer than `max_edge_cells` are split at the middle of the raw run, rounded the same way from either end.
- **Holes.** A region that surrounds a hole gets one loop: the hole is joined to the outline by the shortest diagonal that crosses nothing (ties by vertex index), repeating the two ends of the bridge.
- **Tile borders.** The band's regions are not traced, so a region meeting the band has portal edges along it, and a footprint end on the tile line is a vertex whichever tile it is seen from.

## Polygons, detail and the whole bake

`nav::PolyMesh::Build` (`navigation/nav_polymesh.h`) cuts the contours into convex polygons of up to `kMaxPolyVerts` corners: each contour is triangulated by ear clipping (the shortest diagonal first, a looser test when the outline touches itself), the triangles are merged across the longest shared edge while the result stays strictly convex, and corners are welded when they lie on the same column corner within two voxels of height. Corners are in cells of the tile (the border band is cut off) and voxels. A tile holds at most `kMaxTilePolys` polygons and `kMaxTileVerts` corners (`Budget` past them).

- **Neighbours.** `MeshPoly::neighbors[i]` is the polygon across the edge from corner i to i+1, `kNoNeighbor`, or `kPortalFlag` plus a side (0 for -X, 1 for +Z, 2 for +X, 3 for -Z) for an edge on the tile's border: the polygon across is in the next tile. Two polygons that list each other share the same two corners reversed. Polygons of different regions are neighbours where their contours share corners.
- **Flags.** A polygon's flags come from its area: swimming for water, walking and door for doors, walking and jump for jump ground, walking for everything else. The region id it was cut from is kept.
- **Detail.** `nav::DetailMesh::Build` (`navigation/nav_detail.h`) starts each polygon as a fan and adds the sampled ground height farthest from the surface (cell centres every `sample_distance` cells, inside the polygon, of the polygon's own region) while it is more than `max_error` away, splitting the triangle (or the two on an edge). A polygon's edges stay straight between its corners, so neighbours meet without a gap. `HeightAt` reads the surface at a world place. The search does not use the detail.
- **The whole bake.** `nav::BakeTileMesh` (`navigation/nav_bake.h`) runs the stages for one tile: voxelize the binned triangles, the three filters, pack, erode by the agent's radius, paint the volumes, optional median filter, regions, contours, polygons, detail. The result is a `TileMesh` of the tile coordinate, the polygons and the detail; the same input gives the same mesh at any thread count, since a tile is one job.

## The navigation blob and the minter

A baked level is an asset: `asset::types::kNavMesh` (`NAVM`), written by `nav::WriteBlob` (`navigation/nav_blob.h`) and opened by `nav::NavBlobView::Open`. The blob holds the grid (cell size and height, tile cells, border cells, the world's minimum corner and top, the tile counts), 1 to 8 agent types (a name of up to 15 characters and the shape), a tile directory sorted by agent, row and column (each tile's offset, size and checksum) and the tile payloads (polygons, vertices and detail, all by offsets and indices, never pointers, 8-byte aligned). `WriteBlob` sorts the tiles itself, so the same tiles give the same bytes in any order and at any thread count; it refuses a tile the reader would refuse.

`Open` never trusts the bytes: it checks the container, every header value, the agent shapes, the directory order and bounds, each tile's checksum and then each tile's contents (counts, vertex bounds, areas, convexity and winding, neighbours that list each other back across the same edge, portal sides, detail ranges and triangle indices). A blob of another type or an older version is `Unsupported`, anything else that fails a check is `Corrupt`, and no input aborts. The view shares the buffer (`SharedBytesPtr`) and reads tiles in place: `FindTile(agent, tile)`, then `Tile(index)` gives a `NavTileView` that decodes from the bytes.

`asset_mint bake-nav SOURCE.nav.src OUTPUT.blob [--target=N]` bakes a level from a text source: `id`, optional `cell_size`, `cell_height`, `tile_cells`, `border_cells`, one to eight `agent NAME RADIUS HEIGHT CLIMB SLOPE DROP` lines, geometry (`terrain FILE X Y Z` for a height map blob next to the source, `box MINX MINY MINZ MAXX MAXY MAXZ` for a solid box, each with an optional `area N`) and `volume box ...` or `volume cylinder CX CZ RADIUS Y0 Y1 area N` area volumes. The same source gives the same bytes. Geometry from mesh blobs and the project's pack flow are not wired yet.

## Debug drawing and the blob tools

`nav::DebugDraw` (`navigation/nav_debug.h`) appends `spatial::DebugLine`s (two points and a `0xAABBGGRR` colour, the form the physics and spatial drawings use) for a mesh and a crowd's agents; the module holds no renderer type, so the caller hands the lines to whatever draws them. `NavDebugOptions` has one flag for each layer: `polygons` (every polygon edge, coloured by area, `DebugAreaColor`), `portals` (the edges that lead into another tile, drawn in their own colour in place of the polygon colour; an edge two polygons of a tile share is drawn once), `detail` (the detail triangles), `tiles` (each loaded tile's bounds), `links` (off-mesh links, a different colour when switched off), `agents` (a circle of `agent_radius` in 16 segments), `velocities` (the velocity and the wanted velocity), and `goals` (a line to the goal of an agent that is moving or waiting). `lift` raises the surface lines so they do not sit inside the floor, `agent_type` selects one agent type's tiles (all by default), and `max_lines` bounds the output: the call returns the number of lines it added and stops at the limit. The same mesh and options give the same lines in the same order. Lines only: no triangles, text, obstacles, query nodes or corridors are drawn. `DebugDraw` does not read `nav.debug_draw` (`NavConfig::debug_draw`): the host reads the setting to decide whether to call it. Links and agents are drawn first, then the surface, so `max_lines` cuts the surface off first; a tile's bounds are drawn once however many agent types have it.

`asset_mint nav-info NAV.blob` prints the blob's size, tile, polygon and link counts, each agent type, and for each tile its polygons, vertices, detail polygons, bytes in the blob and bytes loaded. `asset_mint nav-verify NAV.blob` exits 0 when the blob opens. When it does not, the tool opens the directory by range and reports every tile whose checksum or contents fail (exit 1), or says that the directory itself does not open.

## The loaded mesh and its queries

`nav::NavMesh` (`navigation/nav_mesh.h`) is the baked tiles of a level linked into one surface. `Init(grid, agents)` makes an empty mesh and `LoadBlob(view)` fills one from an opened blob; `AddTile(agent, tile_mesh)` and `AddTileView(agent, view, coord)` add one tile (a tile of the same agent and place is replaced), `RemoveTile(agent, coord)` removes one. Polygons are in world coordinates (`NavTile`, `NavPoly`).

- **Links.** Each change relinks the tile and its four neighbours. A portal edge links to every polygon across the border whose edge shares a stretch of positive length with it and whose heights at both ends of the stretch are within the agent's climb (plus two voxels); the link keeps the stretch as two fractions along the edge (`NavLink`). The links depend only on the tiles present, so adding tiles in any order gives the same table (`LinkTableHash`).
- **References.** A `PolyRef` names its tile's salt. Adding over or removing a tile gives the slot a new salt: every reference into the old tile fails with `Stale` (`IsValidPolyRef`, `PolyArea`, `PolyFlags`, `ClosestPointOnPoly`), never reads whatever replaced it.
- **Point queries.** `FindNearestPoly(center, extents, filter)` looks through the tiles the box reaches, among the polygons the filter passes whose closest point is inside the box. A point over a polygon is at the height above it beyond the agent's climb, else at the distance to the border; ties go to the smaller reference. `ClosestPointOnPoly` and `PolyHeight` read the surface through the detail mesh (a fan of the corners when a tile has none).
- **Components.** `ComponentOf` and `Connected` answer whether any route joins two polygons without a search; the numbers follow the tile order, so they do not depend on the order of the changes. A polygon with `kFlagDisabled` (set through `SetPolyFlags`) joins nothing.
- **The query object.** `nav::NavMeshQuery` (`navigation/nav_query.h`) is made once per thread over a mesh that does not change while it runs. It owns a `NodePool` (a fixed set of search nodes with a lookup by crossing, a polygon and the polygon it was entered from; `Reset` starts a run and makes old `NodeRef`s stale) and an `OpenList` (a binary heap by cost, ties by node index), and nothing is allocated after construction.

## Finding a path

`NavMeshQuery::FindPath(start, end, start_pos, end_pos, filter, &path, &cost)` is A* over crossings: a node is a polygon entered from a neighbour, at the middle of the shared edge (an internal edge, or the shared stretch of a link across a tile border), so the route is optimal over those crossings, not only over polygons. A stretch costs its length times the area cost of the polygon it lies in; the heuristic is the straight distance to the goal times the cheapest area cost of the filter, so it never overestimates and a closed node is never improved. The open list orders by cost and then by the order nodes were reached in, so equal routes resolve the same way on every run and the same query object can be reused.

- **Result.** `path` holds the polygons from the start to the end, each next to the one before. `Ok` means the goal was reached; `PartialPath` that no route exists (the path leads to the node nearest the goal); `OutOfNodes` that the budget or the pool ran out first (the path leads to the nearest node so far). `cost` is the cost to the end position (to the last node's position for a partial route).
- **Filters.** A polygon with `kFlagDisabled`, or one the filter does not pass, is never entered. A start or end the filter refuses gives `NotFound`, a filter for another agent type `InvalidParam`, a stale reference `Stale`, and `path` is then empty.
- **Budget.** `SetBudget(n)` bounds the expansions of one search (2000 at first; the setting `nav.query_budget_nodes` is the budget the queued queries share in a frame). The node pool is fixed at construction; a search that needs more nodes drops the crossings it has no room for and says `OutOfNodes`, even when it still reaches the goal (that route may not be the cheapest). `FindPath` writes into the caller's vector and allocates nothing of its own.

## Straight paths, rays, local movement and random points

- **`FindStraightPath(start, end, corridor, options, &points)`** pulls a corridor (the polygons `FindPath` returns, or the ones a ray walked through) tight with the funnel algorithm over the corridor's portals. The result is the corners of the shortest path inside the corridor: the first point has `kStraightStart`, the last `kStraightEnd`, and each point names the polygon the path is in after it. `kStraightAreaCrossings` adds a point where the path passes from one area to another, `kStraightAllCrossings` one at every polygon border. The start and the end are clamped onto the first and last polygon. A corridor from `FindPath` does not always contain the straight line between its ends, so the path may bend where the line would not; a corridor from `Raycast` does.
- **`Raycast(start, from, to, filter, &hit, &visited)`** walks the surface along a segment, polygon by polygon. `hit.t` is how far along it got (1 when it reached the end), `hit.hit` whether a wall stopped it (a polygon edge with no passable neighbour: a border of the mesh, a disabled polygon or one the filter refuses), `hit.normal` the wall's normal on the ground plane, pointing out of the mesh. A segment that passes exactly through a corner of the mesh, or runs along an edge, is not a hit.
- **`MoveAlongSurface(start, from, to, filter, &result, &visited)`** is the local movement an agent uses between replans: it floods the polygons near the segment and returns the place nearest the target that can be reached, sliding along walls, with the polygons from the start to it.
- **`FindPolysAround(start, center, radius, filter, &out)`** is the flood within a radius: the polygons reached from `start` whose border passes within `radius` of the centre, in the order found (the start first).
- **`FindRandomPoint(filter, &random, &poly, &point)`** draws a place from the whole mesh, polygons weighted by area; **`FindRandomPointAround(start, center, radius, filter, &random, &poly, &point)`** draws one evenly from the part of the circle that lies over the polygons reached from `start`. Both take a `NavRandom` (SplitMix64, integer arithmetic, so the same stream on every machine) that the caller owns and seeds: there is no global generator, and one seed gives the same points in the same order.

## Path queries as tickets

`PathService` (`navigation/path_service.h`) runs path queries over several frames on the job scheduler, so one long search never stalls a frame.

- **Requests.** `Request(start, end, start_pos, end_pos, filter, priority, &ticket)` queues a query and returns its ticket (numbers from 1, in request order). `Poll(ticket, &result)` returns `Ok` with the finished `PathResult` (its `status` is what `FindPath` would say, `path`, `cost`, the `frame` it finished in and `retries`), `InProgress` while it waits or runs, and `Stale` for a ticket that was collected or cancelled. `Cancel(ticket)` drops a request in any state.
- **A frame.** The owner calls `Update(frame_budget)` once per frame, on the main thread at the frame's sync point (`frame_budget` is the setting `nav.query_budget_nodes`). It starts queued requests while a search slot is free (higher priority first, then the earlier ticket), gives each running search a slice of at most `slice_nodes` expansions in that same order until the budget is spent, runs the slices as jobs (what a search that finished early did not use goes to the others in further rounds, in the same order), and publishes what finished in that order. `LastFrameExpansions()` reports what the frame spent: never more than the budget.
- **Same at any thread count.** Each slice depends only on its own search and its share of the budget, which is decided in service order before any job runs, and results are published in that order after the join, so the paths, their costs and the frame each one finishes in are the same with 1 thread or 16, and a finished path is the one the synchronous `FindPath` returns.
- **Tiles that change.** The mesh may change between frames, never during `Update`. A search that meets a polygon of a tile replaced or removed since it started (an open node, or a polygon of the finished route) is sent back to the queue once and starts again with its first references: that helps when the changed tile was met on the way, and when it held the start or the end polygon the result is `Stale` with no path (so is a second failure). A ticket belongs to the service that made it. The pools of all searches together are limited to `kMaxServiceNodes`; larger settings lower the pool of each.
- **Sliced searches without the service.** `NavMeshQuery::InitSliced`, `UpdateSliced(max_expansions, &used)` and `FinalizeSliced(&path, &cost)` are the same search spread over calls: `UpdateSliced` returns `InProgress` until the search ends, and the total of all slices stops at `SetBudget`.

## Off-mesh links

An `OffMeshLink` joins two places the ground does not: a jump over a gap, a ladder, a door, a drop from a ledge. It has a start and an end point, a `radius` (how far from the point a surface may be and still be snapped to), a direction (`two_way`), an area (default `kAreaJump`, which the filter prices like any other area), flags (default `kFlagJump`; a door uses `kFlagDoor`) and a `user_id` the game uses to know what to play when the mover reaches it.

A link belongs to one agent type. `NavMesh::AddOffMeshLink` snaps each end to the nearest polygon of that type, within the radius horizontally and twice the agent's climb vertically, and refuses with `NotFound` when an end is near no surface (the minter reports the same as an error). Ids start at 1 and are handed out in order; once all 65,535 have been used the lowest removed one is used again. A link is resolved again whenever a tile is added, replaced or removed: it follows the new polygons, and while an end has no surface the link is kept but unresolved (`OffMeshLinkInfo` says so) and has no effect. Resolving walks every link, so a mesh with thousands of links pays for it on each tile change.

`SetOffMeshLinkEnabled` opens and closes a link (a door) without any tile work: queries started afterwards honour it, and `NavMeshQuery::IsPathValid` tells a route found earlier whether it can still be walked. A filter also decides per query: a link is crossed only when the filter passes its flags. Connected components join across enabled links, so `Connected` and `PartialPath` answers follow doors.

`FindPath` crosses a link at the cost of the walk to its start point plus its length priced by its area; the search node is the landing. `FindStraightPath` cuts the route where it crosses a link and pulls each piece tight on its own: the point at the link's start carries `kStraightOffMesh` and the link's `user_id`, and the next point is where it lands.

`GenerateDropLinks` adds a one-way link from the midpoint of every open edge to the lower surface beyond it that the agent can drop to (more than its climb, at most its `max_drop`) and that no walk already joins; calling it again adds none. In a source file, `link <agent> sx sy sz ex ey ez radius one|two [area N] [flags N] [user N]` places a link and `auto_drop <agent>` asks for drops; both end up as ordinary links in the blob (section 20, 48 bytes each), which `LoadBlob` resolves and refuses as corrupt when one lands on nothing.

## Following a path

`PathCorridor` is the list of polygons an agent will walk through, the first being the one it stands in. `MovePosition` slides the agent along the surface toward a point (one `MoveAlongSurface` walk) and trims the corridor so its first polygon is where the agent now is; the way back to a polygon the walk left the corridor for stays in front, so a push sideways costs no re-search. `OptimizePathVisibility` casts one ray toward the next corner and takes the direct way when the ray passes through polygons the corridor goes around; `OptimizePathTopology` runs one bounded search (the given number of expansions, the query's budget is restored) and replaces the corridor only when that search reaches the end. `IsValid` checks the first few polygons (a closed door, a removed tile), `FindCorners` pulls the corridor tight, and `MoveTarget` bends the end onto the last polygon.

`PathFollower` walks one agent along a corridor. `Place` puts it on the mesh, `SetTarget` searches the route (`PartialPath` means the target cannot be reached: the agent walks to the nearest place and ends `Blocked`), and `Update(query, filter, dt)` moves it one step: it aims at the next corner, bending toward the corner after it within `look_ahead`; its speed rises by `max_accel` per second up to `max_speed` and falls so that it can stop at the end (the speed never exceeds the square root of twice the acceleration times the distance left); its heading turns toward the aim by a limited chord per step (about `turn_rate` radians per second, with no trigonometry); and `MovePosition` keeps it on the surface and at the mesh height. Use the same fixed step every time (the physics step): the code uses `+ - * /` and `Sqrt` only, so the same inputs give the same positions on every machine.

At the start of an off-mesh link the state becomes `Traversing` with the link's `user_id` in `CurrentTraversal()`; the follower moves the agent along the link at `traverse_speed`, or, with `manual_traverse`, waits until the host has played the crossing and calls `CompleteTraversal`.

The replan rules are bits of `replan_flags`: `kReplanTargetMoved` (a `MoveTarget` farther than `replan_distance` from the old target searches again; a nearer one only bends the end), `kReplanInvalid` (a corridor that is no longer walkable searches again; without the bit the follower ends `Failed`) and `kReplanBlocked` (an agent that makes less than `stuck_ratio` of its wanted headway for `stuck_time` seconds searches once, and then ends `Blocked`).

## Avoiding other agents and walls

`ComputeAvoidance` picks a velocity for one agent on the ground plane: among the velocities no faster than `max_speed` it takes the one nearest the agent's preferred velocity that every constraint allows. Each of the nearest `max_neighbors` agents (sorted by distance, then id, whatever order they are given in) is a half-plane of allowed velocities (optimal reciprocal collision avoidance: each of two agents takes half of the change, so both move out of the way; `time_horizon` seconds ahead, and an overlap that already exists is undone within one step). Each border segment within reach is a half-plane too (an agent within 5 cm of a border takes the segment's own walkable side, so a path corner that lies on the border does not freeze it), and the walls come first: when not every constraint can hold, the walls are kept and the agents' constraints are met as far as they can be. `separation_weight` adds a push away from agents that are nearly touching. The code uses `+ - * /` and `Sqrt` only, so the same inputs give the same velocity on every machine.

`NavMeshQuery::FindWallSegments` gives the stretches of the mesh border near a place: polygon edges with no neighbour and no link, or only a polygon the filter refuses. Because the mesh border is already the walkable space shrunk by the agent radius, an agent's centre may stand on it.

`AvoidanceWorld` holds many agents. `Add` and `SetState` (position, velocity, preferred velocity) go through the spatial module's dynamic tree, so neighbours are found by an overlap query and never by a private grid; agents more than two metres above or below each other do not see each other. `RefreshWalls` fetches an agent's border segments from a query (do it when the agent has moved a metre or so, not every tick). `Solve(dt)` computes every agent's new velocity from the states as they were when it started, on the scheduler when one is given: each agent's result depends on nothing but those states, so the velocities are the same at any thread count. An agent that has a neighbour in range gets a small deterministic sideways nudge from its id (at most 3% of the top speed) so that agents meeting exactly head on pick different sides instead of stopping; a lone agent gets exactly its preferred velocity.

## Crowds

`Crowd` runs many agents over one mesh. `AddAgent` puts an agent on the mesh near a place (its `CrowdAgentParams` hold a `FollowerConfig`, `AvoidanceParams`, the `Filter` that also names its agent type, and a settling radius and time), `SetGoal` gives it a goal, `SetVelocityTarget` controls it directly (it still avoids others and slides along walls), `ClearGoal` stops it, `RemoveAgent` drops it and its path request. `SetGroupGoal` gives several agents goals around one place on a hexagonal pattern (the agent nearest the place takes the place itself, the others the rings around it, nearest first, ties by id), so that a group does not queue for one point. Ids start at 1; the lowest id of a removed agent is used again, so an id is valid until its agent is removed; at most `max_agents` agents (the setting `nav.max_agents`) are alive at once.

`Update(dt)` is one fixed pipeline, with agents always taken in id order: agents that wait for a path queue a request with the path service, which runs within `path_budget` node expansions a frame; finished paths go to their agents (`PathFollower::AdoptPath`; an agent that was pushed off the route asks again); every agent works out how it wants to move (`PathFollower::Prepare`) in jobs over fixed chunks, each reading only its own state; the avoidance world solves every velocity from the states as they were; every agent moves by its solved velocity (`PathFollower::Advance`) in jobs over the same chunks. Each chunk uses its own query. The agents' states after any number of updates are the same at any thread count and from run to run (`StateHash` shows it). `Update` is owner-thread-only: it aborts when it runs inside a job.

Arrival is the follower's own (its `arrive_radius`), or a settling rule: an agent within `settle_radius` of its goal that stands nearly still for `settle_time` has arrived, and so has an agent that the follower reports blocked within two and a half settling radii of its goal (it is jammed among those that came first). An agent that arrived is an obstacle that gives way: others push it, and when it is pushed more than twice the settling radius (and half a metre) from its goal it walks back. An agent whose route does not reach its goal (`PartialPath`) walks to the nearest place and reports `Blocked`; so does one that made no headway for the follower's `stuck_time` after one new search. The follower's `stuck_time` counts a crowd that holds the agent back as little headway, so a crowd that jams for long needs a longer one than the default. An agent that ends jammed behind the ones that arrived first, a few metres from its own place, reports `Blocked`; asking for its goal again lets it try once more.

With `distance_lod` an agent farther than `lod_range` from the focus (`SetFocus`) moves only every `lod_period` updates, by a step that many times longer; which updates are its own is a function of the update count and its id, never of the thread. It is off by default. The step `Update` takes must then be at most 0.25 s divided by `lod_period`.

## A world that changes

`TileCache` keeps one agent type's tiles of a mesh up to date. It is given the mesh, its grid, the geometry and bins the mesh was baked from and the bake's area volumes. `AddCylinder`, `AddBox` and `AddOrientedBox` (a box turned about the vertical axis by a `forward` vector, no angle) add an obstacle and return its id (from 1, not reused); `RemoveObstacle` takes it away. An obstacle makes the surface inside it not walkable and is grown by the agent's radius, because the surface was already moved in from walls by that radius when the obstacle appeared. `RebuildRegion` rebuilds the tiles a box touches from the geometry again, for a door mesh removed or a level piece moved: the host changes the triangle set and bins it again first.

A change queues the tiles it touches (their build bounds, the border included), each once. `Update` takes the oldest queued tiles, at most `rebuilds_per_frame` (the setting `nav.tile_rebuilds_per_frame`), rebuilds them on the scheduler and swaps them into the mesh in queue order; each swapped tile gets a new salt, so every polygon reference into it is `Stale` from then on. The first rebuild of a tile keeps its eroded surface (the stage before area volumes), so later rebuilds start from the area painting. The kept layers are not compressed. A rebuilt tile is byte for byte what a fresh bake with the same obstacles gives. `Update` is owner-thread-only and the mesh must not be used by anything else while it runs.

A crowd notices the swap through its agents' corridors: an agent whose route is no longer valid searches again. At most `replans_per_update` agents do so in one update, the ones that have waited longest first (ties by id); the others stand still until their turn (`HeldBack`). An agent that stands, or is pushed, on a tile that was rebuilt is placed again on the new mesh.

## A world bigger than memory

`NavBlobView::OpenRanged` opens a blob through an `asset::ResourceReader`: it reads the container header, the section table, the grid, the agents, the directory and the off-mesh links and checks them as `Open` does, but no tile. `ReadTile` reads one tile's byte range, checks its checksum and its contents and gives a `NavTileView` over the bytes it filled. The container's content hash is not verified by a ranged open (that would read every byte); each tile's own checksum is.

`TileStreamer` puts those pieces behind one interface. `Open` takes the reader, makes the mesh empty with the blob's grid and agents and tells the mesh which tiles the world has (`NavMesh::SetTileKnown`). The streamer has no policy of its own about which tiles matter: a caller says what it uses with `Need(agent, tile)` or `NeedAround(agent, place, radius)` each frame, and `Update`, at the sync point, reads the queued tiles (at most `loads_per_update`, in the order they were first asked for) and adds them to the mesh in one batch (`NavMesh::BeginBatch` and `EndBatch` bring the components up to date once, not for every tile). Then, while the loaded tiles take more than `memory_bytes` (the setting `nav.tile_memory_mb`), it removes the tile that was needed least recently, never one needed in the frame that just ended; when every loaded tile is needed it stays over the budget and `OverBudget` says so. Tiles are taken out of the mesh with `RemoveTile`, so every reference into one goes stale, and a search that held one ends `Stale`. A tile that fails its checks is counted (`FailedLoads`), not tried again and no longer known to the mesh, so its border is only a wall. The off-mesh links of the blob are added as soon as both their ends lie on loaded polygons, and stay in the mesh (unresolved) when a tile goes. A tile's size is what its tables hold (`NavMesh::TileBytes`), links to neighbours included; a streamed mesh has the same links and components as the whole blob loaded at once, whatever order the tiles came in.

A search that reaches the border of a tile that the world has but the mesh does not names it: the border is a wall for the search, which ends `PartialPath` (or `OutOfNodes`), and `NavMeshQuery::RequiredTile` gives the missing tile nearest the goal among those the search reached. The caller `Need`s it, runs `Update` and searches again. A border beside a tile the blob does not have (the world's edge) is only a wall.

## Long routes

`CoarseGraph` is a graph over the tiles of a mesh: a node is a connected part of one tile (the polygons that join inside it), an edge a link across a tile border. `Sync(mesh)` builds it, and later rebuilds only the tiles that changed and their four neighbours. `NavMeshQuery::SetCoarse(graph, far_tiles)` makes a path search whose start and goal are more than `far_tiles` tiles apart (the larger of the differences in column and row) first find a route over the graph and then search polygons only among the parts of that route; a goal nearer than that is searched as before and gives the same path. The graph only guides the search: when the guided search finds no route (a door closed since, a filter that excludes a part) the search runs again over every polygon, so whether a route is found never depends on the graph. A graph that is not current, because tiles came or went since `Sync`, is not used. The route over the graph is by distances between the middles of parts, so the guided path is not always the shortest: on a maze of corridors it stays within a factor of 1.5 of the full search and looks at far fewer polygons.

## Navigation in the ECS

An entity walks, blocks or joins places by carrying components (`RegisterNavComponents` registers them with the component registry, ids 140 to 145): `NavAgent` (agent type, filter flags, radius, speed, acceleration, avoidance and settle numbers, and a `NavDrive`), `NavGoal` (a point, or an entity named by its `storage::EntityRef` key so a saved goal survives a load, with a stop distance), `NavObstacle` (a cylinder or a box turned with the entity's rotation about Y, which can be switched off), `NavLinkPoints` (an off-mesh link with its two ends, area, user id and an enabled flag, so a door is one boolean) and `NavMeshRef` (the blob's resource id; the host loads the mesh). `NavAgentState` is derived, never saved: the crowd state, the velocity and the desired velocity. Each stored component has a `Validate`; a bad one is counted in `NavSystem::Rejected` and ignored, never trusted.

`NavSystem::Update(world, dt)` first brings the crowd, the tile cache's obstacles and the mesh's links in line with the entities (always in entity order): an agent whose entity or component is gone leaves the crowd, a changed component places the agent again, a moved obstacle is removed and added again, a link entity adds, switches or removes its link (an end not yet on the mesh is tried again next update). It then runs the crowd in whole `fixed_step`s (at most `max_steps` per update; time beyond that is dropped), and writes back the entity's position (kinematic agents), `NavAgentState` and the events (`Arrived`, `Blocked`, `PathFailed`), a list that holds the last update's. An entity goal that moved less than `goal_move_distance` keeps the agent's route. The state hash is equal at any thread count. Agents and obstacles get `spatial::SpatialBounds` and a gameplay-set membership when `spatial` is on; the bounds are made once from the component as it was then, and avoidance keeps its own structure. A crowd gives a removed agent's id to the next agent added.

With `NavDrive::Controller` the system does not move the entity: `desired_velocity` says where the agent wants to go, `nav_physics::DriveCharacters` gives it to the entity's physics character (`CharacterSet::SetMove`) and copies the character's feet position back to the entity, and the system follows the entity, placing the agent again when it is farther than `resync_distance` from it. Saving a world keeps the components, not the crowd's own state: after a load the agents are made again from their components and walk on, reaching the same outcome but not the hash of an uninterrupted run.

## From the C API

A host that is not C++ loads a navigation blob into a world with `nav_load`, asks `nav_find_path`, `nav_nearest_point` and `nav_raycast`, and makes entities into agents with `nav_add_agent` and `nav_set_goal` (`docs/guide/engine-library.md`, "Navigation"). The world's `NavSystem` runs with no scheduler there: the crowd's stages, the path slices and the tile rebuilds run on the calling thread, in the same chunks, and give the same results as with any number of threads (a null scheduler is accepted by `NavSystem`, `Crowd`, `PathService` and `TileCache` for this).

## Grids

For tile maps and 2D games the same vocabulary runs over a grid (`nav_grid.h`). A `GridMap` is a rectangle of cells (up to 8192 by 8192) on the ground plane, each with an `AreaId` and flags (a new cell is `kAreaGround` with `kFlagWalk`; `CreateFromBytes` takes one byte per cell, 0 being blocked, any other value the area). `GridConfig` chooses four or eight neighbors and the corner rule for diagonal steps: `Never` (both cells beside the step must be passable), `OneSide` or `Always`. A step costs the cell size, times the square root of 2 on a diagonal, times the filter's cost of the area it enters; the filter is the mesh queries' `Filter`, and the statuses are the same.

`GridQuery::FindPath` is A* with a binary heap: among equal estimates the node with the greater cost so far goes first, then the lower cell index, so a path is the same on every run. With `jump_points` set, and eight neighbors, `GridCorners::Never` and every area in use costing the same under the filter, it runs a jump point search that finds a path of the same cost and expands far fewer cells on open maps; otherwise the plain search runs (`UsedJumpPoints` says which). `GridQuery::Smooth` turns a cell path into corner points by line of sight (a line may only cross cells of the area it starts in), and `LineOfSight` is the test on its own.

Setting a cell (`SetCell`, `SetBlocked`) is O(1) and raises the generation of the 16 by 16 block it lies in; a `GridPath` remembers the generations of the blocks it passes through, and `IsCurrent(map)` is false once a cell of one of them has changed, with nothing rebuilt. A `FlowField` is a Dijkstra search from a goal cell over the whole map: `Distance` is the cost to the goal (negative where it cannot be reached), `Next` the step the search chose, `SampleFlow` its unit direction on the plane, and `IsCurrent(map)` whether the map is as it was when the field was built. Grid queries are not yet accepted by `PathService` or the crowd, which work on meshes.

## The demonstration level and the costs

`navigation_demo` (`demos/navigation_demo`) is one level, drawn in a window (or offscreen with `--screenshot`) and steppable headless: a ground of 80 m by 80 m with a ramp of 43 degrees, eight stairs of 0.25 m, a bridge (a deck 2 m over open ground, so two layers), water painted as an area, a wall with a gap that a door obstacle shuts from frame 300 to 700, a crate obstacle that moves at frame 450, a 3.5 m gap across the ground that one off-mesh link crosses, two rings of 200 agents that walk 110 degrees round a plaza in opposite ways, and eight walkers that cross the door, climb the stairs and use the link. The picture shows the level's triangles, the mesh's outline (the module's `DebugDraw`: polygon edges, portal edges in their own colour, links, drawn as lines and redrawn when the tile cache changes the mesh), the door and the crate, and every agent as a blob coloured by its state (the walkers larger and in a second palette), with a status line; Space pauses, Left and Right turn the camera, Up and Down zoom, O hides the outline. `navigation_demo --headless [--frames N] [--threads N] [--agents N] [--hash]` steps without a window or a GPU and prints the state hash; after 400 frames it is `8bf2429c967770e7` at 1, 2, 4 and 16 threads, in the debug and the release builds (the ring is placed with a sine and cosine written with `+ - * /` only, so the hash does not depend on the C library; other machines have not run it yet). The build bakes `plaza.nav.src` with `asset_mint bake-nav`, and the test `navigation_demo_blob` verifies the blob. The world (`DemoWorld`) holds no GPU object; the picture (`NavScene`) reads it, so the hash does not depend on the renderer.

`navigation_bench` prints the costs; `--scene check` is the regression check (an optimized build only; its bounds are ten times the numbers below, `FindPath` alone timed). Measured on the Linux machine (32 hardware threads), release build, the city of 100 tiles of 8 m (blocks of 6 m, streets of 2 m, 1,642 polygons):

| Measure | Value |
|---|---|
| bake, one thread | 0.41 ms per tile, 6 s per square kilometre |
| memory | 3,189 bytes per loaded tile |
| path query, about 16 m | 207,000 per second |
| path query, about 64 m | 14,300 per second |
| tile rebuild (the door shuts), worst frame | 0.43 ms at 4 threads |
| crowd step, 100 agents | 0.15 ms at 4 threads |
| crowd step, 500 agents | 0.69 ms at 4 threads (1.8 ms at 1, 0.58 ms at 16) |
| crowd step, 1,000 agents | 2.67 ms at 4 threads (8.3 ms at 1, 1.4 ms at 16) |

The crowd steps are averaged over the first 60 steps, while routes are planned and agents walk. A flat open level bakes and searches far faster than the city, because large polygons make short routes.

## Settings

| Setting | Default | Meaning |
|---|---|---|
| `nav.query_budget_nodes` | 2000 | the most node expansions the path queries share in one frame |
| `nav.max_agents` | 1024 | the most agents one crowd holds |
| `nav.tile_rebuilds_per_frame` | 2 | the most tiles rebuilt in a frame after an obstacle changes |
| `nav.tile_memory_mb` | 256 | the memory the mesh's tiles may take before unneeded tiles are dropped |
| `nav.debug_draw` | off | draw the mesh, the paths and the agents' radii |

`RegisterNavSettings` declares them (each with an environment variable `ENGINE_NAV_...` and a flag `--nav-...`); `NavConfigFromSettings` reads them back.
