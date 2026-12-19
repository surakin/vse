# Phase 31 / Day 591 — Debug Draw, Statistics and the Tools

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Days 576, 582, 586.

See what the system is doing and check an asset before it ships.

## Tasks

- [ ] `particles::DebugDraw` (lines through the engine's debug-line interface, as `nav::DebugDraw` does): each emitter's bounds, its shape, the live count against the capacity, the collision planes, and the velocity of a sample of particles; one flag each; the colours by simulator (GPU or CPU).
- [ ] `ParticleStats` for a frame: emitters, live particles, spawned, dropped by budget, the simulator split, the dispatch and draw counts, the bytes uploaded and the sort cost; the overlay text (a function the host draws with `text`, a panel with the Phase 15 widgets stays a demo item).
- [ ] `asset_mint particles-info` (the table of emitters, capacities, the estimated memory and the worst-case live count) and `particles-verify` (the full open checks of Day 571 plus the validity of the textures and meshes named); the exit codes the other minter commands use.
- [ ] A pass-level debug view: the particle pass can draw every quad's outline and the overdraw count as a heat colour (a permutation), to find a fill-rate problem.
- [ ] Tests and docs: the debug lines' counts for a known emitter, the overlay text, the tool's output on a good and a damaged blob; the guide section "Seeing what is going on" (reference style).
- [ ] **Runs (CLAUDE.md "Tests run by phase"):** `scripts/test-phase.sh --start-day` at the start; `scripts/test-phase.sh --affected` (plain) at the end, then `--affected --flavor asan` and `--flavor tsan` when the day touches lifetime, memory or concurrency code (every GPU owner and the scheduler do; tsan GPU tests are skipped by the existing environment switch); quote the final `ran X of Y tests (phases ...)` line in this file and never say "all tests pass" for a reduced run. `scripts/test-phase.sh --all -L docs` when a public header or a guide changed. Build clean (warnings are errors) with both compilers (`--compiler=gcc` too) and with unity on and off.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 31); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); code formatted by `scripts/format.sh <files>`.
- [ ] **Documentation (CLAUDE.md "Public API is documented before a day is done"), when a public header changed:** `///` comments with the contract labels, `docgen lint` at zero, `docgen reference --root .` output committed, the guide page `docs/guide/particles.md` updated with the facts of the new API; published pages name no phases or days. No tutorials before the last day.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** The system can be drawn, measured and verified from a tool.

## Notes

- Written 2026-12-19 with the phase plan; the decisions are in `plans/phase-31-particle-system.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
