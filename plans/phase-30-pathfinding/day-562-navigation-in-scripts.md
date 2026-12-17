# Phase 30 / Day 562 — Navigation in Scripts

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Days 553, 557, 560; Phase 27.

The script bindings, kept inside the scripting model: reads see the tick start, writes are commands merged at the sync point.

## Tasks

- [x] `nav.*` bindings registered with the registry and each marked `pure`, `world-read`, `world-write` or `main-thread-only`: `nav.find_path(from, to, filter)` (world-read; returns a ticket and completes as an event, never a block), `nav.nearest_point`, `nav.raycast`, `nav.random_point` (with the world's seeded stream), `nav.set_goal(entity, point)`, `nav.stop(entity)`, `nav.add_obstacle` and `nav.remove_obstacle` (world-write commands), `nav.set_link_enabled`.
- [x] Events: `on_nav_arrived`, `on_nav_blocked`, `on_nav_path_failed` delivered one tick later at the sync point like every event; a latent `nav.walk_to(entity, point)` built on `wait_event` so a script writes `nav.walk_to(npc, p)` and the coroutine resumes on arrival without blocking a thread.
- [x] The determinism check: the script test worlds compare hashes at 1 to 16 threads with navigating scripted agents; a binding that reads outside the tick start fails the existing registry check.
- [x] `docs/reference/script-api.md` regenerated from the registry; the scripting guide gets a `nav` section.
- [x] Hostile scripts: a script asking for 100,000 paths in a tick is limited by the per-tick request budget and the node budget (`Status`), never a stall; a script handing NaN or a stale entity gets an error value.
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code; quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean with warnings as errors, unity on and off, and with both Linux compilers.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 30); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); a `build.conf` only where the scan is wrong (`vsebuild explain`); code formatted by `scripts/format.sh <files>`.
- [x] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference` output committed, the guide page `docs/guide/navigation.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** Scripts can ask for paths and send agents walking, and the world state stays the same at any thread count.

## Notes

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").

## Post-implementation code review

`/code-review high`: 6 findings. Fixed: the per-entity query count was only restarted in the main loop, so event handlers and wake-ups shared one counter; the first fix restarted it at every switch, which the commit security review showed lets an entity with many events exceed its limit; it now lives in a per-partition table keyed by the entity's stable id and emptied at the start of the tick (`PartitionContext::query_counts`, `CountQuery`), with a test where twenty events reach one entity and eight queries are answered (not run against the earlier reset); malformed arguments no longer spend the quota; the hostile test now checks the NaN, filter and radius errors before the quota is used up (and the day also checks that twelve entities in one partition are each answered); the `ARCHITECTURE.md` line lists `ecs` and `storage`; day file, `STATUS.md` and `KNOWN-ISSUES.md` updated. Declined: a query is built per call (up to 8 node-pool allocations per entity per tick); a per-thread cached query is left to a profile (KNOWN-ISSUES). The new event-wake reset has no test that fails without it.

Deviations: `nav.find_path` is a bounded synchronous query counted against a per-entity limit, not a ticket that completes as an event; `nav.walk_to` sets the goal and the script waits with `wait_event('on_nav_arrived')` (the script module has no way to define a navigation-aware wait); `nav.add_obstacle` and `nav.remove_obstacle` are `component.add` plus `nav.set_obstacle_enabled`; an entity goal is set through components; save/load is unchanged. New target `engine/script_navigation`, service slot 4, command kinds 140-143.

Runs: plain `ran 1024 of 5342 tests (phases: 3 6 12 27 29 30; flavors: plain ...)`, asan `ran 948 of 4408`, tsan `ran 771 of 4037`, docs `ran 13 of 5342`, 0 failed (reduced). Pages: `docs/guide/scripting.md`, `docs/reference/script-api.md`, `docs/reference/script_navigation.md`.
