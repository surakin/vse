# Phase 32 / Day 598 — Design Spec, Spikes and Phase Setup

**Phase:** [Phase 32 — Application Loop](../phase-32-application-loop.md)
**Depends on:** Days 569-597 (Phase 31 closed).

Settle the shapes before code: the three layers, their modules and the choices the user may revisit.

## Tasks

- [ ] Write `docs/superpowers/specs/<date>-application-loop-design.md`: `MainLoop`, the system tick and `Application`, their public headers, and who owns what.
- [ ] Fix the tick order, starting from what `engine/engine_c/runtime.cpp` runs today (loads, navigation, scripts, physics sync, the ECS schedule, particles, collider scaling, script physics events, audio, then rendering), and write down every place a demo orders it differently.
- [ ] Decide the named points at which a program adds its own simulation systems, against `ecs::Schedule`'s four stages.
- [ ] Decide how scripts' `on_fixed_update` and fixed-step accumulator, navigation's `fixed_step` and physics' `Update`/`Step` follow the one clock.
- [ ] Decide the C API's behaviour. Planned: `frame(delta)` stays one tick of `delta`, the host owning the clock, so no host changes behaviour; a fixed clock in the C API is out of scope unless the user asks.
- [ ] Spike: the state hash of a scene with physics, scripts, navigation and particles is equal when the same ticks are reached through different frame times.
- [ ] Modules (names proposed: `engine/loop`, `engine/simulation`, `engine/app`): `ARCHITECTURE.md`, `modules.txt`, `tests/module_map.txt`, `docs/reference/modules.txt`; `CURRENT_PHASE` 32.

**Done:** The spec is committed, the spike's result is recorded in it, and the gates pass with the empty modules.

## Post-implementation code review

(To be filled in when the day is done.)
