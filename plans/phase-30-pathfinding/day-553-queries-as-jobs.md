# Phase 30 / Day 553 — Path Queries as Jobs

**Phase:** [Phase 30 — Pathfinding and Navigation](../phase-30-pathfinding.md)
**Depends on:** Days 550, 552; Phase 2 (the job scheduler).

A query never stalls a frame: requests are queued, run on the scheduler, resumed over frames, and the answer does not depend on how many threads ran it.

## Tasks

- [x] `nav::PathService`: `Request(start, end, filter, priority) -> QueryTicket`, `Poll(ticket)`, `Cancel(ticket)`; requests are processed in ticket order on the job system by `NavMeshQuery` objects taken from a per-thread pool, never the thread-count-dependent order of completion.
- [x] Sliced queries: `FindPath` in steps of N node expansions (`InitSliced`, `UpdateSliced`, `FinalizeSliced`), so one long search is spread over frames within a per-frame node budget shared by all tickets.
- [x] Results are published at the sync point of the frame in ticket order (the script and physics rule), so the world sees the same set of finished paths for any thread count and the answer is the same as the synchronous query.
- [x] Mesh changes during a sliced query: a tile replaced under a running query makes it return `Stale` and the service requeues it once; the test forces this with a rebuild between two slices.
- [x] Tests: 1,000 requests at 1, 2, 4 and 16 threads give byte-identical results and the same completion frame; cancel before, during and after; a sliced query equals the synchronous one; tsan clean; the frame budget respected (a measured upper bound on expansions per frame).
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code; quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean with warnings as errors, unity on and off, and with both Linux compilers.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 30); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); a `build.conf` only where the scan is wrong (`vsebuild explain`); code formatted by `scripts/format.sh <files>`.
- [x] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference` output committed, the guide page `docs/guide/navigation.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** Path requests run on the scheduler within a frame budget and finish identically at any thread count.

## Notes

- Written 2026-12-16 with the phase plan; the decisions are in `plans/phase-30-pathfinding.md` ("Decisions").

## Post-implementation code review

Runs: plain `ran 332 of 5249 tests (phases: 3 30; flavors: plain; ...)`, asan `ran 323 of 4315 tests (phases: 3 30; flavors: asan; ...)`, tsan `ran 146 of 3944 tests (phases: 3 30; flavors: tsan; ...)`, docs 13 of 13; 0 failed; Clang unity and GCC unity-off build clean. Pages touched: `docs/guide/navigation.md`, `docs/reference/`, `ARCHITECTURE.md`.

During the day: a tile replaced after a search closed some of its polygons left stale references in the finished route: `UpdateSliced` now checks the whole route and returns `Stale` (the sliced and service tile-change tests fail without it, checked).

`/code-review high`: 8 findings, all fixed or documented.
- Pools for `max_active` x `max_nodes` could reach tens of GB: the total is capped at `kMaxServiceNodes` (test with 4096 x one million).
- A search that finished early still charged its whole slice, starving lower priorities: further deterministic rounds hand the leftover out in service order (regression test: the frame spends the whole budget).
- The retry re-uses the first references, so it helps only when the changed tile was met mid-route: documented.
- `Poll`/`Cancel` shifted the ticket vector: entries are marked dropped and compacted in `Update`.
- A ticket from another service matched by id: tickets carry an owner (test).
- "Ticket order" wording is "service order" now; a wrapped doc comment; STATUS.md and day-file records: fixed.
