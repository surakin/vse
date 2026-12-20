# Phase 31 / Day 591 — Particles in the C API

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Days 576, 588-589, Phase 24 (the C API), Phase 23.

A host application plays effects through the flat C ABI.

## Tasks

- [ ] `engine/engine_c/particles_api.cpp` and the header additions with the ABI snapshot updated (`abi/engine_api.snapshot`, a minor version bump): `particles_load` (an emitter asset from a blob or by id), `particles_play`, `particles_stop`, `particles_burst`, `particles_set_transform`, `particles_set_parameter`, `particles_get_state` (live count, simulator), `particles_poll_events`, `particles_set_simulation` (auto, gpu, cpu) and `particles_unload`; everything crosses as ids, bytes and sized structs, no engine pointer.
- [ ] Host surfaces: a surface remakes its device-side objects from the kept CPU sources on a rebind (the particle buffers by the replay of Day 578), so the C API code caches no device handle; a host without a GPU surface runs the CPU simulator and reads the particles back through `particles_get_particles` (a bounded copy for the host's own drawing).
- [ ] A sample `tests/engine_library/host_particles.c` in plain C that loads the sample asset, plays it on a surface and compares a state hash, as `host_navigation.c` does; the shared-library build and the symbol export list updated.
- [ ] Tests: the C sample, the ABI snapshot test, a hostile argument per function (a null, a stale handle, a size mismatch) refused by status, a surface rebind keeps the effect.
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code (every GPU owner and the scheduler do; tsan GPU tests are skipped by the existing environment switch); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean (warnings are errors) with both compilers (`--compiler=gcc` too) and with unity on and off.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 31); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference --root .` output committed, the guide page `docs/guide/particles.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** A C host loads, plays, controls and polls effects, on a surface or headless, with the ABI snapshot updated.

## Notes

- Written 2026-12-19 with the phase plan; the decisions are in `plans/phase-31-particle-system.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
