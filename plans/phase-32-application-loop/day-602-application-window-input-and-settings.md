# Phase 32 / Day 602 — `Application`: Window, Input and Settings

**Phase:** [Phase 32 — Application Loop](../phase-32-application-loop.md)
**Depends on:** Day 601.

The class that wraps everything else and that demos and the editor derive from (planned: it derives from `MainLoop`).

## Tasks

- [ ] Register `engine/app`: `ARCHITECTURE.md`, `modules.txt`, `tests/module_map.txt`, `docs/reference/modules.txt`.
- [ ] Hooks for a program: start, input, tick, frame, render, shutdown; `Run`'s sequence is not overridable.
- [ ] The window and event pumping; an input edge (a press) is seen by exactly one tick, also when a frame runs none or several.
- [ ] Settings (`app.tick_rate`, `app.max_ticks_per_frame`, `app.frame_cap`) and the shared command line: `--frames`, `--headless`.
- [ ] Headless running with no window; quit and exit codes; crash handler and job scheduler set up once.
- [ ] Tests: headless lifecycle, input edges with a scripted input source, start-up failures.

**Done:** A headless program derived from `Application` runs a world for N ticks with no loop code of its own.

## Post-implementation code review

(To be filled in when the day is done.)
