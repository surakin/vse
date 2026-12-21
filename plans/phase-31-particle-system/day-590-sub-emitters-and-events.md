# Phase 31 / Day 590 — Sub-Emitters and Events

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Days 575, 577, 579, 589.

A spark that lands makes a splash; a firework shell bursts. Effects are made of emitters that cause emitters.

## Tasks

- [ ] Events: `ParticleEvent` (the emitter, the kind: `Birth`, `Death`, `Collision`, `Finished`, the position, the velocity, the particle's colour and its spawn index) collected per step in a bounded queue (the oldest dropped and counted), delivered at the sync point in emitter order, one tick later; an emitter chooses which kinds it raises (none by default, so a smoke plume costs nothing).
- [ ] Sub-emitters in the description: on `Death` or `Collision` of a particle an emitter may spawn a count of particles of another emitter at that point, inheriting the velocity by a factor and the colour; a link is `(kind, emitter, count, probability, inherit)`; the graph of links must be acyclic and at most 3 deep (`Validate` refuses a cycle and a depth over the limit); the source form of Day 571 reserved the fields and this day enables them.
- [ ] The CPU path: the sub-emitter's spawns are appended to its ring during the step in the fixed order (parent's slot order), with spawn indexes taken from the child's counter so the result is a function of the parent's state only.
- [ ] The GPU path: the parent's compute pass appends the death and collision points to an append buffer with a counter, and the child's spawn pass reads the counter through an **indirect dispatch** (Day 577) and writes the new particles; the counter is also read back with a delay of frames for the CPU's bookkeeping of the child's window (a conservative upper bound is used meanwhile: the window is known to be at most `parent_count * count`); the order of the append is not deterministic across runs, so the spawn index of the children on the GPU is the append slot and the oracle test compares sets (counts and positions sorted), not orders.
- [ ] Events to other systems stay behind interfaces: audio reaches them as `AudioSource` triggers through the scripting service slot or the game; a decal system is not built; the C API and scripts receive `particles` events at Day 591 and Day 592.
- [ ] Tests: a fountain whose drops splash (children spawned equal the number of landings, counted on the CPU path exactly and on the GPU path within one percent); a cycle and a depth-4 chain are refused; the events arrive one tick later in order; the thread-count hash equality with sub-emitters on the CPU path.
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code (every GPU owner and the scheduler do; tsan GPU tests are skipped by the existing environment switch); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean (warnings are errors) with both compilers (`--compiler=gcc` too) and with unity on and off.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 31); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference --root .` output committed, the guide page `docs/guide/particles.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** Emitters cause emitters and raise events on both simulators, with cycles refused and the counts proven.

## Notes

- Written 2026-12-19 with the phase plan; the decisions are in `plans/phase-31-particle-system.md` ("Decisions").
- GPU sub-emitter order is not deterministic (an append), so the guarantee is the set of particles, not their order; the guide says so next to the hash rule.

## Post-implementation code review

(To be filled in when the day is done.)
