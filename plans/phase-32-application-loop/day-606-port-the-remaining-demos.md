# Phase 32 / Day 606 — Port the Remaining Demos

**Phase:** [Phase 32 — Application Loop](../phase-32-application-loop.md)
**Depends on:** Day 605.

The window-only programs and the headless ones, and the check that nothing was missed.

## Tasks

- [x] `hello_window` and `input_probe`: a window with no device (their event logging and cursor controls unchanged).
- [x] `asset_demo`, `net_demo`, `spatial_demo`, `storage_demo`: headless `Application`. The ones that run once quit from the start hook with their exit code; the ones that step a world do it in ticks. `net_demo` keeps its simulated-network determinism.
- [x] List every directory of `game/` with a `main.cpp` and check each demo derives from `Application`. The benchmarks (`*_bench`) are not demos and keep their own loops; `game/common` is a library.
- [x] One editor-shaped sample test: pause, single step, two worlds, two viewports.
- [x] Each keeps its command-line options, its screenshot and hash tests pass, and a changed image, hash or output is explained, not re-recorded silently.

**Done:** Every demo in `game/` derives from `Application`, none has a frame loop of its own, and their tests pass.

## Post-implementation code review

**Done (2026-12-22, Linux):** `hello_window`, `input_probe`, `asset_demo`, `net_demo`, `spatial_demo` and `storage_demo` derive from `app::Application`; every directory of `game/` with a `main.cpp` that is not a benchmark does. The sample editor test is
`Application: pause, single step, two worlds and two views` (`tests/app/application_graphics_test.cpp`). `Application` now paces a window program with no device at the tick rate.

**Changed behaviour:** `asset_demo` without `--import` exits 2 (the application's usage code), not 64. `hello_window` exits 1 when no window can be opened (it ran its six seconds and exited 0), rejects a flag it does not know and an unknown `--backend` with exit 2,
and `--list-settings` of the demos says that a window with no device runs at the tick rate. The other headless demos print what they printed before (compared with the old programs built by the same compiler, GCC: a Clang build places `spatial_demo`'s
entities with x and z swapped, argument evaluation order in its own `Vec3(rng, ..)`, as it did before).

**High-effort review:** 5 findings, all fixed.

1. A local in `storage_demo` hid a member: a Windows build would have failed (MSVC C4458). Checked the ported demos with `-Wshadow`: clean.
2. `hello_window --log-level` and `input_probe`'s verbosity took effect only after the window had opened.
3. `hello_window`'s exit code without a window: kept (a failure is reported as one), recorded above.
4. The text of `app.frame_cap` did not mention the new pacing.
5. The `spatial_demo` and `input_probe` tests read the developer's own settings files.

`scripts/test-phase.sh --affected --flavor all`: `ran 6459 of 14649 tests (phases: 1 3 4 5 15 18 19 20 22 32; flavors: all; display: included; crash tests: excluded; soak: excluded)`, none failed (118 skipped). The demos' tests (397, crash and soak included) and, in asan,
the new and headless ones (24) passed, as did `-L docs`, the GCC non-unity build, the module dependency gate and the format check. An earlier scoped run had one X11 pointer test fail once (`KNOWN-ISSUES.md`). Nothing was built on Windows or macOS.
