# Application loop: design

Phase 32 (`plans/phase-32-application-loop.md`). The four decisions in the phase file are the user's (2026-12-22); what is below them here is this spec's, and may be revisited.

## Layers

| Module | Namespace | Depends on | Holds |
|---|---|---|---|
| `engine/loop` | `vse::loop` | foundation | `FixedClock`, `MainLoop` |
| `engine/simulation` | `vse::sim` | ecs, physics, navigation, script, particles, animation, audio and their joins | the system tick |
| `engine/app` | `vse::app` | loop, simulation, platform, rhi, renderer, ui_window | `Application` |

`engine_c` uses `simulation`; `loop` and `app` are not used by it.

## `MainLoop`

- `FixedClock` is a value with no syscalls: `tick_rate` (default 60), `max_ticks_per_frame` (default 4). `Advance(frame_nanos)` returns the ticks due. The accumulator is an integer in nanoseconds times the rate, so no rounding builds up. A tick's length in nanoseconds is `ceil((n+1)*1e9/rate) - ceil(n*1e9/rate)`. Time beyond the cap is dropped and counted. `Alpha()` is the fraction of a tick left over.
- `MainLoop` has `Run`, `RunFrame`, `Quit` (not virtual) and virtual `BeginFrame`, `Tick(const TickInfo&)`, `Render(alpha)`, `EndFrame`. `TickInfo`: tick index, `dt` in seconds, length in nanoseconds.
- Controls: pause, single step, time scale. The time source is injected; an optional frame cap.

## The system tick

`sim::Tick(TickWorld&, const TickTime&)`. `TickWorld` borrows, and owns nothing: the `ecs::World` and `ecs::Schedule`, and optionally the animation, navigation, script, particle and audio systems and the character set. A missing system is skipped. `TickTime`: `dt`, the length in nanoseconds, and whether the clock is fixed.

The order is what `FrameFn` (`engine/engine_c/runtime.cpp`) runs today:

1. point `Start` (a program's own logic)
2. animation
3. navigation
4. scripts
5. physics bodies follow entities (`SyncBodies`, `SyncJoints`, `DriveKinematicBodies`)
6. the ECS schedule (physics step, transforms)
7. particles
8. point `AfterSchedule` (the C API scales its waiting colliders here)
9. `SyncJoints`, characters written back
10. physics events to scripts
11. audio
12. point `End`

A program adds simulation systems to the schedule's `kPreUpdate`, `kUpdate` and `kPostUpdate` stages, or hooks one of the three points. `kRender` systems are not part of the tick: `Application` runs them once per frame, after the ticks.

### How each system follows the fixed clock

| System | Today | Under the fixed clock |
|---|---|---|
| physics | the schedule's system calls `Update(dt)`, an `f64` accumulator fed an `f32` | a step mode that runs exactly one `Step` per tick; `step_hz` is set to the tick rate |
| navigation | `f32` accumulator against `fixed_step` | `fixed_step` is the tick's `dt`: the same `f32`, so one step |
| particles | `Update(world, dt)` rounds `dt` to nanoseconds | an overload taking the tick's nanoseconds; their own `steps_per_second` setting stays |
| scripts | `Tick(world, dt)`; `SetFixedSteps` is never called | `SetFixedSteps(1, dt)`, so `on_fixed_update` runs |

### The C API

`frame(delta)` stays one tick of `delta` with the clock not fixed: every system behaves as today, and the host owns the clock. A fixed clock in the C API is out of scope unless the user asks. `on_fixed_update` therefore still does not run for a host (`KNOWN-ISSUES.md`).

## `Application`

Derives from `MainLoop` and wraps window, input, settings, command line, jobs, device and renderer. A program may ask for no window (headless), a window with no device, or a device with no `Renderer`. Hooks: start, input, tick, frame, render, shutdown; the sequence is not overridable. An input edge is delivered to exactly one tick. Settings `app.tick_rate`, `app.max_ticks_per_frame`, `app.frame_cap`.

## Where the demos differ from the tick order

| Demo | Today | Note for its port |
|---|---|---|
| `physics_demo` | `SyncBodies`, then a schedule that also holds the camera and render sync | no joints or kinematic drive; render systems move to per frame |
| `script_demo` | input events, scripts, audio events, physics sync and `Step`, write-back, physics events | no transform system; audio events come right after the scripts |
| `navigation_demo` | scene logic, then `NavSystem::Update` | runs at 30 Hz: its tick rate is 30 |
| `particles_demo` | scene logic (a ball), then `ParticleSystem::Update` | logic goes in `Start` |
| `model_viewer` | animation, then transforms and render sync | same order |
| `renderer_demo` | a clock resource, then the schedule with `dt` 0 | the animation reads absolute time |
| `render_features_demo` | character move, then `PhysicsWorld::Step` | the move goes in `Start` |

## Spike: one tick, one step?

The question was whether the same ticks reached through different frame times give the same state. Frame times reach only `FixedClock`; the systems see tick lengths, so they do by construction. What had to be measured is whether a system given one tick's length takes one internal step. 200,000 ticks, Linux x86-64, `PhysicsWorld::Update` and `TakeDueSteps` called directly, navigation's accumulator arithmetic copied:

| Rate (Hz) | physics ran no step | particles ran no step | navigation |
|---|---|---|---|
| 30, 60, 120, 240 | never | never | one step every tick |
| 50, 100 | once (the first tick) | never | one step every tick |
| 90, 144 | never | once | one step every tick |
| 165 | once | once | one step every tick |

So physics and particles are told what to do (the table above) and are not handed a rounded length. Not done: a state hash of one scene with all four systems across frame times; it needs the tick, and is a test of Day 600.

## Open points

- `PhysicsWorld::Step` outside `Update` and the step's contact events: Day 600 checks they reach scripts the same way.
- What an editor needs beyond pause, step, several worlds and several viewports: nothing is designed for it.
