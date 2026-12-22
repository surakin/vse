# Application

Status: windows, input and settings (`engine/app`). Drawing is the program's own.

`app::Application` is the base class of a program. It is a [main loop](main-loop.md) that also owns the window, the input, the settings, the job scheduler and the set-up of the crash handler. A program derives from it, fills in the hooks it needs and calls `Main`.

```cpp
struct Game : app::Application
{
    using app::Application::Application;

    bool OnStart() override { return true; }
    void OnTick(const loop::TickInfo& tick, const app::Input& input) override {}
};

int EngineMain(int argc, char** argv)
{
    app::ApplicationDesc desc;
    desc.name = "game";
    Game game(desc);
    return game.Main(argc, argv);
}

ENGINE_WINDOWED_PROGRAM(EngineMain)
```

## Hooks

| Hook | When |
|---|---|
| `OnCommandLine(line)` | before anything is opened: the program's own options |
| `OnStart()` | once, with the window open; false ends the program |
| `OnEvent(event)` | each event of a frame |
| `OnInput(input)` | once a frame, before the ticks |
| `OnTick(tick, input)` | each tick |
| `OnFrame(seconds)` | once a frame, after the ticks, with a window or without |
| `OnRender(alpha)` | once a frame when there is a window |
| `OnShutdown()` | once, if `OnStart` succeeded |

The order is fixed. `Quit(code)` ends the run: the frame it is called in has no further ticks, no `OnFrame` and no `OnRender`, and `Main` returns the code; closing the window quits with 0. A failed start is 1, a bad command line 2.

## Input

`app::Input` has `state`, what is down now, and `edges`, what was pressed, released, scrolled or moved. In `OnInput` the edges are the frame's. In `OnTick` they are what no tick has had yet (input made while the loop is paused is for `OnInput` only): a press reaches exactly one tick, when a frame runs none or several, and also a press made and released between two polls. Read what should happen once a frame, such as a pause key, in `OnInput`.

## Command line and settings

`--frames N` stops after `N` frames. `--headless` opens no window; with `--frames N` the program then runs on a clock of its own and stops after `N` ticks (frames, while paused), and without it it keeps real time. `--help`, `--set`, `--settings` and the other settings options are read too ([settings](settings.md)).

| Setting | Default | Meaning |
|---|---|---|
| `app.tick_rate` (`--tick-rate`) | 60, or the program's `tick_rate` | simulation ticks a second |
| `app.max_ticks_per_frame` | 4 | the most ticks one frame runs |
| `app.frame_cap` | 0 | the most frames a second; 0 is no cap |

A program declares its own options in `ApplicationDesc::options` and its own settings with `register_settings`.

## Testing

`ApplicationDesc` takes a `loop::TimeSource` and an `app::InputSource`, so a test drives a program with its own clock and events and no window.
