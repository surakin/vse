# Phase 32 / Day 598 — Design Spec, Spikes and Phase Setup

**Phase:** [Phase 32 — Application Loop](../phase-32-application-loop.md)
**Depends on:** Days 569-597 (Phase 31 closed).

Settle the shapes before code: the three layers, their modules and the choices the user may revisit.

## Tasks

- [x] Write `docs/superpowers/specs/<date>-application-loop-design.md`: `MainLoop`, the system tick and `Application`, their public headers, and who owns what.
- [x] Fix the tick order, starting from what `engine/engine_c/runtime.cpp` runs today (loads, navigation, scripts, physics sync, the ECS schedule, particles, collider scaling, script physics events, audio, then rendering), and write down every place a demo orders it differently.
- [x] Decide the named points at which a program adds its own simulation systems, against `ecs::Schedule`'s four stages.
- [x] Decide how scripts' `on_fixed_update` and fixed-step accumulator, navigation's `fixed_step` and physics' `Update`/`Step` follow the one clock.
- [x] Decide the C API's behaviour. Planned: `frame(delta)` stays one tick of `delta`, the host owning the clock, so no host changes behaviour; a fixed clock in the C API is out of scope unless the user asks.
- [x] Spike: the state hash of a scene with physics, scripts, navigation and particles is equal when the same ticks are reached through different frame times. **Changed:** equal by construction, since frame times reach only the clock; measured instead whether one tick gives each system one step (it does not at every rate: the spec). The scene-hash test is Day 600's.
- [x] Modules: `engine/loop`, `engine/simulation`, `engine/app` named and placed; `CURRENT_PHASE` 32. **Changed:** each is registered (`ARCHITECTURE.md`, `modules.txt`, `tests/module_map.txt`, `docs/reference/modules.txt`) on the day its first file lands (599, 600, 602), not empty today.

**Done:** The spec is committed and the spike's result is recorded in it.

## Post-implementation code review

No code changed (a spec, plan files and `CURRENT_PHASE`), so there was no code review. The spike was a temporary test, removed before the commit.
