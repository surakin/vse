# Main loop

Status: the clock and the loop (`engine/loop`).

`loop::MainLoop` runs a program's frames and keeps the simulation on a clock of fixed ticks. It knows no window, renderer or system: a program derives from it and fills in four functions.

## A frame

| Function | When | For |
|---|---|---|
| `BeginFrame(seconds)` | once | input, and everything else that happens once a frame |
| `Tick(tick)` | 0 or more times | the simulation; `tick` has the index and the length |
| `Render(alpha)` | once | drawing, blended `alpha` of the way through the last tick |
| `EndFrame()` | once | |

`Run` runs frames until `Quit`. `RunFrame` runs one, for a program that another loop drives. After `Quit` the frame's other ticks and its `Render` are left out; `EndFrame` is still called.

## The clock

`loop::ClockConfig` sets the ticks a second (60) and the most ticks a frame runs (4). `loop::FixedClock` turns frame lengths into ticks with whole-number arithmetic, so the number of ticks after any time does not depend on how the time was cut into frames. Time beyond the cap (after a stall) is dropped and counted (`DroppedTicks`). A time scale above 1 raises the cap by the same factor.

Every tick has the same `dt`. Its length in nanoseconds (`TickInfo::nanos`) varies by one so that `tick_rate` ticks are exactly a second; pass it to a system that keeps time in nanoseconds.

## Controls

- `SetPaused` stops the ticks; frames go on and draw what was on the screen. Time spent paused is not made up.
- `StepOnce` runs one tick of a paused loop, and the frames after it draw its whole result.
- `SetTimeScale` (0 to 100) makes simulated time pass slower or faster.
- `LoopConfig::frame_cap_nanos` is the least time between two frames of `Run`.

## Testing

A loop takes a `loop::TimeSource`. A test gives one it moves by hand, so ticks do not depend on the machine's speed.

## One order for a tick

`sim::Tick(stages, time)` (`engine/simulation`) calls the stages of `sim::TickStages` once each, in this order: `Start`, `Animate`, `Navigate`, `Scripts`, `PhysicsFollow`, `Schedule`, `Particles`, `AfterSchedule`, `PhysicsSettle`, `PhysicsEvents`, `Audio`, `End`. The C API's `frame` runs its worlds through it.

`sim::SystemStages` fills the stages over the systems a program owns, named in a `sim::TickWorld`; a null system is left out. A program derives from it for `Start`, `AfterSchedule` and `End`. From a loop's `Tick`:

```cpp
sim::Tick(stages, sim::TickTime{tick.dt, tick.nanos, true});
```

Under a fixed tick (`TickTime::fixed`) every system takes one step a tick: physics steps at the tick rate (give the schedule `MakePhysicsStepSystem(StepMode::OnePerRun)`), scripts run `on_fixed_update` once, and particles advance by the tick's nanoseconds. A navigation system's `fixed_step` is the program's to set to the tick's length. A world ticks only when the program calls `Tick` for it, so an editor keeps an edit world that stands still beside one that runs. The schedule's render stage is not part of a fixed tick; a loop's program runs it from `Render`.

## Drawing between ticks

`scene::TransformHistory` keeps where drawn things were a tick ago. Call `Record(world)` before every tick, set `SceneLink::history`, and in `Render(alpha)` set `SceneLink::alpha` before running the render stage:

```cpp
void Tick(const loop::TickInfo& tick) override
{
    history.Record(world);
    sim::Tick(stages, sim::TickTime{tick.dt, tick.nanos, true});
}

void Render(f32 alpha) override
{
    link.alpha = alpha;
    schedule.RunRender(world, frame_seconds);
}
```

`SystemStages` runs a fixed tick with `Schedule::RunSimulation`, every stage but `kRender`; the program runs `RunRender` once a frame, even when nothing is drawn, so that the removal logs are pruned.

The render sync then draws objects, lights, the camera and skinned poses the blend of the last two ticks, which is up to one tick behind the simulation. A new entity is drawn where it is until the second `Record` that sees it; `Snap(entity)` does the same for a teleport. `Unblend(entity)` never blends an entity, for one the program places every frame (a weapon held before the camera); it is not a teleport, so the entity keeps its motion for temporal anti-aliasing. The blend is between what `Record` saw and what the world holds now, so a value written outside a tick (a mouse-look camera in `BeginFrame`, an editor drag while paused) is also shown only `alpha` of the way unless it is snapped. The history writes nothing into the world, so the simulation is the same with it or without. Particles, terrain, instance sets and trees, and morph weights are drawn as of the last tick.
