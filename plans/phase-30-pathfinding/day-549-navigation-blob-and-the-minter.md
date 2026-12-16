# Phase 30 / Day 549 — The Navigation Blob and the Minter

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Days 547, 548; Phase 22 (the blob container and `asset_mint`).

The baked mesh as an asset: a versioned, deterministic, checked blob, and a command that bakes a level into it.

## Tasks

- [x] The `NAVM` blob format in the asset container: header (version, agent types, tile grid, bound), a directory of tiles each with its own checksum, the tile payload of Day 548; written by `nav::WriteBlob` into a `Vector<byte>`, deterministic: the same inputs and the tool version give identical bytes.
- [x] `nav::OpenBlob` (built as `nav::NavBlobView::Open`, `engine/navigation/nav_blob.h`): an untrusted-input check of every size, offset, index, polygon limit, neighbor symmetry and area id before use, a version it does not know refused, never an abort; tiles are read in place from a `SharedBytesPtr` (no copy), as `HGHT` is.
- [x] `asset_mint bake-nav <level> --agent <name>...` (and the `.nav.src` text source naming the geometry, the agent types, the cell sizes and the area volumes), a remint target in the pack flow, and the safe-edit and version rules of `asset_mint` (Phase 22). **Built as** `asset_mint bake-nav SOURCE.nav.src OUTPUT.blob` with the agents in the source; geometry is `terrain` and `box` lines; not in the pack flow and no mesh geometry yet (KNOWN-ISSUES.md).
- [x] Determinism test: bake a fixture level twice, on 1 and 16 threads, and compare the bytes and a golden hash stored in the repo; the same golden on Windows and macOS is the user's check on Days 566 and 567.
- [x] Hostile-blob suite: truncations at every offset of a small blob, bit flips, absurd counts, a neighbor that points outside the tile, a self-referencing polygon: all refused with a status, run under asan.
- [x] A small fuzz target (the repo's existing fuzz pattern) over `OpenBlob`. **Built as** a seeded random-damage test in `tests/navigation/blob_test.cpp` (the repo's reader tests use this form).
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code; quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean with warnings as errors, unity on and off, and with both Linux compilers.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 30); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); a `build.conf` only where the scan is wrong (`vsebuild explain`); code formatted by `scripts/format.sh <files>`.
- [x] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference` output committed, the guide page `docs/guide/navigation.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** A level bakes to a deterministic blob that opens only if it is valid, and the bytes are pinned by a golden hash.

## Notes

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").

## Post-implementation code review

Runs: plain `ran 839 of 5212 tests (phases: 3 22 30; flavors: plain; ...)`, asan `ran 779 of 4278 tests (phases: 3 22 30; flavors: asan; ...)`, docs 13 of 13; 0 failed; Clang unity and GCC unity-off build clean. (An earlier asan run found a new/delete mismatch in the minter, fixed with `MakeUnique`.) Pages touched: `docs/guide/navigation.md`, `docs/reference/`.

`/code-review high`: 6 findings, all fixed.
- A flat world (`max_y == min_y`) was written but refused by `Open`: now accepted (test added).
- The reader rebuilds the grid from the header and the writer never checked it could: both use one `RebuildGrid`, and the writer refuses a grid that does not rebuild.
- `CheckTile` demanded strictly convex corners, so a collinear corner from the loose ear-clipping fallback would fail a whole bake: now `LeftOn` plus positive area.
- Padding bytes between payloads were unchecked: must be zero now (the fixture has no padding, so the test only runs where a tile needs it; recorded as such).
- The header layout table was mangled by clang-format: rewritten as aligned lines.
- STATUS.md and this record: written.
