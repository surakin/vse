# Phase 30 / Day 557 — The Crowd Manager

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Days 553, 555, 556.

Many agents at once: goals, path requests, following and avoidance stepped together in a fixed order.

## Tasks

- [x] `nav::Crowd`: a pool of agents (`nav.max_agents`) each with a corridor, a follower, avoidance parameters and a goal; `AddAgent`, `RemoveAgent`, `SetGoal`, `SetVelocityTarget` (direct control), `Update(dt)`.
- [x] The step is a fixed pipeline with a fixed agent order (by agent id): collect goals and queue path requests (Day 553's service, with the per-frame budget), update corridors, find neighbors, compute the preferred velocity, avoid, integrate, and resolve the end positions; each stage is a job over agents in fixed chunks, each chunk reading the previous stage's output only.
- [x] Stuck and arrival handling: an agent that has not progressed for a window is repathed once, then reports `Blocked`; arrival is a radius around the goal; a group goal (several agents to one point) spreads them by a ring rule.
- [x] Agent types and filters per agent (a large agent uses the mesh of its type), and update frequency by distance (agents far from the camera or from any listener update at a lower rate: an option, off by default, because it must stay deterministic: the rate is a function of the tick, not of the thread).
- [x] Tests: 200 agents crossing a plaza arrive without overlaps beyond tolerance; state hashes after 600 steps are equal at 1, 2, 4 and 16 threads and equal across runs; removing an agent mid-step; the per-frame cost recorded for 100, 500 and 1,000 agents.
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code; quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean with warnings as errors, unity on and off, and with both Linux compilers.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 30); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); a `build.conf` only where the scan is wrong (`vsebuild explain`); code formatted by `scripts/format.sh <files>`.
- [x] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference` output committed, the guide page `docs/guide/navigation.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** A crowd of hundreds of agents reaches its goals without overlapping, in a result that is the same at any thread count.

## Notes

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").

## Post-implementation code review

`/code-review high` over the day's diff: 9 findings, all fixed or answered.

- **Off-mesh crossings (important):** the claim that the reported position stays at the link start is wrong for the follower's own crossings (`Position()` is the crossing position); the real defect was `manual_traverse`, which a crowd never completes. Fixed: `Validate(CrowdAgentParams)` refuses it (test: refusals case).
- **Arrived demoted to Waiting each tick (important), fixed:** the push-away threshold uses the larger of `settle_radius` and `arrive_radius`. Regression: `an agent that arrived by the follower's radius stays arrived` (fails with the old threshold).
- **Endless re-requests after a refused path (important), fixed:** five refusals in a row make the agent `Failed`; `AdoptPath` no longer changes the state when its arguments are refused. No dedicated test for the retry cap (a refusal needs an agent pushed off its route polygons at the moment the path arrives, which no scene here produces on demand); `AdoptPath`'s refusals are tested on the follower.
- **`Update` changed state on InvalidParam (nit), fixed:** a failed solve now leaves everybody still for the update. **`SetGroupGoal` partial effect (nit), fixed:** the centre is checked for every agent first; duplicates use a seen table; the quadratic sort is documented (groups of a few hundred). **Format, `Array<Vec3, 6>` (nits), fixed.** **Follower entry points untested (nit), fixed:** `Update` equals `Prepare` plus `Advance(nullptr)`; a huge chosen velocity stops at the goal; `AdoptPath` refusals, trimming and a partial route. **State docs (nit), fixed:** an empty path with `NotFound` is `Blocked`, other failures `Failed`; the `Aborts:` label is the scheduler's.

Per-update cost (debug build, 4 threads, one run): 100 agents 0.9 ms, 500 agents 6.5 ms, 1,000 agents 13.9 ms.

Runs: plain `ran 374 of 5291 tests (phases: 3 30; ...)`, asan `ran 365 of 4357`, tsan `ran 188 of 3986`, docs `ran 13 of 5291`; 0 failed (reduced runs). GCC, unity off: builds clean.
