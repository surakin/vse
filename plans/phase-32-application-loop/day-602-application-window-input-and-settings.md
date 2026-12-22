# Phase 32 / Day 602 — `Application`: Window, Input and Settings

**Phase:** [Phase 32 — Application Loop](../phase-32-application-loop.md)
**Depends on:** Day 601.

The class that wraps everything else and that demos and the editor derive from (planned: it derives from `MainLoop`).

## Tasks

- [x] Register `engine/app`: `ARCHITECTURE.md`, `modules.txt`, `tests/module_map.txt`, `docs/reference/modules.txt`.
- [x] Hooks for a program: start, input, tick, frame, render, shutdown; `Run`'s sequence is not overridable.
- [x] The window and event pumping; an input edge (a press) is seen by exactly one tick, also when a frame runs none or several.
- [x] Settings (`app.tick_rate`, `app.max_ticks_per_frame`, `app.frame_cap`) and the shared command line: `--frames`, `--headless`.
- [x] Headless running with no window; quit and exit codes; crash handler and job scheduler set up once.
- [x] Tests: headless lifecycle, input edges with a scripted input source, start-up failures.

**Done:** A headless program derived from `Application` runs a world for N ticks with no loop code of its own.

## Post-implementation code review

`/code-review high` over the day's work: 7 findings (4 important, 3 nits), all fixed; the five a test can reach had tests seen failing first.

1. An exit code given to `Quit` was replaced by 0 when the same frame reached `--frames` or the window closed.
2. A counted headless run that was paused never ended. It counts frames while the simulation stands still.
3. With an `InputSource` and a window, the window was never pumped. It is pumped, its own input dropped, and closing it quits (no test: it needs a display).
4. `--help` was answered after `OnCommandLine`, so a program with a required argument printed an error.
5. Input made during a pause all reached the first tick after it. It is dropped.
6. A counted headless run could tick past `N`.
7. The quitting frame has no `OnFrame`; documented.

**Beyond the tasks:** the settings front end moved from `game/common` into the engine (`app::ProgramSettings`); `demo::DemoSettings` is its old name until the demos are ported. `loop::MainLoop` gained `Configure`, for a program that reads its clock from settings. `Application`'s virtual functions are inline: tests are built with RTTI and the engine is not. The crash handler and the scheduler are set up by the class; the scheduler is made at its first use.

**Runs** (Linux): `scripts/test-phase.sh --affected --flavor all`, `ran 3313 of 14618 tests (phases: 3 4 5 6 12 27 29 32; flavors: all; display: excluded; crash tests: excluded; soak: excluded)`, 3311 passed, 2 skipped. Not the full suite. `build/vse-gcc-nounity` builds. No test opens a window.
