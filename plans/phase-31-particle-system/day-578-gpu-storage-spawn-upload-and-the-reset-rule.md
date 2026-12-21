# Phase 31 / Day 578 — GPU Storage, the Spawn Upload and the Reset Rule

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Days 572, 577, Phase 8.

The particles' home on the GPU, built to survive a reset because the CPU keeps what is needed to rebuild it.

## Tasks

- [x] `engine/particles_render` registered (layer above `renderer`): `GpuParticleBuffer` is a `GpuBuffer`-style owner (registered with `renderer::DeviceResources` at its tier, a `ScopedRegistration` member, `Release` and `Recreate`, never a handle cached past a frame): one storage buffer per emitter holding the ring in the layout of Day 572 (as structure of arrays in one buffer with fixed offsets, each array a multiple of the device's storage alignment) and a small control buffer (the window `first`, `count`, the emitter's age).
- [x] What the CPU keeps as the rebuild source: the emitter description, its seed, its age and the spawn schedule state (the accumulators), never the particles themselves: the particle at index *i* is a pure function of the description, the seed, *i* and the time, so a reset rebuilds the buffer by **replaying** the emitter's last lifetime (Day 588 does the replay on the GPU or the CPU); the owner states this rule in its header.
- [x] The per-step spawn record: for each fixed step the CPU writes the step's spawn range (`first_index`, `count`, the step's start time) into a small per-frame uniform or storage buffer (a mapped per-frame ring as `FrameResources` has), not the particles: the compute shader derives the particle parameters from `Random`, so the upload per frame is a few dozen bytes per emitter.
- [x] The ring's addressing on the GPU: slot = spawn index modulo capacity; the live window is `[first, first + count)` known to the CPU from the schedule and the lifetime upper bound (a particle with a shorter lifetime inside the window is dead and skipped); memory budget per emitter checked at creation against `particles.max_per_emitter`.
- [x] Tests (`tests/particles_render/gpu_buffer_test.cpp`): creation with its sizes and alignments, the spawn record upload, a reset through `tests/renderer/reset_rig.h` comparing the counts from `Device::Resources()`, a failed allocation reported by value, no leak (asan).
- [x] Guide: the storage layout and the reset rule in `docs/guide/particles.md` ("Where the particles live on the GPU").
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code (every GPU owner and the scheduler do; tsan GPU tests are skipped by the existing environment switch); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean (warnings are errors) with both compilers (`--compiler=gcc` too) and with unity on and off.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 31); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); code formatted by `scripts/format.sh <files>`.
- [x] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference --root .` output committed, the guide page `docs/guide/particles.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** A GPU particle buffer is created, fed with spawn records and rebuilt on a reset from the CPU-kept description and schedule.

## Notes

- Written 2026-12-19 with the phase plan; the decisions are in `plans/phase-31-particle-system.md` ("Decisions").

## Post-implementation code review

`/code-review high`: 9 findings.

- Fixed: the window dropped a group one step early (a particle born late in a step outlives `floor(L * sps) + 1` steps; now `+ 2`, computed in f64), with a regression test; a failed second `Init` left the old registration (now reset first), with a test; `needs_replay_` is OR-ed so a second reset keeps a pending replay, with a test; the spawn index never wraps (a spawn is dropped and counted once 2^32 - 1 are made); the `build.conf` comment gives its reason.
- Documented, not changed: `start_time` is an `f32` in the record, so the header and guide say a shader derives ages from `step` and `steps_per_second` (integers, already in the record); the group queue holds one entry per step with spawns, at most `lifetime_max * steps_per_second` (864,000 at the limits), accepted.
- Deviations from the day's tasks: no separate control buffer (the window travels in the spawn record, so nothing is read back); no Vulkan test of the buffer (the null device's counts cover the reset; the compute pass of Day 579 exercises the real buffer).

Runs: plain `ran 557 of 5493 tests (phases: 3 6 12 29 31; flavors: plain; ...)`, asan `ran 500 of 4550`, tsan `ran 319 of 4175`, `-L docs` 13 of 13; 0 failed (reduced); GCC non-unity clean.
