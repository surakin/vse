# Navigation design (Phase 30, Day 541, 2026-12-16)

Agents that find and follow routes: a walkable-space mesh baked from a level, path queries over it, movement along the path, avoidance between agents,
dynamic obstacles, and all of it reachable from the ECS, scripts and the C API. One module, our own code, deterministic. This spec settles the open
questions of `plans/phase-30-pathfinding.md` with numbers from five spikes (appendix; the one program that produced the numbers is kept beside this file in
`2026-12-16-navigation-spikes/spike.cpp`, throwaway code: it uses `std` and is not built).

## 1. Scope and layout

- **One module, `engine/navigation`** (namespace `vse::nav`), layer 13 beside `physics`: it includes the foundation (math, settings), `renderer` (the mesh and instance
  types the geometry sources read: layer 12, below), `spatial`, `ecs`, `jobs`, and `asset` (the height map view and, from Day 549, the blob container: same layer,
  an allowed edge like `audio` and `script`). It includes no RHI or other renderer header than the mesh and instance types (the RHI primitive enum comes with them), and no `platform`, `physics`, `audio` or `script`: physics reaches navigation through an interface only where the character hand-off needs it (Day 560), and the script bindings live in
  `engine/script_nav` (layer 14, Day 562) like `script_physics`. The bake input adapters that need physics colliders are in `engine/navigation_physics`
  (layer 14, Day 543), the one place that names both, as `audio_physics` does.
- **Parts:** *types* (agent types, areas, filters, references, status: Day 542); the *builder* (`nav::bake`: geometry sources, tile grid, voxelization, compact
  field, regions, contours, polygons, detail mesh: Days 543-548); the *blob* (`NAVM`, Day 549); the *mesh* and its *queries* (Days 550-554); *movement*
  (corridor, follower, avoidance, crowd: Days 555-557); the *tile cache* (dynamic obstacles, Day 558); *streaming* (Day 559); the *ECS tier* (Day 560);
  *grids* (Day 561).
- **CPU only, portable.** No RHI, no shaders, nothing to rebuild on a device reset. The debug draw (Day 564) draws through the existing debug-draw
  facility.
- **Not built:** flying or swimming volumes (a 3D voxel space), root motion, learned behaviors, hierarchical planners above the coarse tile graph, a path
  cache shared between agents, the world-streaming policy (the feature-parity project).

## 2. Decisions

