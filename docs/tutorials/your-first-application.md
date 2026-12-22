# Tutorial: Your First Application

**Goal:** write a program on `app::Application`: first a simulation that runs without a window, then the same shape with a window and a cube on screen.

**You need:** a built tree (see [Getting started](../guide/getting-started.md)); a desktop session and a GPU for the second program. Background: [Application](../guide/application.md) and [Main loop](../guide/main-loop.md).

## The idea

You do not write a main loop. You derive from `app::Application`, fill in the functions you need and call `Main`. The application owns the window, the input, the settings, the job scheduler and the device, and calls you:

| You want to | Fill in |
|---|---|
| make things before the first frame | `OnStart` |
| react to a key once, such as pause | `OnInput` |
| advance the simulation | `OnTick` |
| do something once a frame | `OnFrame` |
| draw | `OnRender` |
| take things down | `OnShutdown` |

The simulation goes in `OnTick` and nowhere else. A tick always has the same length, so the simulation gives the same result at 30 frames a second and at 300.

## Steps

1. **Describe the program.** An `app::ApplicationDesc` says its name, whether it has a window, and what drawing it needs. The strings must live as long as the application.
2. **Derive and fill in.** Start with `OnTick` alone.
3. **Call `Main`** and return what it returns.

## A program without a window

Sixty ticks a second of a falling ball, for two simulated seconds. `--frames N` runs exactly `N` ticks, on a clock of its own and as fast as it can.

```cpp compile run standalone
#include "app/application.h"
#include "log/output.h"

using namespace vse;

namespace
{

app::ApplicationDesc Desc()
{
    app::ApplicationDesc desc;
    desc.name = "falling_ball";
    desc.window = false;  // no window and no device
    desc.headless_option = false;
    return desc;
}

class FallingBall : public app::Application
{
public:
    FallingBall() : app::Application(Desc()) {}

protected:
    bool OnStart() override
    {
        return true;  // false ends the program with a failure
    }
    void OnTick(const loop::TickInfo& tick, const app::Input&) override
    {
        speed_ -= 9.81f * tick.dt;
        height_ += speed_ * tick.dt;
        ++ticks_;
    }
    void OnShutdown() override { out::Print("after %u ticks the ball is at %.1f m\n", ticks_, static_cast<double>(height_)); }

private:
    f32 height_ = 100.0f;
    f32 speed_ = 0.0f;
    u32 ticks_ = 0;
};

}  // namespace

int main()
{
    char name[] = "falling_ball";
    char frames[] = "--frames=120";
    char* argv[] = {name, frames};
    FallingBall program;
    return program.Main(2, argv);
}
```

It prints, after the engine's own start-up line:

```text
after 120 ticks the ball is at 80.2 m
```

A real program passes its own `argc` and `argv` to `Main`; the sample makes them up so that it can run by itself.

## A window with a cube

Set `drawing` to `Scene` and the application makes the device and a renderer. You make what is drawn in `OnStart` and call `Draw` in `OnRender`. The cube turns in `OnTick`; Space pauses it, in `OnInput`, and the picture goes on being drawn.

```cpp compile standalone
#include "app/application.h"
#include "containers/unique_ptr.h"
#include "math/quaternion.h"
#include "platform/entry_point.h"
#include "renderer/material.h"
#include "renderer/mesh.h"
#include "renderer/render_scene.h"

using namespace vse;

namespace
{

app::ApplicationDesc Desc()
{
    app::ApplicationDesc desc;
    desc.name = "turning_cube";
    desc.drawing = app::DrawingLevel::Scene;
    return desc;
}

class TurningCube : public app::Application
{
public:
    TurningCube() : app::Application(Desc()) {}

protected:
    bool OnStart() override
    {
        if (Gpu().Device() == nullptr)
        {
            return false;  // --headless: there is nothing to draw with
        }
        renderer::MeshData data;
        if (renderer::MakeCubeMesh(1.0f, &data) != nullptr)
        {
            return false;
        }
        cube_ = MakeShared<renderer::GpuMesh>();
        // Recreatable: the mesh comes back after a lost device or a settings change.
        if (!cube_->Create(Gpu().Device(), data, "cube") || !cube_->MakeRecreatable(&Gpu().Resources(), data, "cube") ||
            !Gpu().Upload(Span<const renderer::GpuMeshPtr>(&cube_, 1)))
        {
            return false;
        }
        renderer::SceneFrame& frame = *Gpu().Scene();
        const renderer::MaterialId material = renderer::CreateGBufferMaterial(frame.Materials(), frame.Templates(),
                                                                              renderer::GBufferOptions(), "red");
        if (!material.IsValid())
        {
            return false;
        }
        frame.Materials()->SetVec4(material, "base_color", Vec4(0.9f, 0.1f, 0.1f, 1.0f));

        renderer::RenderSceneDesc limits;
        limits.max_objects = 1;
        limits.max_lights = 1;
        scene_ = MakeUnique<renderer::RenderScene>(limits);
        renderer::RenderObjectDesc object;
        object.mesh = cube_.Get();
        object.material = material.index;
        object.transform = Mat4::Identity();
        object_ = scene_->AddObject(object);
        renderer::Light sun;
        sun.direction = Vec3(0.3f, 0.8f, 0.5f);
        sun.intensity = 3.0f;
        return object_.IsValid() && scene_->AddLight(sun).IsValid();
    }
    void OnInput(const app::Input& input) override
    {
        if (input.edges.Pressed(os::Key::Space))
        {
            SetPaused(!Paused());
        }
        if (input.edges.Pressed(os::Key::Escape))
        {
            Quit(0);
        }
    }
    void OnTick(const loop::TickInfo& tick, const app::Input&) override
    {
        angle_ += tick.dt;
        scene_->SetTransform(object_, Quaternion::FromAxisAngle(Vec3(0.0f, 1.0f, 0.0f), angle_).ToMat4());
    }
    void OnRender(f32) override
    {
        renderer::Camera camera;
        camera.position = Vec3(0.0f, 0.0f, 3.0f);
        camera.aspect = Gpu().AspectRatio();
        Draw(*scene_, camera);
    }

private:
    renderer::GpuMeshPtr cube_;
    UniquePtr<renderer::RenderScene> scene_;
    renderer::ObjectId object_;
    f32 angle_ = 0.0f;
};

}  // namespace

int EngineMain(int argc, char** argv)
{
    TurningCube program;
    return program.Main(argc, argv);
}

ENGINE_WINDOWED_PROGRAM(EngineMain)
```

## What you get without writing it

- `--help` and `--list-settings`, `--set KEY=VALUE`, a settings file of the program's own.
- `--backend`, `--rhi` and `--gpu`, to choose the window system, the graphics backend and the GPU.
- `--frames N` to stop after `N` frames, and `--screenshot FILE` to draw one picture without a window.
- A window that keeps drawing while it is resized, stops drawing when it is minimised, and recovers from a lost device.

## Common mistakes

- **Moving things in `OnRender`.** It runs a different number of times a second on every machine, and also while a window is being resized. Move things in `OnTick`.
- **Reading a key with `IsDown` in `OnTick` to toggle something.** It is true for every tick the key is held. Use `input.edges.Pressed`.
- **Keeping a pointer to the device.** It changes when the device is made again. Ask `Gpu().Device()` each time.

## Where next

- The demos are complete programs on the same base class: `demos/physics_demo`, `demos/particles_demo`, `demos/model_viewer`.
- [Application](../guide/application.md): every hook and option.
