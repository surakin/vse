# Phase 32 / Day 606 — Port the Remaining Demos

**Phase:** [Phase 32 — Application Loop](../phase-32-application-loop.md)
**Depends on:** Day 605.

The window-only programs and the headless ones, and the check that nothing was missed.

## Tasks

- [ ] `hello_window` and `input_probe`: a window with no device (their event logging and cursor controls unchanged).
- [ ] `asset_demo`, `net_demo`, `spatial_demo`, `storage_demo`: headless `Application`. The ones that run once quit from the start hook with their exit code; the ones that step a world do it in ticks. `net_demo` keeps its simulated-network determinism.
- [ ] List every directory of `game/` with a `main.cpp` and check each demo derives from `Application`. The benchmarks (`*_bench`) are not demos and keep their own loops; `game/common` is a library.
- [ ] One editor-shaped sample test: pause, single step, two worlds, two viewports.
- [ ] Each keeps its command-line options, its screenshot and hash tests pass, and a changed image, hash or output is explained, not re-recorded silently.

**Done:** Every demo in `game/` derives from `Application`, none has a frame loop of its own, and their tests pass.

## Post-implementation code review

(To be filled in when the day is done.)