| Question | Decision | Evidence |
|---|---|---|
| Representation | **A tiled navigation mesh of convex polygons** built from voxelized walkable surfaces, plus **a grid** for 2D (Day 561), both behind one `Status`/`Filter`/ticket vocabulary. A waypoint graph is not built. | Spike 1 |
| Library | **Our own implementation** (the user, 2026-12-16): a Recast-style pipeline; Recast and Detour are the reference for structure and terms, not a dependency, not even for the baker. | Spike 2 |
| Determinism | **The physics rule**: integer arithmetic in the voxel stages; `+ - * / Sqrt`, comparisons, min, max, abs in the float code; no FMA contraction (already the build's default), no fast-math; ordered merges and fixed scan orders; no hash-map iteration order; blob bytes and paths equal on Linux, Windows and macOS x86-64 and at any thread count. | Spike 3: the rule costs nothing measurable |
| Cell and tile size | Cell size **0.3 m** (agent radius 0.5 m is 2 cells after rounding up), cell height **0.2 m**, tile **64 cells** wide (19.2 m) plus a border of `radius + 3` cells; all are bake parameters, these are the defaults. | Spike 5 |
| Search | **A\* over polygons** (edge midpoints as the nodes' crossing points), a binary heap with the tie rule (cost, then node index), a node pool per query, a budget in expansions; sliced queries resume after any number of expansions. | Spike 4 |
| Path shape | The polygon corridor, then the **funnel** for the straight path; corridors are kept per agent and re-optimized by short bounded searches and visibility raycasts. | Plan |
| Avoidance | **ORCA** (reciprocal velocity obstacles), solved per agent from sorted neighbors, no randomness. | Plan |
| Dynamic world | A **tile cache**: each baked tile keeps its compact layer so an obstacle rebuilds from "mark areas" on; at most `nav.tile_rebuilds_per_frame` rebuilds per frame on the job system, swapped in at the sync point with a new salt. | Plan |
| Threading | Queries and rebuilds are jobs; results are published at the frame's sync point in ticket order; a `NavMeshQuery` is per thread and the mesh is read-only while queries run. | Phase 27 model |
| References | `PolyRef`, `TileRef` and `NodeRef` are 64-bit generational ids; a replaced or removed tile makes every reference into it `Stale`, never a misread. | Day 542 |
| Untrusted data | The blob and every host-supplied number are checked and refused by `Status`; no abort on hostile input. | Phase 22 rule |
| Settings | `nav.query_budget_nodes`, `nav.max_agents`, `nav.tile_rebuilds_per_frame`, `nav.tile_memory_mb`, `nav.debug_draw`; read through `Settings`, never `getenv`. | Phase 11 rule |

## 3. Determinism rules

1. Voxelization is exact integer clipping after one documented quantisation of vertex positions to a fixed grid (1/16 of a cell height); everything after is
   integers until the polygon stage, where positions are integer cell coordinates scaled by one multiplication.
2. Float code uses `+ - * / Sqrt` only. Slope limits and radii become integer thresholds or precomputed cosines at setup (`Cos` through `lang/scalar.h`,
   used once per bake, the same as physics' setup rule).
3. Every loop that merges, numbers or emits has a fixed order (by tile coordinate, then region id, then vertex index). Region ids are assigned in scan order.
   No sort on a float without an index tie-break; the heap breaks ties by node index.
4. Parallel work writes only its own output; chunks are merged in chunk order; a tile bake is a pure function of its inputs, so tiles bake in any order
   and give the same bytes.
5. `libm` is used as is (the user, 2026-11-16): the debug draw and the demo may call it, the bake and the queries do not need it.
6. arm64 compiles and its hashes are compared on the Mac; any difference is recorded as a fact in `KNOWN-ISSUES.md`.

## 4. Query vocabulary (Day 542 onward)

`nav::Status` values: `Ok`, `InvalidParam`, `OutOfNodes`, `PartialPath`, `Stale`, `Corrupt`, `Unsupported`, `NotFound`, `Budget`. A query returns a `Status` and
fills an output; no query aborts on bad input. References: `PolyRef` (tile salt, tile index, polygon index), `TileRef`, `NodeRef`. Areas: ids 0 to 63; 0 is
"not walkable"; flags are 16 bits beside the area. `Filter`: include flags, exclude flags, a cost per area (default 1.0), the agent type.

## 5. Appendix: spikes (2026-12-16, Linux, clang 23.1.5, `-O2 -ffp-contract=off`)

The synthetic level: a flat square ground, one box obstacle of 1 to 7 m per 60 m², and a ramp every 8 m of side (at 256 m: 10,986 triangles). Agent: radius
0.5 m, height 2 m, climb 0.9 m, slope 45 degrees. One thread.

**Spike 1, the representation.** A grid of the same level at 0.3 m cells is 727,609 walkable cells for 256 by 256 m (a 3 MB flag array if it were only flags, but
paths over it need a node per cell: 34,758 expansions and 1.9 ms per path). A polygon mesh of the same level has an order of magnitude fewer nodes (the
block-graph stand-in of spike 4: 11,236 nodes, 794 expansions, 0.04 ms). The mesh also carries heights and areas per polygon, handles stairs and bridges as
layers, and stores per tile a few kilobytes. A waypoint graph needs hand placement or an automatic pass that is the same as meshing. Pick: the tiled mesh; the
grid stays for tile maps where the world is already a grid (Day 561).

**Spike 2, the own builder.** Voxelize (exact column clipping of every triangle, span merge), compact the walkable spans with a 2 m clearance, link neighbors
within the climb, chamfer distance, erode by the radius, flood regions by distance bands: **153 ms for the whole 256 by 256 m level at 0.3 m cells** on one
thread (voxelize 126 ms of it; 890,861 merged spans, 807,794 walkable, 586,187 left after erosion, 10,749 regions), 59 ms at 0.5 m and 84 ms for 128 m at
0.2 m. Memory at 0.3 m: spans 10.7 MB, compact 25.8 MB, per 65,536 m². The tiles are independent, so the cost divides by the thread count: a 1 km square is
about 2.5 s on one thread, 0.2 s on 16, plus contours and polygons (not in the spike; Recast's own figures put them at under the voxel stage). The own builder is
fast enough; no library is justified.

**Spike 3, the determinism cost.** The same program compiled with `-ffast-math -march=native` and with the project's flags: 154, 150 and 175 ms against 156, 157 and 163 ms in three runs each (no consistent difference; the spread between runs is larger than the gap). The integer voxel stages dominate; the rule costs nothing worth having. Pick: the physics rule.

**Spike 4, the search.** A\* over 727,609 grid cells: 1.86 ms and 34,758 expansions per path (12% blocked, 100 random pairs); over a graph with one node per 8 by
8 cells (the size of a polygon in the mesh): 0.039 ms and 794 expansions. A 512-cell grid at 0.5 m: 0.6 ms against 0.014 ms. The mesh is 45 times cheaper per
path, so a frame budget of 2,000 expansions per frame serves many agents; the sliced form (resume after N expansions) is needed only for the long searches.

**Spike 5, cell and tile size.** At 0.3 m cells and a 0.5 m radius the erosion radius is 2 cells; a 0.5 m cell makes a 0.5 m agent 1 cell and the walkable
corridors blocky (a 1 m doorway is 2 cells). 0.2 m cells cost 2.6 times the bake per square metre of the 0.3 m ones with little gain for a 0.5 m radius.
A 64-cell tile at 0.3 m is 19.2 m: 1 km is 52 by 52 = 2,704 tiles; a rebuild of one tile (the late stages from the cached layer) is a fraction of its bake.
Defaults: 0.3 m, 0.2 m high, 64 cells; the formula in the guide: `radius_cells = ceil(radius / cell)`, `border = radius_cells + 3`.

## 6. Open items for later days

- Contour simplification error bound and the maximum edge length: Day 547, with the fixtures.
- The tile cache's compression of layers: Day 558 measures the memory of an uncompressed layer first (the spike's compact field is 25.8 MB per 65,536 m²,
  which is 0.4 KB per m²; a 1 km square is 400 MB uncompressed, so layers compress or only the tiles near obstacles keep one).
- Whether the crowd's lower update rate by distance (Day 557) is worth its complexity: a measurement decides.
