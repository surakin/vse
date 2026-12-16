# Phase 30 / Day 555 — Path Following and Steering

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Days 551, 553.

An agent that walks a path: the corridor kept up to date as it moves, corner smoothing and a speed profile.

## Tasks

- [ ] `nav::PathCorridor`: the polygon corridor an agent holds, with `MovePosition` (slides along the surface and trims the corridor), `OptimizePathTopology` (a short bounded re-search to shortcut the corridor) and `OptimizePathVisibility` (a raycast toward the next corner), each with a stated cost per call.
- [ ] `nav::PathFollower`: the target corner, the steering vector toward it with the look-ahead of a few meters, arrival slowing, and an off-mesh traversal state machine (approach, take the link by an animation or a callback, land).
- [ ] A kinematic move (position and velocity limited by an acceleration and a turn rate) that keeps the agent on the mesh height; the step is a fixed time step, the same as physics', so replays match.
- [ ] Replan rules: when the target moves more than a distance, when the corridor is invalid, when the follower is blocked; each rule is an option with a test.
- [ ] Tests: an agent walks a corridor with corners and reaches the goal within a tolerance; the position never leaves the mesh; the path is the same every run; a target moved mid-walk; a stuck agent behind a wall reports it.
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code; quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean with warnings as errors, unity on and off, and with both Linux compilers.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 30); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); a `build.conf` only where the scan is wrong (`vsebuild explain`); code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference` output committed, the guide page `docs/guide/navigation.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** A single agent follows a path to a goal smoothly and stays on the mesh.

## Notes

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").

## Post-implementation code review

(to be written when the day is done)
