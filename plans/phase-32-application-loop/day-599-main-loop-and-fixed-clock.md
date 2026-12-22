# Phase 32 / Day 599 — `MainLoop` and the Fixed Clock

**Phase:** [Phase 32 — Application Loop](../phase-32-application-loop.md)
**Depends on:** Day 598.

The narrow class: time and order only. No window, renderer, input or simulation type.

## Tasks

- [x] Register `engine/loop`: `ARCHITECTURE.md`, `modules.txt`, `tests/module_map.txt`, `docs/reference/modules.txt`.
- [x] `MainLoop` with `Run`, `RunFrame` and `Quit`, and virtual `BeginFrame`, `Tick`, `Render(alpha)` and `EndFrame`.
- [x] The fixed clock: tick rate, accumulator kept in integer nanoseconds, a cap on ticks per frame with the dropped time counted, `alpha`.
- [x] Clock controls: pause, single step, time scale.
- [x] An injected time source, so tests use a fake clock; an optional frame cap.
- [x] Tests: tick counts under uneven frames, the cap after a stall, pause and step, a quit from each hook.

**Done:** The loop's tests pass on the fake clock, plain and sanitized, and the module depends only on low layers.

## Post-implementation code review

`/code-review high` over the day's work: 7 findings (1 important, 6 nits), all fixed; the four behaviour ones have tests seen failing first.

1. A time scale above the frame cap was silently cut to it, the rest counted as dropped. The cap now scales with the speed.
2. `Alpha` could round to 1. Clamped.
3. With no frame run while paused, the pause's length was simulated on resume. The resuming frame now counts no time.
4. Pausing drew `alpha` 1, so the picture jumped forward and back. It now stays, and is 1 only after a single step (resuming after a step goes back to the held fraction).
5. `StepOnce` runs in the current frame when called from `BeginFrame`; the comment said the next.
6. The `ARCHITECTURE.md` row was out of order and left out the log library.
7. The header was not formatted.

**Also found while building:** `ENGINE_ASSERT` needs the `log` library, which the scan does not link (`log/assert.h` is filed under base): `engine/loop/build.conf`.

**Runs** (Linux): `scripts/test-phase.sh --affected --flavor all`, `ran 1043 of 14552 tests (phases: 3 6 12 29 32; flavors: all; display: excluded; crash tests: excluded; soak: excluded)`, 1042 passed, 1 skipped. Not the full suite. `build/vse-gcc-nounity` builds `loop_tests`, and they pass there.
