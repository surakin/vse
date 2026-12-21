# Phase 31 / Day 591 — Particles from Scripts

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Days 576, 589-590, Phase 27 (scripting).

Game code plays effects from Lua without touching the simulation.

## Tasks

- [x] `script_particles` target (layer above `script`, `particles` and `ecs`; the pattern of `script_navigation`): the bindings `particles.play(entity)`, `stop(entity)`, `burst(entity, count)`, `spawn_at(asset, position, rotation)` (a one-shot effect with a handle), `set_parameter(entity, name, value)` for the declared parameters, `live_count(entity)` and `simulator(entity)` reads, each marked `pure`, `world-read`, `world-write` or `main-thread-only`; writes become commands 150 to 155 merged at the sync point in the fixed order (`docs/reference/script-api.md` is generated from the registry).
- [x] Events as script callbacks: `on_particle_collision`, `on_particle_death`, `on_particle_finished` delivered through the event path of Phase 27 one tick later, throttled by a per-partition limit; the particle's payload is a bounded table.
- [x] A service slot for the world-side piece (`script::kServiceParticles`), wired like the navigation one; a per-entity limit on `spawn_at` calls per tick (a hostile script cannot spawn a million effects); validators for every argument (a NaN position, an unknown parameter name, a handle that is stale).
- [x] The `docs` pages: the scripting guide's table of bindings and a short "Effects from scripts" section (reference style).
- [x] Tests: a script plays and stops an emitter; `spawn_at` creates a one-shot that finishes and is removed; the limit; a hostile script's calls are refused with statuses; the world hash is equal at 1, 4 and 16 threads, the way the navigation scripts test it.
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code (every GPU owner and the scheduler do; tsan GPU tests are skipped by the existing environment switch); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean (warnings are errors) with both compilers (`--compiler=gcc` too) and with unity on and off.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 31); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); code formatted by `scripts/format.sh <files>`.
- [x] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference --root .` output committed, the guide page `docs/guide/particles.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** Scripts play, stop and parameterise effects through commands merged at the sync point, with limits and hostile-input tests.

## Notes

- Written 2026-12-19 with the phase plan; the decisions are in `plans/phase-31-particle-system.md` ("Decisions").

## Post-implementation code review

`/code-review high`: 10 findings, all verified by reading and all fixed.

1. A `remove_when_done` entity was destroyed before its last events reached its script: it now lingers two updates.
2. A paused update left the delivered events in place, so they were sent again every frame: it clears them (`ParticleWorld::ClearEvents`).
3. A burst replaced a play or stop of the same tick: the control keeps the command and the burst count together.
4. The entity `spawn_at` returns was refused by every `particles.*` call: a new entity is accepted. A looping effect spawned this way could never be stopped later: `remove_when_done` now plays an effect once.
5. A one-shot that had not played yet (`play_on_start = false`) was destroyed: only one that has played is done.
6. A one-shot killed out of sight was never destroyed: `Ended` counts as done.
7. A new scale restarted a stopped effect: only another asset starts from the beginning.
8. Play, stop and parameter writes of two partitions were not counted as conflicts: they are writing command kinds.
9. A non-unit rotation was used as given: it is normalised.
10. The new reference page was untracked: it is in the commit.

Regression tests cover 1 to 7 (the finished event, the paused update, stop with burst, the new entity, the unplayed one-shot, the kill out of sight, the scale); they were not run against the unfixed code. 8 and 9 have no test of their own.

**Runs.** After the fixes, phases 13, 17, 18, 19, 22, 27, 30, 31: `ran 1948 of 5579 tests` (plain), `ran 1808 of 4634` (asan), `ran 1759 of 4228` (tsan), 0 failed; the gates, the script API page check and the C import samples passed; `-L docs` `ran 13 of 5579`, 0 failed; the GCC non-unity particle and script particle test targets built; format check clean. Scripts use commands 150 to 154.
