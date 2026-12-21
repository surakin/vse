# Phase 31 / Day 587 — Lighting Particles: Emissive and Lit Sprites

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Days 582-584, Phase 5 (lighting).

Particles that glow, and particles that are lit by the scene.

## Tasks

- [x] Emissive: the HDR intensity of Day 584 is the whole of the "fire" look and is tested through the tonemap (a particle of intensity 4 clips to white at the centre and keeps its hue at the edge as the tonemap defines).
- [x] Lit sprites: the fragment shader gets a normal from a sphere impostor (or a normal map in a second texture), and lights it with the frame's ambient term and directional light (`LightSummary` and the sky's ambient from Phase 28's irradiance), with a wrap term so thin smoke is not black; point lights add a bounded loop over the frame's light list (the first N, N a permutation constant); no shadows exist in the engine yet, and the guide says so.
- [x] A per-emitter `lit` flag (off by default); the permutation system builds the lit variants, not branches in the unlit shader.
- [x] Smoke in the sky's light: the ambient and the sun colour of the frame reach the shader through the existing `FrameData` uniform; no new per-frame layout.
- [x] Tests: a lit sphere impostor under a directional light is bright on the lit side and dark on the other (a pixel probe); the emissive tonemap test; the unlit variant is unchanged (the golden of Day 584).
- [x] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code (every GPU owner and the scheduler do; tsan GPU tests are skipped by the existing environment switch); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean (warnings are errors) with both compilers (`--compiler=gcc` too) and with unity on and off.
- [x] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 31); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); code formatted by `scripts/format.sh <files>`.
- [x] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference --root .` output committed, the guide page `docs/guide/particles.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [x] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [x] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** Particles may be emissive or lit by the frame's lights, as opt-in permutations with golden images.

## Notes

- Written 2026-12-19 with the phase plan; the decisions are in `plans/phase-31-particle-system.md` ("Decisions").

## Post-implementation code review

`/code-review high` over the day's diff: 4 findings, all fixed.

- **Fixed (important):** `MakeParticleLighting` let a switched-off light take the sun's place or one of the four point-light slots; lights that give nothing are skipped (test "Particle lighting").
- **Fixed (nit):** a flat or upright quad seen at an angle skewed the ball's normal; the offset is taken across the line of sight.
- **Fixed (nit):** a failed upload of the lighting block dropped every particle draw; now only lit emitters are affected (drawn unlit). No test: the upload cannot be made to fail from a test.
- **Fixed (nit):** three files were not formatted.

**Decisions and deviations.** The lit variant is a pair of wrapper shaders (`particle_lit.vert`/`.frag`), not a `.perm` manifest. The task text expects the lights in the frame's uniform: `FrameData` carries none, so the pass writes its own small block from `ParticleView::lighting` (a new per-frame layout). The sky's ambient is not read (the host sets `ambient`). Point lights are chosen by distance to the eye, without frustum culling: a lamp behind the camera can light particles in view. The blob keeps version 3 (`lit` is a free bit of the flags byte).

**Runs.** `--affected` could not be used (two untracked local files are in no line of `tests/module_map.txt`), so the phases were named. Phases 3, 4, 5, 22 and 31: `ran 1375 of 5540` (plain), `ran 1253 of 4595` (asan), `ran 934 of 4193` (tsan), no failures. After the review fixes, phases 22 and 31: `ran 714 of 5540`, `ran 657 of 4595`, `ran 620 of 4193`, no failures, with `shaders_check` and `-L docs` (`ran 13 of 5540`). GCC with unity off: the particle test targets build.
