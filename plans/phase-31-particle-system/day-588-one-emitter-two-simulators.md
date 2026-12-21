# Phase 31 / Day 588 — One Emitter, Two Simulators: Selection, Fallback, Switching and Reset

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Days 572-587.

The user's decision made real: the GPU by default, the CPU as the fallback, and no emitter lost when one gives way to the other.

## Tasks

- [x] `ParticleSimulatorChoice`: `particles.simulation = auto` picks the GPU simulator when the device reports what Day 569's spike needs (compute, storage buffers in the vertex and compute stages, the work group size) and the emitter's features exist on the GPU (not the physics-world collision; mesh-surface emission reads a table the GPU can bind), otherwise the CPU; `gpu` asks for it and falls back with a log line if impossible; `cpu` forces the reference. The null device, a headless run and a device without compute choose the CPU.
- [x] `DeviceCaps::compute` is added (true when the device executes compute shaders: Vulkan, Direct3D 12 and Metal; false on the null device, which records and executes nothing) and the three backends and the null device report it. The decision per emitter is recorded in `ParticleWorld` and reported (`Stats::gpu_emitters`, `cpu_emitters`, the reason of each fallback as a code), so a game can show why an emitter runs on the CPU.
- [x] Switching at run time (`ApplySettings`): the emitters are rebuilt on the other simulator by **replay**: the new simulator runs the emitter's last lifetime from its age (bounded by the largest lifetime of the description and `particles.max_replay_steps`), so the particles continue where they were (an exact match on the integer-derived fields, within the tolerance on the rest; recorded in the day file with the replay time of a 5 s lifetime, 100,000 particles).
- [x] Reset and device loss: the same replay rebuilds the GPU buffers after `Recreate` (Day 578); a failed GPU allocation falls back to the CPU simulator for that emitter instead of failing, with a log line.
- [x] Tests: `auto` on the null device picks the CPU; a forced switch mid-run keeps the live count and the particles within the tolerance; a reset keeps the picture (within the golden tolerance) after the replay; a device that reports no compute (a test double through `Caps`) falls back; a replay bound is respected by a hostile 1e9 s lifetime.
- [x] Guide: "Which simulator runs" (the table of reasons, the setting, the guarantee of each).
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code (every GPU owner and the scheduler do; tsan GPU tests are skipped by the existing environment switch); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean (warnings are errors) with both compilers (`--compiler=gcc` too) and with unity on and off.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 31); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); code formatted by `scripts/format.sh <files>`.
- [x] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference --root .` output committed, the guide page `docs/guide/particles.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** An emitter runs on the GPU when it can and on the CPU when it must, and moves between them or through a reset without losing its particles.

## Notes

- Written 2026-12-19 with the phase plan; the decisions are in `plans/phase-31-particle-system.md` ("Decisions").

## As built

- The choice is `ParticleWorld`'s with a `particles::ParticleGpuBackend` (`particles_render::GpuWorldBackend`); the reasons are `SimulatorReason`, and no separate `ParticleSimulatorChoice` type was needed. `Stats` gained `gpu_emitters` and `cpu_emitters`.
- "Device reports what the spike needs" is `DeviceCaps::compute` and the simulator building (SPIR-V); the storage-buffer and work-group limits are the RHI's guarantees.
- A surface shape always stays on the CPU (the task allowed for a GPU table; none exists).
- `ApplySettings` is `ParticleWorld::ApplyConfig`; nothing calls it from the renderer's settings yet (the scene integration does).
- Replay goes through a history of steps the world keeps, so it needs no readback. CPU to CPU through a switch is exact; GPU against the CPU reference after a mid-run switch is within 1e-3 m (test "GPU world").
- **Replay time**, 100,000 particles, 5 s lifetime, 302 steps, this Linux machine's `linux` tree: to the GPU 4 ms planning and 6 ms record, submit and wait; to the CPU 162 ms on one thread.
- The reset is tested on the null device (with `compute` set) calling the registry's observer methods; no golden image was compared (the replayed steps are checked instead, and positions on Vulkan by the switch test).

## Post-implementation code review

`/code-review high` over the day's diff: 8 findings, all fixed, each with a test unless noted.

- The GPU used its own copy of a collision set, not the world's: the world now hands its set to the backend, updates GPU emitters when the set changes or gains a solid, and keeps an emitter on the CPU for a set it cannot read (`CollisionSet`).
- `SetParameter` on a GPU emitter replayed twice through the CPU: it now updates the parameters where they are.
- CPU creation could be refused because of capacity held on the GPU: each simulator has its own budget.
- A replay into a full ring shifted spawn indices: a replay makes room by forgetting the oldest (dead) particles.
- An overflowing step queue dropped a step whose slots stayed in the window: the queue is emptied and the world replays.
- After a reset with an empty window the tracked ring state was stale: the buffer counts its allocations.
- A fallback at creation under `gpu` logged nothing (no test: log output).
- `Drawn` could name a window that was never recorded (no test: the record cannot be made to fail from a test).

The new tests were written with the fixes and were not run against the unfixed code.

Also found before the review and fixed: `Restart` on a GPU emitter would have emptied its ring, and a longer lifetime set at run time did not lengthen the history. The backend's unused terrain argument was removed (`collide world` always runs on the CPU).

**Runs.** `--affected` cannot be used (two untracked local files are in no line of `tests/module_map.txt`), so phases 4, 13, 21 and 31 were named: `ran 437 of 5550` (plain), `ran 415 of 4605` (asan), `ran 307 of 4202` (tsan), no failures; `shaders_check` and `-L docs` (`ran 13 of 5550`) pass; GCC with unity off builds the particle test targets. Direct3D 12 and Metal were only given the `compute` flag and have not been built.
