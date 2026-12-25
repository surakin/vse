# Phase 30 — Pathfinding and Navigation

**Status: planned (added 2026-12-09, the user's request; moved before the first playable demo and the day files written 2026-12-16, Days 541-568). Next: Day 541.**

**Depends on:** Phase 18 (the spatial module: its queries and BVHs), Phase 17 (ECS), Phase 2 (the job scheduler), Phase 22 (the asset pipeline: minted blobs), Phase 25 (physics: colliders, the height-field and the character controller), Phase 27 (scripting: bindings), Phase 28 (terrain and instances), Phase 24 (the C API's world surface). Needs no later phase; Phase 34's demo and the future editor (navigation overlays, bake buttons) are its first clients.
**Goal:** agents that find and follow routes through a world: a walkable-space description built from the level's geometry, path queries over it, and movement along the path that avoids other agents, all as one engine module (`engine/navigation`) that gameplay, scripts and hosts use, so no game writes a private A* or "walk to" scan (as with Phase 18's rule for spatial queries).
**Definition of done:** an agent placed in a minted level finds a route to a point, follows it on a floor with steps, slopes, a bridge, a door, a jump link and a moving obstacle, a crowd of hundreds of agents reaches goals without overlapping, the baked bytes and the simulation hashes are identical at any thread count and on Linux, Windows and macOS x86-64, and the module is reachable from the ECS, from scripts and from the C API; it has `///` docs, a guide page, tutorials, a demo and benchmarks, and the whole suite passes in every flavor.

## Days

Design and setup (541), vocabulary (542), the bake pipeline (543-549), the runtime mesh and queries (550-554), movement and crowds (555-557), a changing world (558-559), engine surfaces (560-564), demo and benchmarks (565), Windows and macOS (566-567, the user's), closing (568).

541. [Design Spec, Spikes and Phase Setup](phase-30-pathfinding/day-541-design-spec-spikes-and-phase-setup.md)
542. [Agent Types, Areas, Filters and the Core Types](phase-30-pathfinding/day-542-agent-types-areas-and-the-query-vocabulary.md)
543. [Geometry Input and the Tile Grid](phase-30-pathfinding/day-543-geometry-input-and-the-tile-grid.md)
544. [Voxelization and Walkable Surfaces](phase-30-pathfinding/day-544-voxelization-and-walkable-surfaces.md)
545. [The Compact Height Field, Erosion and Areas](phase-30-pathfinding/day-545-compact-height-field-erosion-and-areas.md)
546. [Regions and Layers](phase-30-pathfinding/day-546-regions.md)
547. [Contours and Simplification](phase-30-pathfinding/day-547-contours-and-simplification.md)
548. [Polygon Meshes and the Detail Mesh](phase-30-pathfinding/day-548-polygon-meshes-and-the-detail-mesh.md)
549. [The Navigation Blob and the Minter](phase-30-pathfinding/day-549-navigation-blob-and-the-minter.md)
550. [The Runtime Navigation Mesh](phase-30-pathfinding/day-550-the-runtime-navigation-mesh.md)
551. [A* Over Polygons](phase-30-pathfinding/day-551-astar-over-polygons.md)
552. [Straight Paths, Raycast and Moving on the Surface](phase-30-pathfinding/day-552-straight-paths-raycast-and-moving-on-the-surface.md)
553. [Path Queries as Jobs](phase-30-pathfinding/day-553-queries-as-jobs.md)
554. [Off-Mesh Links: Jumps, Ladders and Doors](phase-30-pathfinding/day-554-off-mesh-links.md)
555. [Path Following and Steering](phase-30-pathfinding/day-555-path-following-and-steering.md)
556. [Local Avoidance](phase-30-pathfinding/day-556-local-avoidance.md)
557. [The Crowd Manager](phase-30-pathfinding/day-557-the-crowd.md)
558. [Dynamic Obstacles and Tile Rebuilds](phase-30-pathfinding/day-558-dynamic-obstacles-and-tile-rebuilds.md)
559. [Tile Streaming and Large Worlds](phase-30-pathfinding/day-559-streaming-tiles-and-large-worlds.md)
560. [Navigation in the ECS](phase-30-pathfinding/day-560-navigation-in-the-ecs.md)
561. [Grid Navigation for 2D and Tile Games](phase-30-pathfinding/day-561-two-dimensional-grids.md)
562. [Navigation in Scripts](phase-30-pathfinding/day-562-navigation-in-scripts.md)
563. [Navigation in the C API](phase-30-pathfinding/day-563-navigation-in-the-c-api.md)
564. [Debug Draw and Tools](phase-30-pathfinding/day-564-debug-draw-and-tools.md)
565. [The Demo Scene and Benchmarks](phase-30-pathfinding/day-565-demo-and-benchmarks.md)
566. [Windows: Navigation on the PC (the user's day)](phase-30-pathfinding/day-566-windows.md)
567. [macOS: Navigation on the Mac (the user's day)](phase-30-pathfinding/day-567-macos.md)
568. [Docs, Tutorials, Closing Runs and the Phase Review](phase-30-pathfinding/day-568-docs-tutorials-closing-runs-and-review.md)

## Decisions (proposed 2026-12-16 by Claude when the days were written; the user may change any, and Day 541's spikes confirm or contradict each with measurements)

- **Own implementation, no library (confirmed by the user, 2026-12-16: "Let's do our own"; Recast & Detour, including for the baker alone, was considered and declined).** The zero-third-party rule applies; the builder is a Recast-style pipeline (voxelize, compact, erode, regions, contours, polygons, detail) written with the engine's types. Recast & Detour stay a reference for the structure and the terms, not a dependency.
- **Determinism: the physics rule.** The voxel stages are integer arithmetic; the geometry and query code uses `+ - * / Sqrt` only, fixed orders and ordered merges, so the blob bytes and the paths are equal on Linux, Windows and macOS x86-64 (arm64 is compared and any difference recorded, as for physics), and replays and lockstep networking can rely on a path. The thread count never changes a result.
- **3D tiled navigation mesh first; a grid for 2D** (Day 561), both behind one `Status`, `Filter` and ticket vocabulary so the path service and the crowd accept either.
- **A tile cache for dynamic worlds** (Day 558): the baked tile keeps its compact layer data so an obstacle rebuilds only the late stages, a few tiles per frame on the job system.
- **Queries are jobs**: tickets, a per-frame node budget, sliced searches, results published at the sync point in ticket order.
- **Large worlds: tiles stream** (Day 559, add and remove at the sync point, a memory budget, a coarse tile graph); the world-streaming policy that decides what to load stays the feature-parity project.
- **CPU only, portable**: no RHI, no shaders; nothing to reset on a device loss.

## Out of scope

Animation-driven root motion on the path (the follower exposes velocities and link events only), flying and swimming volumes (a 3D voxel navigation space), hierarchical planners above the coarse tile graph, learned or utility-AI behaviors, and the world streaming policy (the feature-parity project).

## Open questions

None for the user now; Day 541 may start once the user has read the proposed decisions above.
