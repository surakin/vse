# Phase 30 / Day 559 — Tile Streaming and Large Worlds

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Days 550, 558; Phases 18, 19.

A world bigger than memory: tiles added and removed with the world, and a cheap long-distance search.

## Tasks

- [x] `NavMesh::AddTile(blob tile)` and `RemoveTile(x, z)` at any time (applied at the sync point), tiles loaded from the asset manager by the same ids the world cell uses; a memory budget (`nav.tile_memory_mb`) with a least-recently-needed eviction of the tiles no agent or query needs; the hook the world streaming of the feature-parity project will call, with no streaming policy built here.
- [x] Queries across a missing tile: the search treats the border of an absent tile as a closed edge and reports `PartialPath` with the tile coordinate it needed, so the caller can load it (`RequiredTile`).
- [x] A coarse graph over tiles (tile portals as nodes, built when a tile is linked) for the long-distance search: `FindPath` for a goal farther than N tiles first plans over the coarse graph and then refines the corridor over the near tiles; the result for a goal within the same tile is unchanged.
- [x] The blob's directory supports opening only the tiles asked for (the file or the pak is read by range through the asset layer), so a large world does not read all tiles at start.
- [x] Tests: a 64 by 64 tile world baked once and loaded tile by tile; a path across 30 tiles with the middle ones loaded late; eviction while a query holds a tile (the query ends `Stale`, no crash, asan); the coarse path and the full A* give the same length on a maze within a stated factor.
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code; quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean with warnings as errors, unity on and off, and with both Linux compilers.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 30); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); a `build.conf` only where the scan is wrong (`vsebuild explain`); code formatted by `scripts/format.sh <files>`.
- [x] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference` output committed, the guide page `docs/guide/navigation.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** Tiles stream in and out, a long path crosses a world of many tiles, and memory stays within its budget.

## Notes

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").

## Post-implementation code review

Runs: plain `ran 396 of 5313 tests (phases: 3 30; flavors: plain; ...)`, asan `ran 387 of 4379`, tsan `ran 210 of 4008`, docs `ran 13 of 5313`, 0 failed (all reduced runs); GCC unity-off build clean; docgen lint at zero errors.

Built: `NavBlobView::OpenRanged` / `ReadTile` (directory-only open; a 4,096-tile blob opens by reading under a quarter of its bytes), `TileStreamer` (`nav_stream.h`: `Need`, `NeedAround`, `Update`, least-recently-needed eviction within `memory_bytes`, links of the blob added when both ends load), `NavMesh::BeginBatch`/`EndBatch`/`SetTileKnown`/`TileBytes`/`Revision`, `NavMeshQuery::RequiredTile`, `CoarseGraph` and `NavMeshQuery::SetCoarse`. Not built: loading by the world-cell ids through the asset manager (no world cell exists yet; any `ResourceReader` works).

The review gave 10 findings: 9 fixed with a regression test each, 1 partly declined.

- Fixed: the blob's off-mesh links never reached a streamed mesh (now added once both ends are on loaded polygons).
- Fixed: `LoadBlob` aborted on a ranged view (now `InvalidParam`).
- Fixed: the full search after a failed guided one inherited the guided search's spent budget (confirmed: it needed 279 against 234 before the fix).
- Fixed: `NeedAround` converted an unclamped float to `i32` (a huge radius is now clamped and means every tile).
- Fixed: `Recount` walked every tile after each load or eviction (now the tile and its four neighbours; one sort per `Update` for the victims).
- Fixed: a tile that failed to read stayed "known", so `RequiredTile` kept naming it (now the border is a wall).
- Fixed: a tile read late from the backlog could be evicted in the `Update` that read it (a tile read in a frame is protected in it).
- Fixed: `ReadTile` refused a null reader on a whole view.
- Fixed: doc comment wrapping (reformatted, reference regenerated).
- Declined in part: the bookkeeping finding was a reminder, done here; the coarse graph's ignorance of off-mesh links and the unverified content hash of a ranged open are recorded in `KNOWN-ISSUES.md`.

