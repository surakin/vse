# Phase 32 / Day 599 — `MainLoop` and the Fixed Clock

**Phase:** [Phase 32 — Application Loop](../phase-32-application-loop.md)
**Depends on:** Day 598.

The narrow class: time and order only. No window, renderer, input or simulation type.

## Tasks

- [ ] Register `engine/loop`: `ARCHITECTURE.md`, `modules.txt`, `tests/module_map.txt`, `docs/reference/modules.txt`.
- [ ] `MainLoop` with `Run`, `RunFrame` and `Quit`, and virtual `BeginFrame`, `Tick`, `Render(alpha)` and `EndFrame`.
- [ ] The fixed clock: tick rate, accumulator kept in integer nanoseconds, a cap on ticks per frame with the dropped time counted, `alpha`.
- [ ] Clock controls: pause, single step, time scale.
- [ ] An injected time source, so tests use a fake clock; an optional frame cap.
- [ ] Tests: tick counts under uneven frames, the cap after a stall, pause and step, a quit from each hook.

**Done:** The loop's tests pass on the fake clock, plain and sanitized, and the module depends only on low layers.

## Post-implementation code review

(To be filled in when the day is done.)
