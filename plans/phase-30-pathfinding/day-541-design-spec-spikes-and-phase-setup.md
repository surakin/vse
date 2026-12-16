# Phase 30 / Day 541 — Design Spec, Spikes and Phase Setup

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Phases 17, 18, 22, 25, 27, 28.

Settle the navigation design before any code, and start the phase: the representation, the determinism rule, the module, the query vocabulary and the numbers that follow from measurements.

## Tasks

- [x] Write `docs/superpowers/specs/2026-12-NN-navigation-design.md`: the navigation mesh (tiles, polygons, detail mesh), agent types and areas, the bake pipeline, the blob, the query vocabulary, the dynamic tile layer, the crowd, the ECS, script and C API surfaces, the reset-free rule (CPU only), determinism and threading.
- [x] **Spike 1, the representation:** a tiled navigation mesh over voxelized walkable surfaces against a waypoint graph and a plain grid; write the cost model (bake time, memory per square kilometre, query cost, rebuild cost of one tile, fit for terrain, stairs and multi-storey floors) and pick. Expected pick: tiled mesh for 3D, a grid as the 2D variant (Day 561).
- [x] **Spike 2, the own builder (the user decided 2026-12-16: our own implementation, no library, not even Recast for the baker):** build a throwaway voxelizer and region builder over one test level and measure the bake of a 256 by 256 m tile set; the numbers go in the spec as the baseline the later days are held to. Recast & Detour are the reference for structure and terms only.
- [x] **Spike 3, determinism cost:** the voxelizer and region steps in integers and the geometry steps with `+ - * / Sqrt` only, against free libm and fast math; measure the difference in bake time and query time; pick the rule. Expected pick: the physics rule, so the blob bytes and the paths are the same on Linux, Windows and macOS x86-64, and replays and lockstep can rely on a path.
- [x] **Spike 4, the search:** A* over polygon centres and edge midpoints with a binary heap node pool against the same over a grid; the sliced (resumable) form; the cost per expanded node; the per-query memory bound; the path quality after the funnel.
- [x] **Spike 5, tile size and cell size:** voxel cell, cell height, tile width in cells, border; what a 1 km square costs at 0.3 m cells; what a 0.5 m agent radius needs; pick defaults and document the formula.
- [x] Phase setup: `CURRENT_PHASE` becomes 30 in this commit; the module `engine/navigation` is created (a CMake-free directory the scan finds; `tests/navigation/`), with its layer in `ARCHITECTURE.md` (above `spatial`, `ecs`, `jobs`; it may read `physics` and `asset` through interfaces, never the reverse) and its line in `tools/module_deps_check/modules.txt`, `tests/module_map.txt`, `docs/reference/modules.txt`; the settings the spec lists are declared in the next days, not here.
- [x] `PLAN.md`: assumption #35 (navigation: tiled mesh, own implementation, the determinism rule, one module; the rule that no game writes a private A* or `walk to` scan) and the progress-log entry; `CLAUDE.md` gets the matching bullet in "Hard architectural constraints" when the first API lands (Day 550), not now.
- [x] Adjust Days 542-568 if a spike changed their scope; record which.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (a planning and spike day: no `/code-review`; code written for a spike is deleted, or kept under `tests/` or `tools/` only if it has a test).

**Done:** The navigation spec is written and committed with the five spike results, the phase has its module and its `CURRENT_PHASE`, and the plan matches the decisions.

## Notes

- Done 2026-12-16 (Linux): `docs/superpowers/specs/2026-12-16-navigation-design.md` with the five spikes; the spike program is kept beside it as `2026-12-16-navigation-spikes/spike.cpp` (throwaway, not built). Results: the own builder bakes a 256 by 256 m level at 0.3 m cells in 153 ms on one thread (voxelize 126 ms, 890,861 spans); the determinism rule costs nothing measurable (150-175 ms against 156-163 ms with fast math); A\* over a cell grid is 1.86 ms and 34,758 expansions per path against 0.039 ms and 794 for a polygon-sized graph; defaults 0.3 m cells, 0.2 m high, 64-cell tiles. No spike changed a later day's scope, so Days 542-568 stand as written. `CURRENT_PHASE` is 30; `PLAN.md` assumption #35 is added; the `CLAUDE.md` bullet waits for Day 550, as the day says. Spike 5's number for the tile cache (0.4 KB per m² uncompressed) is the open item of Day 558.

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").
- The user's open questions of the phase file are answered by this day with measurements: own or library, the determinism rule, 3D and 2D, large worlds, threading. The proposals in `plans/phase-30-pathfinding.md` ("Decisions") hold until a spike contradicts one.

## Post-implementation code review

`/code-review high` over Days 541 and 542 together (one diff): 7 findings, all fixed. Day 541's: `STATUS.md` was not updated (now is; it said the phase had not started). `WalkableCosine` uses libm `Cos` while the header claimed only `+ - * / Sqrt`: kept (once per bake, as physics' setup, the design's rule 2) and now stated in the code and the guide. See Day 542 for the rest.
