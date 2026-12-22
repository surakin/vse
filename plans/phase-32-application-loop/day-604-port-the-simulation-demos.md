# Phase 32 / Day 604 — Port the Simulation Demos

**Phase:** [Phase 32 — Application Loop](../phase-32-application-loop.md)
**Depends on:** Day 603.

The demos are the proof that the shape holds: **every demo in `game/` is ported**, none is left out. These four have a window, a headless or offscreen mode and simulation that must stay deterministic. A demo that cannot be ported shows a gap in `Application`, which is closed there.

## Tasks

- [x] `particles_demo`: window, `--screenshot`, `--headless`, both simulators, the switch and `--impact`.
- [x] `physics_demo`: the spawning and the schedule run as ticks; window and `--screenshot`.
- [x] `navigation_demo`: window, `--screenshot`, `--headless`; agents step on the one clock.
- [x] `script_demo`: window, `--screenshot`, `--headless`, `--threads`; hot reload still works; `on_fixed_update` follows the clock.
- [x] Each keeps its command-line options, its screenshot and hash tests pass, and a changed image, hash or output is explained, not re-recorded silently.

**Done:** The four demos derive from `Application`, have no frame loop or system order of their own, and their tests pass.

## Post-implementation code review

`/code-review high`: 4 findings, all fixed.

1. `particles_demo --simulation cpu` in a window had no GPU backend, so `S` and `--switch-every` could not reach the GPU. A window now always makes it. New test `particles_demo_window_from_cpu`, seen to fail first (0 emitters on the GPU after 3 switches).
2. `--tick-rate` changed the speed of the script, navigation and particle demos, whose simulations step a fixed length. New `ApplicationDesc::fixed_tick_rate`: another rate is a usage error, with a test.
3. `navigation_demo` still refused `--paused --frames N`, though frames are now counted while paused.
4. The day, plan and status records, written with this commit.

**What changed in behavior:** `navigation_demo --frames` in a window counts drawn frames, not world steps; `script_demo` runs at most one tick a frame (four made each frame of an unoptimized build four times slower), and its window and screenshot tests use 400 bodies, not 2000. The headless hashes of `script_demo` and `navigation_demo` and the particle and physics hashes and reference images are unchanged. `script_demo`'s hot reload was checked by hand (a broken script written during a run was refused and the game went on).

**Added to `Application`:** `OnSchedulerConfig`, `OnScreenshot`, `SetFrames`, `Frames`, `Fail`, `ScreenshotPath`, `InputNow`, `max_ticks_per_frame`, `fixed_tick_rate`; a screenshot renders at alpha 1.

Scoped run: `ran 3769 of 14640 tests (phases: 3 25 27 30 31 32; flavors: all; display: excluded; crash tests: excluded; soak: excluded)`, 3769 passed. The four demos' tests with their windows and `app_tests`: 21 of 21. Docs 13 of 13; GCC unity-off build clean; `module_deps_check` 0 problems.
