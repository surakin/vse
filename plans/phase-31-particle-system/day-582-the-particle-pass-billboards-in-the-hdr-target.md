# Phase 31 / Day 582 — The Particle Pass: Billboards in the HDR Target

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Days 578-581, Phase 5 (the renderer core), Phase 28 (the sky pass as the pattern).

Draw the particles after the lighting and before the tonemap, with the depth buffer read-only.

## Tasks

- [ ] **Moved from Day 581:** the default sort mode that follows the blend mode; the CPU sort run on the scheduler per emitter with its list uploaded; the fixed draw order of emitters (priority, then creation order); and the picture test of two overlapping alpha clouds, correct for both sides of the camera.
- [ ] `ParticlePass` (`particles_render/particle_pass.h`), declared in the render graph like the sky pass: reads the depth (as a read-only depth attachment) and the particle buffers, adds into the HDR accumulation target; added to the shipped pipeline between the lighting and the tonemap, behind a setting so a host with its own graph can leave it out.
- [ ] `shaders/particle.vert.slang` and `particle.frag.slang`: one instanced draw of a quad (4 vertices, 6 indices, a shared index buffer) per emitter, the instance count the window size, vertex pulling of the particle from the storage buffer through the index buffer of Day 581 when sorted; the quad faces the camera (billboard), is rotated by the particle's rotation and scaled by its size; a dead particle (age at or over the lifetime) outputs a degenerate quad; DXIL and Metal come on the Windows and macOS days.
- [ ] Blend modes (a pipeline per mode, created at start): additive, alpha, premultiplied alpha and multiply; depth test on (read-only), depth write off, cull none.
- [ ] The CPU fallback feeds the same pass: the CPU simulator's live particles are packed into a per-frame upload ring (the same layout as the GPU buffer, only the live window) so there is one vertex shader and one draw path; the upload size is recorded (about 48 bytes per particle).
- [ ] **The fill rate is measured here** (Day 569 filed it): 1, 10 and 100 overlapping 1 m layers at 1080p, additive and alpha, with GPU timestamps (`DeviceCaps::timestamp_period_ns`), recorded in the day file and the guide. Direct3D 12 has no base instance (`DeviceCaps::object_index_stream`): the pass passes its emitter's offset in a push constant, never through the instance base. Frame budget: the pass records its draw count, instance count and bytes uploaded (`ParticleFrameStats`) for the overlay of Day 592; a world with no visible emitter records no commands.
- [ ] Tests: a picture test of one emitter (a coloured fountain) offscreen on Vulkan, compared with a golden image within a tolerance, and a pixel probe that a particle appears at its position and not outside its quad; the pass appears in the render graph dump; reset and resize; the CPU-fed and GPU-fed pictures are equal within the oracle tolerance.
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code (every GPU owner and the scheduler do; tsan GPU tests are skipped by the existing environment switch); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean (warnings are errors) with both compilers (`--compiler=gcc` too) and with unity on and off.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 31); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference --root .` output committed, the guide page `docs/guide/particles.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** Particles are drawn in the HDR target after lighting, from either simulator, through one vertex shader, to a golden image.

## Notes

- Written 2026-12-19 with the phase plan; the decisions are in `plans/phase-31-particle-system.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
