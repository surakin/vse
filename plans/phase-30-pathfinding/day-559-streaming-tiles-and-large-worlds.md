# Phase 30 / Day 559 — Tile Streaming and Large Worlds

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Days 550, 558; Phases 18, 19.

A world bigger than memory: tiles added and removed with the world, and a cheap long-distance search.

## Tasks

- [ ] `NavMesh::AddTile(blob tile)` and `RemoveTile(x, z)` at any time (applied at the sync point), tiles loaded from the asset manager by the same ids the world cell uses; a memory budget (`nav.tile_memory_mb`) with a least-recently-needed eviction of the tiles no agent or query needs; the hook the world streaming of Phase 35 will call, with no streaming policy built here.
- [ ] Queries across a missing tile: the search treats the border of an absent tile as a closed edge and reports `PartialPath` with the tile coordinate it needed, so the caller can load it (`RequiredTile`).
- [ ] A coarse graph over tiles (tile portals as nodes, built when a tile is linked) for the long-distance search: `FindPath` for a goal farther than N tiles first plans over the coarse graph and then refines the corridor over the near tiles; the result for a goal within the same tile is unchanged.
- [ ] The blob's directory supports opening only the tiles asked for (the file or the pak is read by range through the asset layer), so a large world does not read all tiles at start.
- [ ] Tests: a 64 by 64 tile world baked once and loaded tile by tile; a path across 30 tiles with the middle ones loaded late; eviction while a query holds a tile (the query ends `Stale`, no crash, asan); the coarse path and the full A* give the same length on a maze within a stated factor.
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code; quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean with warnings as errors, unity on and off, and with both Linux compilers.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 30); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); a `build.conf` only where the scan is wrong (`vsebuild explain`); code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference` output committed, the guide page `docs/guide/navigation.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** Tiles stream in and out, a long path crosses a world of many tiles, and memory stays within its budget.

## Notes

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").

## Post-implementation code review

(to be written when the day is done)
