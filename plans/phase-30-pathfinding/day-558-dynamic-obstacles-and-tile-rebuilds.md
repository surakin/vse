# Phase 30 / Day 558 — Dynamic Obstacles and Tile Rebuilds

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Days 548, 550, 553, 557.

A world that changes: a crate dropped, a wall that appears, and the mesh and the paths that notice.

## Tasks

- [ ] `nav::TileCache`: the layer data kept from the bake (the compact height field of each tile, compressed, with the area and region state before polygons), so a change rebuilds only the stages from "mark obstacles" on, which is cheap enough to do in a frame or two.
- [ ] `AddObstacle` (cylinder, box, oriented box) and `RemoveObstacle` returning a handle; the obstacle marks the spans it covers as not walkable (or as an area), queued as a rebuild of the tiles it touches (`TileGrid` query, Day 543), processed at most `nav.tile_rebuilds_per_frame` per frame on the job system, replaced tiles swapped in at the sync point with a new salt.
- [ ] Path repair: every corridor and sliced query that holds a reference to a replaced tile sees `Stale`; the crowd replans the affected agents the next frame (`Crowd` rule of Day 557), without all agents replanning at once (a per-frame cap, oldest first).
- [ ] Geometry changes beyond obstacles: `RebuildRegion(bound)` from the geometry sources again (a door mesh removed, a level piece moved) for editors and for streaming.
- [ ] Tests: a corridor blocked by an obstacle makes agents take the other route, removing it restores the first; a tile rebuilt while 100 agents walk over it; obstacle churn (add and remove 1,000 times) leaks nothing (the arena counters and asan); the rebuilt tile equals a fresh bake with the obstacle present, byte for byte.
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code; quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean with warnings as errors, unity on and off, and with both Linux compilers.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 30); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); a `build.conf` only where the scan is wrong (`vsebuild explain`); code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference` output committed, the guide page `docs/guide/navigation.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** A moving obstacle changes the walkable surface within a frame or two and the agents route around it.

## Notes

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").

## Post-implementation code review

(to be written when the day is done)
