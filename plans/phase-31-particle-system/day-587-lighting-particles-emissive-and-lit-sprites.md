# Phase 31 / Day 587 — Lighting Particles: Emissive and Lit Sprites

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Days 582-584, Phase 5 (lighting).

Particles that glow, and particles that are lit by the scene.

## Tasks

- [ ] Emissive: the HDR intensity of Day 584 is the whole of the "fire" look and is tested through the tonemap (a particle of intensity 4 clips to white at the centre and keeps its hue at the edge as the tonemap defines).
- [ ] Lit sprites: the fragment shader gets a normal from a sphere impostor (or a normal map in a second texture), and lights it with the frame's ambient term and directional light (`LightSummary` and the sky's ambient from Phase 28's irradiance), with a wrap term so thin smoke is not black; point lights add a bounded loop over the frame's light list (the first N, N a permutation constant); no shadows exist in the engine yet, and the guide says so.
- [ ] A per-emitter `lit` flag (off by default); the permutation system builds the lit variants, not branches in the unlit shader.
- [ ] Smoke in the sky's light: the ambient and the sun colour of the frame reach the shader through the existing `FrameData` uniform; no new per-frame layout.
- [ ] Tests: a lit sphere impostor under a directional light is bright on the lit side and dark on the other (a pixel probe); the emissive tonemap test; the unlit variant is unchanged (the golden of Day 584).
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code (every GPU owner and the scheduler do; tsan GPU tests are skipped by the existing environment switch); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean (warnings are errors) with both compilers (`--compiler=gcc` too) and with unity on and off.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 31); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference --root .` output committed, the guide page `docs/guide/particles.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** Particles may be emissive or lit by the frame's lights, as opt-in permutations with golden images.

## Notes

- Written 2026-12-19 with the phase plan; the decisions are in `plans/phase-31-particle-system.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
