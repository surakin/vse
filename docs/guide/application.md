# Application

Status: windows, input, settings and drawing (`engine/app`).

`app::Application` is the base class of a program. It is a [main loop](main-loop.md) that also owns the window, the input, the settings, the job scheduler and the set-up of the crash handler. A program derives from it, fills in the hooks it needs and calls `Main`.

A program does not write a loop, and it does not choose the order of a frame. It says what it is (`ApplicationDesc`), fills in the functions it needs, and is called: input, then as many ticks of fixed length as the time that passed asks for, then one drawing. The simulation belongs in the ticks, so that it does not depend on the frame rate; everything that only shows it belongs after them. [Your First Application](../tutorials/your-first-application.md) builds two programs step by step.

```cpp compile standalone
#include "app/application.h"
#include "platform/entry_point.h"

using namespace vse;

struct Game : app::Application
{
    using app::Application::Application;

    bool OnStart() override { return true; }
    void OnTick(const loop::TickInfo&, const app::Input&) override {}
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
| `OnCommandLine(line)` | before anything is opened: the program's own options (copy the strings to keep: the line goes with the call) |
| `OnCommandOnly(exit_code)` | once the settings are read, before any window or device: true ends the program there (a list of the GPUs, a file that cannot be read) |
| `OnDeviceSetup(info)` | before the device is made: complete its description |
| `OnStart()` | once, with the window open; false ends the program |
| `OnEvent(event)` | each event of a frame |
| `OnInput(input)` | once a frame, before the ticks |
| `OnTick(tick, input)` | each tick |
| `OnFrame(seconds)` | once a frame, after the ticks, with a window or without |
| `OnRender(alpha)` | once a frame when the window is shown or a screenshot is made, and again while a resize holds the thread: draw only |
| `OnShutdown()` | once, if `OnStart` succeeded |

The order is fixed. `Quit(code)` ends the run: the frame it is called in has no further ticks, no `OnFrame` and no `OnRender`, and `Main` returns the code; closing the window quits with 0. A failed start or a failed frame is 1, a bad command line 2, a GPU that was lost and could not be had back 3.

A window shows more than the program's name with `SetWindowTitle`, called in `OnCommandLine`. A program may also override `OnSchedulerConfig` (a `--threads` option), call `SetFrames` in `OnCommandLine` (a count of its own, such as `--steps`), and call `Fail` in `OnShutdown` to end with a failure code. A program has one job system: hand `Jobs()` to whatever needs a scheduler.

A tick that can cost more than its length needs `max_ticks_per_frame = 1`: catching up would only make each frame slower.

## Drawing

`ApplicationDesc::drawing` says what is made before `OnStart`, reached through `Gpu()`:

| Level | What | The program |
|---|---|---|
| `None` | no device | draws nothing; with a window, the loop runs at the tick rate unless `app.frame_cap` says otherwise |
| `Device` | a device and a swapchain | records its own frames; calls `Gpu().Recover()` when `Device()->DeviceLost()` |
| `Scene` | also a `renderer::SceneFrame` and its renderer | calls `Draw(scene, camera)` in `OnRender` |

```cpp
void OnRender(f32 alpha) override
{
    camera.aspect = Gpu().AspectRatio();
    Draw(*scene, camera);
}
```

- `OnSceneSetup` completes the frame's set-up (the font, object counts) before it is made.
- Upload meshes with `Gpu().Upload(meshes)`. Make them recreatable (`MakeRecreatable(&Gpu().Resources(), ...)`), so that a reset brings them back ([renderer](renderer.md), "Surviving a reset").
- `DrawAt(scene, camera, seconds, delta)` draws with a time of the program's own for what animates in the shaders.
- `OnResetBegin(stage)` and `OnResetEnd(ok)` surround a change the renderer makes.
- `OnDeviceReset(device)` is for what holds handles without registering, such as a scene's bindings.
- A program may release GPU objects in `OnShutdown` or leave them to its own destructor: the device is destroyed after the derived class's members.
- A resized window is followed by the renderer, a minimised one is not drawn, and drawing goes on while the system holds the thread during a resize, and while the loop is paused.
- Settings changes at run time go through `Gpu().Scene()->GetRenderer()->ApplySettings`.
- Several views: `Draw` for the window, and `Gpu().Scene()->Render` with a `renderer::FrameTarget` for each further one (a `renderer::ViewportTarget` owns a texture that survives a reset). A frame with a target of its own presents nothing.

`--screenshot FILE` draws with no window to a texture, on a clock of its own, and writes the picture after `--frames` ticks (`ApplicationDesc::screenshot_frames`, 240 by default) as a binary PPM. The texture's size and format are `screenshot_width`, `screenshot_height` and `screenshot_format`, and `Gpu().ResizeTarget` changes the size during a run. `OnScreenshot(rgba, width, height)` is given the picture after it is written, to compare or measure it; returning false fails the run. A level `Device` program calls `Gpu().TargetDrawn()` once it has drawn into `Gpu().Target()`; a run that drew nothing fails. A `--headless` run has no device: `Gpu().Device()` is null.

## Input

`app::Input` has `state`, what is down now, and `edges`, what was pressed, released, scrolled or moved. In `OnInput` the edges are the frame's. In `OnTick` they are what no tick has had yet (input made while the loop is paused is for `OnInput` only): a press reaches exactly one tick, when a frame runs none or several, and also a press made and released between two polls. Read what should happen once a frame, such as a pause key, in `OnInput`.

## Input actions and mouse look

A program names what the player does and never asks about keys. It declares its actions in `OnActions`, before the settings are loaded; each is a setting `input.<name>` holding the bindings by name, separated by commas (`w,up`; `mouse_left`; empty for unbound):

```cpp
void OnActions(app::InputActions& actions) override
{
    fire_ = actions.Add("input.fire", "mouse_left");
    forward_ = actions.Add("input.forward", "w,up");
    back_ = actions.Add("input.back", "s,down");
}
void OnTick(const loop::TickInfo&, const app::Input& input) override
{
    const f32 move = Actions().Axis(back_, forward_, input);
    if (Actions().Pressed(fire_, input))
    {
        Shoot();
    }
}
```

A third argument names the action for a settings screen (`actions.Add("input.fire", "mouse_left", "Fire")`). An action takes up to eight bindings. A user rebinds them like any setting (`--set input.fire=space`, the settings file), and a change takes effect from the next frame. A name that is no key or button is left out and logged.

Scripts see the same actions: fill a `script_media::InputMap` with `AddAction(actions.Name(i), actions.Bindings(i))`, and again (after `Clear`) when `actions.Version()` changes.

`SetMouseLook(true)` asks for mouse look: the pointer is hidden and held, and `input.edges.MotionX()`/`MotionY()` report its motion. It is let go while the window has no focus and while the user interface has a modal or a popup open, and taken again afterwards; `MouseLook()` says whether it is on. A window that cannot hold the pointer reports no motion.

## A user interface

`app::UiLayer` (`app_ui/ui_layer.h`) puts a widget tree over the program. Make it a member, start it in `OnStart` and add widgets under `Root()`, an anchor layout over the whole surface ([ui](ui.md)):

```cpp
bool OnStart() override
{
    app::UiLayerDesc desc;
    desc.font_file = StringView("fonts/LiberationSans-Regular.ttf");
    if (!ui.Start(*this, desc))
    {
        return false;
    }
    auto play = MakeUnique<ui::Button>(StringView("play"), StringView("Play"));
    play->OnClick().Connect(&Game::Play, this);
    ui.Root().AddChild(UniquePtr<ui::Widget>(play.Release()));
    return true;
}
```

The layer feeds the widgets the input, draws them over what `Draw` renders (screenshots included, level `Scene` only), follows the window's content scale and size, and rebuilds its drawing after a device reset. Without a device the widgets and their input still work.

What the interface uses does not reach the program. While a modal dialog or a popup is open it takes every key, button, wheel and relative motion, and nothing reads as held. Otherwise it takes a press, a wheel turn or a key that a widget or a shortcut handles (Space on a focused button), a press or a turn over a widget that can hold the focus, and keys while a text widget has the focus. The program gets the release of everything whose press it got. A menu the game shows is therefore best a modal (`Surface().ShowModal`). The layer draws through `SceneFrame::SetFrameOverlay` (by `Graphics::SetOverlay`), apart from the composition hooks, which stay the program's own. It can give the widgets images with `SetImage`.

Anything else that needs to see input first implements `app::Layer` and is given to `SetLayer`.

## Command line and settings

`--frames N` stops after `N` frames. `--headless` opens no window (a program that can only draw sets `ApplicationDesc::headless_option` to false and has no such option); with `--frames N` the program then runs on a clock of its own and stops after `N` ticks (frames, while paused), and without it it keeps real time. `--help`, `--set`, `--settings` and the other settings options are read too ([settings](settings.md)).

| Setting | Default | Meaning |
|---|---|---|
| `app.tick_rate` (`--tick-rate`) | 60, or the program's `tick_rate` | simulation ticks a second |
| `app.max_ticks_per_frame` | 4, or the program's `max_ticks_per_frame` | the most ticks one frame runs |
| `app.frame_cap` | 0 | the most frames a second; 0 is no cap (a window with no device then runs at the tick rate) |

A program whose simulation is built for one step length sets `fixed_tick_rate`, and another `app.tick_rate` is refused.

A program declares its own options in `ApplicationDesc::options` and its own settings with `register_settings`.

## Programs that run once, or without a window

Set `window = false`, and `headless_option = false` for a program that never has one. A program that does one job does it in `OnStart` and calls `Quit` with its exit code. One that steps a world does it in `OnTick`; with `--frames N` (or `SetFrames`) it runs `N` ticks as fast as it can.

## Testing

`ApplicationDesc` takes a `loop::TimeSource` and an `app::InputSource`, so a test drives a program with its own clock and events and no window.
