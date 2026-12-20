# Phase 31 / Day 595 — The Demo Scene and the Benchmarks

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Days 569-592.

One scene that uses every feature, and the numbers for both simulators.

## Tasks

- [ ] `game/particles_demo`: a night scene with a campfire (fire with emissive sprites, smoke lit by the sky's ambient, sparks with stretch and gravity, an ember sub-emitter), a spark burst on impact when a ball hits a floor (`--impact`), rain with splashes (a rain emitter with plane and height-field collision and a splash sub-emitter) and a glowing moving orb with a ribbon trail; `--simulation auto|gpu|cpu`, `--frames`, `--threads`, `--hash`, `--screenshot`, `--headless`; the effects are minted at build time through the generated step of Day 571.
- [ ] Hash tests of the CPU path at 1, 2, 4 and 16 threads (the headless run, pinned in the test), a GPU oracle run against the CPU on the same scene within the tolerance, a screenshot test per simulator, a window test on Wayland and X11, the reset test and the simulator-switch test.
- [ ] `game/particles_bench`: particles per millisecond for a ballistic emitter on the CPU (1, 4, 16 threads) and on the GPU at 10,000, 100,000 and 1,000,000 particles, the sort cost, the fill-rate cost of the pass at 1080p for 1, 10 and 100 overlapping layers, the replay time of a switch and the memory per particle; the numbers in the day file and in `docs/guide/particles.md`, with the machine named.
- [ ] The scene's checked facts: 1,000 frames with validation on (`--set renderer.validation=on --set renderer.sync_validation=true`) on Wayland and X11 and no message; the GPU run has the same live counts as the CPU.
- [ ] Tests and docs: the demo's hashes in the guide; the demo and the bench appear in `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt` and `tests/module_map.txt`.
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code (every GPU owner and the scheduler do; tsan GPU tests are skipped by the existing environment switch); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean (warnings are errors) with both compilers (`--compiler=gcc` too) and with unity on and off.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 31); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference --root .` output committed, the guide page `docs/guide/particles.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** A demonstration of every feature runs on both simulators, deterministically on the CPU, and its costs are measured and recorded.

## Notes

- Written 2026-12-19 with the phase plan; the decisions are in `plans/phase-31-particle-system.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
