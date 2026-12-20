# Phase 31 / Day 596 — Docs, Tutorials, Closing Runs and the Phase Review

**Phase:** [Phase 31 — Particle System](../phase-31-particle-system.md)
**Depends on:** Days 569-595.

Close the phase.

## Tasks

- [ ] Tutorials and the mental-model introduction (CLAUDE.md: they wait for the phase's last day): "Your First Effect" (write an emitter, mint it, play it from an entity), "Fire, Smoke and Sparks" (looks, forces, sub-emitters, lit and emissive), "Rain That Splashes" (collision, the height field, sub-emitters, the cost of a million particles), "Which Simulator Runs" (the GPU default, the CPU fallback, the switch, what each guarantees); compiling samples tagged `cpp compile run standalone` that link the module (the sample link list gains `particles`); the troubleshooting table; glossary terms (emitter, particle, ring buffer, fixed step, replay, billboard, flipbook, soft particle, sub-emitter, ribbon, sort, overdraw, simulator); `find-your-way.md`; the tutorials README.
- [ ] `PLAN.md` (roadmap row to complete, the progress log, the assumption of Day 569), `CLAUDE.md` (a bullet: "Particles are one description with a CPU reference and a GPU default; do not add a third path or a private particle loop"), `ARCHITECTURE.md`, `BUILD.md`, `STATUS.md`, `KNOWN-ISSUES.md`, `tests/module_map.txt` and `tools/module_deps_check/modules.txt` for any new target, the memory notes: all current.
- [ ] **The phase's last day runs the whole suite in every flavor:** `scripts/test-phase.sh --all --flavor all`, `scripts/test-phase.sh --all -L docs` and the demo (`particles_demo`, in a window with validation on Wayland and X11, 1,000 frames, with `--simulation gpu` and `--simulation cpu`) on Linux; the Windows and macOS runs are Days 593 and 594's; record every `ran X of Y` line here.
- [ ] **The end-of-phase review is uncapped (CLAUDE.md):** `/code-review high --max-findings all` over the whole phase's diff (from the commit before Day 569 to the working tree), with extra scrutiny on the ring buffers' index arithmetic and the live window, the GPU buffer owners across a reset and the replay, the untrusted blob parsing, the spawn-record layout shared between C++ and Slang, the indirect-command argument structs, the sub-emitter bounds, the thread-count equality and the hostile-script limits; verify, fix with a regression test shown to fail without the fix, or decline each finding with a reason; record the count and the outcome below.
- [ ] `CURRENT_PHASE` stays 31 until the next phase's first day changes it (Phase 32, the first playable demo, once its day files exist); the Phase 32 plan is amended: the demo's effects use `engine/particles` and its day files get the entry points.
- [ ] **Module rules (CLAUDE.md):** a new module, target or edge updates `ARCHITECTURE.md`, `tools/module_deps_check/modules.txt`, `tests/module_map.txt` and `BUILD.md` in the same commit; every new test file has its `tests/phases.txt` line (phase 31); only wrapped types, no `std`, no raw platform macros (`build_defs.h`); code formatted by `scripts/format.sh <files>`.
- [ ] **Day review (CLAUDE.md, required):** `/code-review high` over the day's diff after the scoped tests; verify, fix (with a regression test shown to fail without the fix) or decline each finding with a reason; record the count and outcome under "Post-implementation code review" below and in `STATUS.md`.
- [ ] `STATUS.md` and `KNOWN-ISSUES.md` updated in the same commit; commit and push to `origin` (never to `github` until the user asks).

**Done:** Phase 31 is documented, the whole suite passes in every flavor on Linux, the Windows and macOS days are recorded and the uncapped review's findings are resolved.

## Notes

- Written 2026-12-19 with the phase plan; the decisions are in `plans/phase-31-particle-system.md` ("Decisions").
- Written 2026-12-19 with the phase plan; the user's decision (the GPU preferred, the CPU as the fallback) is in `plans/phase-31-particle-system.md` ("Decisions").

## Post-implementation code review

(To be filled in when the day is done.)
