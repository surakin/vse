# Phase 31 / Day 584 — Mesh Particles and Ribbon Trails

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Days 572, 582, Phase 28 (the instance path).

Two more ways to draw a particle: a small mesh, and a ribbon behind a moving one.

## Tasks

- [ ] Mesh particles: an emitter names a mesh asset and a material; the particle's position, rotation, scale and colour become an instance of that mesh drawn through the instanced path of Phase 28 (the pass reads the particle buffer in the instance vertex shader, so there is no per-particle CPU work on the GPU path; the CPU path writes the instance buffer as the pass's upload); lit by the G-buffer path or drawn forward, the spec of Day 569 decides (the default: a forward draw in the same pass with the emitter's colour, unlit, as an option).
- [ ] Ribbons: a trail per particle (or per emitter for a single moving emitter) built from the particle's position history sampled every `trail_step` seconds into a ring of up to 32 points per particle; the vertex shader builds a camera-facing strip from the ring (vertex pulling), the width and colour by the position along the trail, the UV running along the length; the history is part of the particle's storage (a second ring, in the layout of Day 578) and of the replay rule.
- [ ] The history on the GPU: the compute pass appends a point when the step crosses a sample time (the time is the particle's age, an integer step count, so the CPU and GPU agree on which points exist); the CPU path stores the same.
- [ ] Limits: trail points per particle and per world are budgeted (`particles.max_trail_points`); a hostile emitter asking for a million is refused by `Validate`.
- [ ] Tests: a mesh-particle picture equal to the same set drawn as a Phase 28 instance set (within the golden tolerance); a ribbon behind a particle on a circle has the expected vertex count and no gap, and equals the CPU's history on the oracle scene; reset.
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code (every GPU owner and the scheduler do; tsan GPU tests are skipped by the existing environment switch); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean (warnings are errors) with both compilers (`--compiler=gcc` too) and with unity on and off.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 31); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference --root .` output committed, the guide page `docs/guide/particles.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** Particles may draw as meshes and as ribbon trails on both simulators, within their budgets.

## Notes

- Written 2026-12-19 with the phase plan; the decisions are in `plans/phase-31-particle-system.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
