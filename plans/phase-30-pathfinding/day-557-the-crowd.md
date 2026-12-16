# Phase 30 / Day 557 — The Crowd Manager

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Days 553, 555, 556.

Many agents at once: goals, path requests, following and avoidance stepped together in a fixed order.

## Tasks

- [ ] `nav::Crowd`: a pool of agents (`nav.max_agents`) each with a corridor, a follower, avoidance parameters and a goal; `AddAgent`, `RemoveAgent`, `SetGoal`, `SetVelocityTarget` (direct control), `Update(dt)`.
- [ ] The step is a fixed pipeline with a fixed agent order (by agent id): collect goals and queue path requests (Day 553's service, with the per-frame budget), update corridors, find neighbors, compute the preferred velocity, avoid, integrate, and resolve the end positions; each stage is a job over agents in fixed chunks, each chunk reading the previous stage's output only.
- [ ] Stuck and arrival handling: an agent that has not progressed for a window is repathed once, then reports `Blocked`; arrival is a radius around the goal; a group goal (several agents to one point) spreads them by a ring rule.
- [ ] Agent types and filters per agent (a large agent uses the mesh of its type), and update frequency by distance (agents far from the camera or from any listener update at a lower rate: an option, off by default, because it must stay deterministic: the rate is a function of the tick, not of the thread).
- [ ] Tests: 200 agents crossing a plaza arrive without overlaps beyond tolerance; state hashes after 600 steps are equal at 1, 2, 4 and 16 threads and equal across runs; removing an agent mid-step; the per-frame cost recorded for 100, 500 and 1,000 agents.
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code; quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean with warnings as errors, unity on and off, and with both Linux compilers.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 30); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); a `build.conf` only where the scan is wrong (`vsebuild explain`); code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference` output committed, the guide page `docs/guide/navigation.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** A crowd of hundreds of agents reaches its goals without overlapping, in a result that is the same at any thread count.

## Notes

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").

## Post-implementation code review

(to be written when the day is done)
