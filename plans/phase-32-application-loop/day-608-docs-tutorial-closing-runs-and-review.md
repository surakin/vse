# Phase 32 / Day 608 — Documentation, Tutorial, Closing Runs and Review

**Phase:** [Phase 32 — Application Loop](../phase-32-application-loop.md)
**Depends on:** Day 607.

Close the phase.

## Tasks

- [x] A guide page and a tutorial: a first program derived from `Application`; the samples compile (`docgen samples`).
- [x] Reference regenerated; `docgen lint` at zero; `-L docs`.
- [x] `scripts/test-phase.sh --all --flavor all`, with the final line recorded.
- [x] The uncapped end-of-phase review (`/code-review high --max-findings all`).
- [x] Amend the Phase 34 plan: the demo derives from `Application`.

**Done:** The full run and the review are recorded, and the Phase 34 plan names the entry points.

## Post-implementation code review

**Done (2026-12-22, Linux).** The tutorial is `docs/tutorials/your-first-application.md` (a headless program that `docs_samples` runs, and a window with a turning cube that it compiles; the second was also built and run once, in a window with validation and with `--screenshot`). `docs/guide/application.md` gained the mental model and a compiling skeleton; the glossary, the "I want to" page and the tutorial index name it.

**End-of-phase review** (`/code-review high --max-findings all` over the phase's diff): 6 findings, all fixed.

1. A minimised `physics_demo` never ran the render stage, so the world's frame did not end and the removal logs grew. It now syncs the scene from `OnFrame` while minimised. No test: a demo cannot be minimised from one.
2. `physics_demo` offered `--headless` and then refused it: the option is gone.
3. `hello_window`'s comment said any argument was welcome: undeclared flags are refused.
4. A headless program with scripted input and no clock of its own did not count ticks (`--frames 20` gave 0). Fixed, with a test that fails without it.
5. Two rows of `ARCHITECTURE.md` had a fourth cell, which hid the allowed dependencies.
6. A duplicated comment in `game/particles_demo/build.conf`.

`scripts/test-phase.sh --all --flavor all`: 14460 passed, 0 failed, 192 skipped: `ran 14652 of 14652 tests (phases: all; flavors: all; display: included; crash tests: included; soak: included) in 548 s`. `-L docs` (13), the GCC non-unity build, `docgen lint`, the module dependency gate and the format check passed. The same full run on Windows and macOS is waiting (`KNOWN-ISSUES.md`).
