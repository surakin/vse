# Phase 31 / Day 587 — One Emitter, Two Simulators: Selection, Fallback, Switching and Reset

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Days 572-586.

The user's decision made real: the GPU by default, the CPU as the fallback, and no emitter lost when one gives way to the other.

## Tasks

- [ ] `ParticleSimulatorChoice`: `particles.simulation = auto` picks the GPU simulator when the device reports what Day 569's spike needs (compute, storage buffers in the vertex and compute stages, the work group size) and the emitter's features exist on the GPU (not the physics-world collision; mesh-surface emission reads a table the GPU can bind), otherwise the CPU; `gpu` asks for it and falls back with a log line if impossible; `cpu` forces the reference. The null device, a headless run and a device without compute choose the CPU.
- [ ] `DeviceCaps::compute` is added (true when the device executes compute shaders: Vulkan, Direct3D 12 and Metal; false on the null device, which records and executes nothing) and the three backends and the null device report it. The decision per emitter is recorded in `ParticleWorld` and reported (`Stats::gpu_emitters`, `cpu_emitters`, the reason of each fallback as a code), so a game can show why an emitter runs on the CPU.
- [ ] Switching at run time (`ApplySettings`): the emitters are rebuilt on the other simulator by **replay**: the new simulator runs the emitter's last lifetime from its age (bounded by the largest lifetime of the description and `particles.max_replay_steps`), so the particles continue where they were (an exact match on the integer-derived fields, within the tolerance on the rest; recorded in the day file with the replay time of a 5 s lifetime, 100,000 particles).
- [ ] Reset and device loss: the same replay rebuilds the GPU buffers after `Recreate` (Day 578); a failed GPU allocation falls back to the CPU simulator for that emitter instead of failing, with a log line.
- [ ] Tests: `auto` on the null device picks the CPU; a forced switch mid-run keeps the live count and the particles within the tolerance; a reset keeps the picture (within the golden tolerance) after the replay; a device that reports no compute (a test double through `Caps`) falls back; a replay bound is respected by a hostile 1e9 s lifetime.
- [ ] Guide: "Which simulator runs" (the table of reasons, the setting, the guarantee of each).
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code (every GPU owner and the scheduler do; tsan GPU tests are skipped by the existing environment switch); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean (warnings are errors) with both compilers (`--compiler=gcc` too) and with unity on and off.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 31); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference --root .` output committed, the guide page `docs/guide/particles.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** An emitter runs on the GPU when it can and on the CPU when it must, and moves between them or through a reset without losing its particles.

## Notes

- Written 2026-12-19 with the phase plan; the decisions are in `plans/phase-31-particle-system.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
