# Phase 31 / Day 576 — The CPU Scheduler: Many Emitters, Budgets and Equal Results at Any Thread Count

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Days 572-575, Phase 2 (jobs).

A world of emitters, stepped on the job scheduler.

## Tasks

- [x] `ParticleWorld` (`particles/particle_world.h`): owns the emitters (by `ParticleHandle`, generational, the lowest free slot reused), `Play`, `Stop`, `Burst`, `SetTransform`, `SetParameter`, and `Update(dt)` which advances every emitter by whole fixed steps; the emitters' steps run as jobs, one job per emitter or per slice of a large emitter (a large emitter splits its ring into slices with a fixed slice size, not a size from the thread count).
- [x] A fixed merge order: events, statistics and the world hash are combined in emitter order, not in completion order; the hash at 1, 2, 4 and 16 threads is equal on every reference scene.
- [x] Budgets: the world budget (`particles.max_particles`), the per-emitter capacity; when a world is over budget the lowest-priority emitters are throttled first (a priority in the description, then the creation order), spawns are dropped by a fixed rule and counted; the quality level scales spawn rates by a fixed rule.
- [x] Hostile inputs: ten thousand emitters of capacity one million are refused by the budget with a status (never a huge allocation); a description changed while playing (`SetParameter`) is validated again; a destroyed handle is stale and refused.
- [x] Time: a long frame is clamped to `particles.max_steps_per_update` steps (the rest is dropped, counted), so a hitch cannot spiral; the simulation clock is the caller's (no wall clock inside the module).
- [x] Tests: the hash equality at 1 to 16 threads for 200 emitters; the throttle order; handle reuse; a stress run of 1,000 emitters created, played and destroyed at random from a seeded generator; tsan and asan runs.
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code (every GPU owner and the scheduler do; tsan GPU tests are skipped by the existing environment switch); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean (warnings are errors) with both compilers (`--compiler=gcc` too) and with unity on and off.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 31); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); code formatted by `scripts/format.sh <files>`.
- [x] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference --root .` output committed, the guide page `docs/guide/particles.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** A world of emitters steps on the scheduler to the same hash at any thread count, within its budgets and clamps.

## Notes

- Written 2026-12-19 with the phase plan; the decisions are in `plans/phase-31-particle-system.md` ("Decisions").

## Post-implementation code review

`/code-review high`: 7 findings.

- Fixed: `SetParameter` could leave the collision arrays half-sized after a failed allocation (the guard tests all four now); a stopped emitter's schedule clock runs on, so `Restart` was added to fire a pooled one-shot again (test), and `Stop`/`Play` are documented; the determinism test compared an empty world with itself (now the null-scheduler path and a throttled scene at 0, 1, 2, 4 and 16 threads are compared); the include order; the `Hash` comment; STATUS.md and this file.
- Documented, not changed: a throttled emitter drops a manual `Burst` and counts it in `throttled` (the `Burst` comment says so).
- Deviations from the plan: the priority is a field of `EmitterOptions`, not of the description (no third change of the blob); emitters are not split into ring slices (one job per emitter gives equal hashes already); there are no events to merge before Day 589.

Runs: plain `ran 299 of 5477 tests (phases: 3 31; flavors: plain; ...)`, asan `ran 286 of 4534`, tsan `ran 109 of 4163`, `-L docs` 13 of 13; 0 failed (reduced); GCC non-unity clean.
