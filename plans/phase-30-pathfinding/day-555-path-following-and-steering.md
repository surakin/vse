# Phase 30 / Day 555 — Path Following and Steering

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Days 551, 553.

An agent that walks a path: the corridor kept up to date as it moves, corner smoothing and a speed profile.

## Tasks

- [x] `nav::PathCorridor`: the polygon corridor an agent holds, with `MovePosition` (slides along the surface and trims the corridor), `OptimizePathTopology` (a short bounded re-search to shortcut the corridor) and `OptimizePathVisibility` (a raycast toward the next corner), each with a stated cost per call.
- [x] `nav::PathFollower`: the target corner, the steering vector toward it with the look-ahead of a few meters, arrival slowing, and an off-mesh traversal state machine (approach, take the link by an animation or a callback, land).
- [x] A kinematic move (position and velocity limited by an acceleration and a turn rate) that keeps the agent on the mesh height; the step is a fixed time step, the same as physics', so replays match.
- [x] Replan rules: when the target moves more than a distance, when the corridor is invalid, when the follower is blocked; each rule is an option with a test.
- [x] Tests: an agent walks a corridor with corners and reaches the goal within a tolerance; the position never leaves the mesh; the path is the same every run; a target moved mid-walk; a stuck agent behind a wall reports it.
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code; quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean with warnings as errors, unity on and off, and with both Linux compilers.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 30); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); a `build.conf` only where the scan is wrong (`vsebuild explain`); code formatted by `scripts/format.sh <files>`.
- [x] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference` output committed, the guide page `docs/guide/navigation.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** A single agent follows a path to a goal smoothly and stays on the mesh.

## Notes

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").

## Post-implementation code review

`/code-review high` over the day's diff: 7 findings, all fixed (one only partly tested).

- **A sliced search was corrupted by a local move on the same query (important), fixed:** `Flood` and `MoveAlongSurface` reset the node pool but left the sliced search active. They now drop it (`UpdateSliced` says `InvalidParam`); documented on `InitSliced`. Regression: `a sliced search is dropped by a local move on the same query` (aborts without the fix).
- **The landing polygon of a crossing was guessed (important), fixed:** it is the corridor's next polygon. (Found with it: standing on a link's start, the link was the first corner and the follower steered across the wall and back, forever; it now starts the crossing from the first corner. Regression: `a big step never jumps over the start of a link`.)
- **`replan_distance` measured against the last small move (important), fixed:** it is measured against the target the route was planned for (`planned_target_`). Regression: `a target that drifts in small steps is still followed`.
- **A corridor cut at its capacity looked like an arrival (important), fixed:** the corridor reports `Truncated()`, the follower plans again at the cut and a second cut at the same place ends `Blocked` (polygons that meet at one point cannot make headway). `corridor_polys` in the configuration. Regression: `a route longer than the corridor is walked to its end`.
- **Overshoot of a link start with a big step (nit), fixed:** the step is clamped to the link's start.
- **`MoveTarget` committed state before it knew the corridor accepted it, kept a stale `partial_` (nit), fixed.**
- **STATUS/day file (nit), done in this commit.**

Also found while testing (not by the review): `MoveAlongSurface` and `FindPolysAround` left the open list of an earlier search pointing into the reset pool, so the next `FindPath` aborted. Fixed (`open_.Clear()` before the reset); regression: `a path search after a local move does not trip over the old heap` (aborts without the fix).

Runs: plain `ran 356 of 5273 tests (phases: 3 30; flavors: plain; ...)`, asan `ran 347 of 4339`, tsan `ran 170 of 3968`, docs `ran 13 of 5273`; 0 failed (reduced runs). GCC, unity off: builds clean, the navigation tests pass.
