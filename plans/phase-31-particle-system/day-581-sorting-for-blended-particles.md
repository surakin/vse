# Phase 31 / Day 581 — Sorting for Blended Particles

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Days 572, 579.

Alpha-blended particles need back-to-front order; additive ones do not.

## Tasks

- [ ] Sort modes per emitter: none (additive and premultiplied-additive), by distance (alpha), by age (oldest first or youngest first, which the ring already gives for free); the default follows the blend mode.
- [ ] The CPU path: a stable sort of the live particles by view depth into an index list per emitter (a key from the integer bits of the depth, a radix sort so equal depths keep the spawn order; deterministic, on the scheduler per emitter), uploaded with the particles.
- [ ] The GPU path: a bitonic sort of the keys (view depth, spawn index as the tie-break) in compute, padded to a power of two by the CPU-known window size, on the keys and an index buffer, not the particle data; the draw reads particles through the sorted indices; the cost of the sort at 4,096 to 262,144 keys recorded.
- [ ] Emitter-level ordering: emitters are drawn in a fixed order (a priority, then the creation order) and sorted against each other only by the emitter's bounds centre; the guide explains that particles of two emitters are not interleaved (the usual compromise) and how to merge two looks into one emitter if they must be.
- [ ] **The bitonic sort cost is measured here** at 4,096 to 262,144 keys (Day 569 filed it). Tests: the CPU sort is stable and ordered (a million random depths); the GPU sorted order equals the CPU's on the oracle scenes (the keys are integers, so the order is exact); a picture test of two overlapping alpha clouds, correct in front-to-back flips of the camera.
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code (every GPU owner and the scheduler do; tsan GPU tests are skipped by the existing environment switch); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean (warnings are errors) with both compilers (`--compiler=gcc` too) and with unity on and off.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 31); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference --root .` output committed, the guide page `docs/guide/particles.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** Blended emitters draw back to front on both simulators with the same order, and additive ones skip the sort.

## Notes

- Written 2026-12-19 with the phase plan; the decisions are in `plans/phase-31-particle-system.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
