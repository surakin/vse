# I want to...

Status: written. A way into the documentation by what you want to do. Each line names the page to read and, when there is one, the tutorial that builds a working program.

## Get started

| I want to | Read |
|---|---|
| build the engine and run something | [Getting started](getting-started.md) |
| understand the words used here | [Glossary](glossary.md) |
| know why there is no `std::vector` | [Standard types](foundation-types.md) |
| run the tests that matter for my change | [Building and testing](building-and-testing.md) |
| build on Linux, Windows or macOS | [Linux](linux.md), [Windows](windows.md), [macOS](macos.md) |

## Put something on the screen

| I want to | Read |
|---|---|
| write a program or a game on the engine | [Your first application](../tutorials/your-first-application.md), [Application](application.md), [Main loop](main-loop.md) |
| see how a whole game is put together | [The game](game.md), [A game with two views](../tutorials/a-game-with-two-views.md) |
| smooth jagged edges and shimmer | [Smoothing the edges](../tutorials/smoothing-the-edges.md), [Anti-aliasing](antialiasing.md) |
| open a window | [Open a window](../tutorials/hello-window.md), [Windowing and input](platform-windowing-and-input.md) |
| react to the keyboard and mouse | [Handle keyboard and mouse input](../tutorials/handling-input.md) |
| clear the screen with the graphics layer | [Clear a window with the RHI](../tutorials/hello-rhi.md), [RHI](rhi.md) |
| draw a lit 3D scene | [From a scene to a lit frame](../tutorials/hello-renderer.md), [A 3D scene in your window](../tutorials/a-3d-scene-in-your-window.md), [Renderer](renderer.md) |
| give the scene a sky, with reflections | [Lighting a world with a sky](../tutorials/lighting-a-world-with-a-sky.md), [Renderer](renderer.md) |
| draw a landscape from a height map that bodies can walk on | [Making a landscape](../tutorials/making-a-landscape.md), [Terrain](terrain.md) |
| draw a forest, or any number of copies of a mesh | [A forest in one draw](../tutorials/a-forest-in-one-draw.md), [Instancing](instancing.md), [The render features demo](render-features-demo.md) |
| write a shader | [Shaders](rhi-shaders.md) |
| draw text or build a user interface | [Text](text.md), [UI](ui.md) |
| let the user change quality settings while running | [Render settings](render-settings.md) |

## Make a world that moves

| I want to | Read |
|---|---|
| store game objects | [ECS](ecs.md) |
| ask what is near something, or cast a ray | [Ask what is near something](../tutorials/spatial-queries.md), [Spatial](spatial.md) |
| make a level walkable, move a crowd across it, or open and close a door | [Making a level walkable](../tutorials/making-a-level-walkable.md), [A crowd that does not collide](../tutorials/a-crowd-that-does-not-collide.md), [Doors and moving crates](../tutorials/doors-and-moving-crates.md), [Navigation](navigation.md) |
| have bodies fall, collide and stack | [Physics in your window](../tutorials/physics-in-your-window.md), [Physics](physics.md) |
| play sound, including positional sound | [Sound in your window](../tutorials/audio-in-your-window.md), [Audio](audio.md) |
| script gameplay in Lua on every core | [Your first script](../tutorials/your-first-script.md), [Using every core](../tutorials/using-every-core.md), [Why scripts run on many threads](scripting-and-threads.md), [Scripting](scripting.md) |
| make fire, smoke, sparks or rain | [Your first effect](../tutorials/your-first-effect.md), [Fire, smoke and sparks](../tutorials/fire-smoke-and-sparks.md), [Rain that splashes](../tutorials/rain-that-splashes.md), [Particles](particles.md) |
| know why particles run on the CPU or the GPU | [Which simulator runs](../tutorials/which-simulator-runs.md), [Particles](particles.md) |
| play skeletal animation | [Animation](animation.md) |
| load models, textures and levels | [Assets](assets.md) |

## Work with data and the outside world

| I want to | Read |
|---|---|
| read or write files | [I/O](io.md), [Read a file asynchronously](../tutorials/async-file-io.md) |
| save and load a world | [Save a world without stalling the frame](../tutorials/saving-a-world.md), [Storage](storage.md) |
| use a database | [Database](database.md) |
| talk over a network | [Talk over the network](../tutorials/talking-over-the-network.md), [Net](net.md) |
| make something configurable | [Settings](settings.md) |

## Run work in parallel

| I want to | Read |
|---|---|
| run tasks on all cores | [Run work in parallel with jobs](../tutorials/parallel-jobs.md), [Jobs](jobs.md) |
| use threads, atomics or locks directly | [Sync](foundation-sync.md) |

## Use the engine from another program

| I want to | Read |
|---|---|
| load the engine as a shared library and call its C API | [Load the engine and clear a window](../tutorials/loading-the-engine.md), [Engine as a library](engine-library.md) |

## Find out why something broke

| I want to | Read |
|---|---|
| read a crash dump or a stack trace | [Debugging](foundation-debugging.md) |
| understand an assertion or a log line | [Logging and assertions](foundation-logging-and-assert.md) |
| see what is a known problem | `KNOWN-ISSUES.md` in the repository root |
| see why a check rejected my code | [Building and testing](building-and-testing.md), the section on gates |

## Change the engine

| I want to | Read |
|---|---|
| add a module or a dependency | `ARCHITECTURE.md`, then [Building and testing](building-and-testing.md) |
| port to a new platform | [Porting debugging](porting-debugging.md), `engine/foundation/io/BACKEND.md` and the other `BACKEND.md` files |
| follow the rules of the house | `CLAUDE.md` |
