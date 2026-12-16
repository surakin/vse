# Phase 30 / Day 549 — The Navigation Blob and the Minter

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Days 547, 548; Phase 22 (the blob container and `asset_mint`).

The baked mesh as an asset: a versioned, deterministic, checked blob, and a command that bakes a level into it.

## Tasks

- [ ] The `NAVM` blob format in the asset container: header (version, agent types, tile grid, bound), a directory of tiles each with its own checksum, the tile payload of Day 548; written by `nav::WriteBlob` into a `Vector<byte>`, deterministic: the same inputs and the tool version give identical bytes.
- [ ] `nav::OpenBlob`: an untrusted-input check of every size, offset, index, polygon limit, neighbor symmetry and area id before use, a version it does not know refused, never an abort; tiles are read in place from a `SharedBytesPtr` (no copy), as `HGHT` is.
- [ ] `asset_mint bake-nav <level> --agent <name>...` (and the `.nav.src` text source naming the geometry, the agent types, the cell sizes and the area volumes), a remint target in the pack flow, and the safe-edit and version rules of `asset_mint` (Phase 22).
- [ ] Determinism test: bake a fixture level twice, on 1 and 16 threads, and compare the bytes and a golden hash stored in the repo; the same golden on Windows and macOS is the user's check on Days 566 and 567.
- [ ] Hostile-blob suite: truncations at every offset of a small blob, bit flips, absurd counts, a neighbor that points outside the tile, a self-referencing polygon: all refused with a status, run under asan.
- [ ] A small fuzz target (the repo's existing fuzz pattern) over `OpenBlob`.
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code; quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean with warnings as errors, unity on and off, and with both Linux compilers.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 30); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); a `build.conf` only where the scan is wrong (`vsebuild explain`); code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference` output committed, the guide page `docs/guide/navigation.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** A level bakes to a deterministic blob that opens only if it is valid, and the bytes are pinned by a golden hash.

## Notes

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").

## Post-implementation code review

(to be written when the day is done)
