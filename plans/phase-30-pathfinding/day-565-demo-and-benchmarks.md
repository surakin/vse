# Phase 30 / Day 565 — The Demo Scene and Benchmarks

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Days 541-564.

One scene that uses everything, and the numbers.

## Tasks

- [ ] `game/navigation_demo`: a level with stairs, a ramp at the slope limit, a bridge over a street (two layers), water as a costly area, a door that opens and closes, a jump gap with a link, a movable crate as a dynamic obstacle, a crowd of 200 agents crossing a plaza in a ring and a few scripted walkers; keyboard and mouse to place a goal and to push the crate; `--frames N` and `--hash` for tests.
- [ ] The demo bakes its mesh at build time through `asset_mint bake-nav` (a generated step in its `build.conf`), so the build proves the minter.
- [ ] Hash tests at 1, 2, 4 and 16 threads, a screenshot test, a window test on Wayland and X11 and the reset-free check (no GPU object of its own).
- [ ] `game/navigation_bench`: bake time per tile and per square kilometre, tile rebuild time, path queries per second (short, medium and across the whole level), crowd step time for 100, 500 and 1,000 agents, memory per tile; the numbers are written in the day file and in `docs/guide/navigation.md`, and a regression check compares them to a stored baseline (as the script bench does).
- [ ] Tests and docs: the demo's hashes in the guide; the demo and the bench appear in `ARCHITECTURE.md` and `tools/module_deps_check/modules.txt`.
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code; quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean with warnings as errors, unity on and off, and with both Linux compilers.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 30); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); a `build.conf` only where the scan is wrong (`vsebuild explain`); code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference` output committed, the guide page `docs/guide/navigation.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** A playable demonstration of every feature runs deterministically and its costs are measured and recorded.

## Notes

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").

## Post-implementation code review

(to be written when the day is done)
