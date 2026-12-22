# Tutorial: Smoothing the Edges

**Goal:** see what each anti-aliasing method does, by switching between them in a running program.

**You need:** a desktop session and a GPU. Do [Your First Application](your-first-application.md) first: this program has the same shape. Background: [Anti-aliasing](../guide/antialiasing.md).

## The idea

Edges show aliasing best when they are thin and nearly level, and when they move. So the program draws a thin bar that turns slowly in front of the camera. `M` goes to the next method and `R` to the next render scale.

A change needs no restart. The program copies the renderer's settings, changes the one it wants and hands them to the scene frame with `FollowSettings`. The temporal filter starts its history again by itself.

## The program

```cpp compile standalone
#include "app/application.h"
#include "containers/unique_ptr.h"
#include "lang/scalar.h"
#include "log/output.h"
#include "math/matrix.h"
#include "platform/entry_point.h"
#include "renderer/antialiasing.h"
#include "renderer/material.h"
#include "renderer/mesh.h"
#include "renderer/render_scene.h"
#include "renderer/renderer.h"

using namespace vse;

namespace
{

app::ApplicationDesc Desc()
{
    app::ApplicationDesc desc;
    desc.name = "smoothing_edges";
    desc.drawing = app::DrawingLevel::Scene;
    return desc;
}

class SmoothingEdges : public app::Application
{
public:
    SmoothingEdges() : app::Application(Desc()) {}

protected:
    bool OnStart() override
    {
        if (Gpu().Device() == nullptr)
        {
            return false;
        }
        renderer::MeshData data;
        if (renderer::MakeCubeMesh(1.0f, &data) != nullptr)
        {
            return false;
        }
        bar_ = MakeShared<renderer::GpuMesh>();
        if (!bar_->Create(Gpu().Device(), data, "bar") || !bar_->MakeRecreatable(&Gpu().Resources(), data, "bar") ||
            !Gpu().Upload(Span<const renderer::GpuMeshPtr>(&bar_, 1)))
        {
            return false;
        }
        renderer::SceneFrame& frame = *Gpu().Scene();
        const renderer::MaterialId material = renderer::CreateGBufferMaterial(frame.Materials(), frame.Templates(),
                                                                              renderer::GBufferOptions(), "white");
        if (!material.IsValid())
        {
            return false;
        }
        frame.Materials()->SetVec4(material, "base_color", Vec4(0.9f, 0.9f, 0.9f, 1.0f));

        renderer::RenderSceneDesc limits;
        limits.max_objects = 1;
        limits.max_lights = 1;
        scene_ = MakeUnique<renderer::RenderScene>(limits);
        renderer::RenderObjectDesc object;
        object.mesh = bar_.Get();
        object.material = material.index;
        object.transform = BarTransform();
        object_ = scene_->AddObject(object);
        renderer::Light sun;
        sun.direction = Vec3(0.3f, 0.8f, 0.5f);
        sun.intensity = 3.0f;
        return object_.IsValid() && scene_->AddLight(sun).IsValid();
    }
    void OnInput(const app::Input& input) override
    {
        if (input.edges.Pressed(os::Key::M))
        {
            method_ = (method_ + 1) % 6;
            Follow();
        }
        if (input.edges.Pressed(os::Key::R))
        {
            scale_ = scale_ >= 2.0f ? 0.5f : scale_ * 2.0f;  // 0.5, 1, 2
            Follow();
        }
        if (input.edges.Pressed(os::Key::Escape))
        {
            Quit(0);
        }
    }
    void OnTick(const loop::TickInfo& tick, const app::Input&) override
    {
        angle_ += tick.dt * 0.1f;  // slow: crawling edges show best
        scene_->SetTransform(object_, BarTransform());
    }
    void OnRender(f32) override
    {
        renderer::Camera camera;
        camera.position = Vec3(0.0f, 0.0f, 3.0f);
        camera.aspect = Gpu().AspectRatio();
        Draw(*scene_, camera);
    }

private:
    Mat4 BarTransform() const
    {
        // Two units long and four hundredths thick, turned about the view direction: the columns are the bar's axes.
        const f32 c = Cos(angle_);
        const f32 sine = Sin(angle_);
        return Mat4::FromBasis(Vec3(2.0f * c, 2.0f * sine, 0.0f), Vec3(-0.04f * sine, 0.04f * c, 0.0f),
                               Vec3(0.0f, 0.0f, 0.04f), Vec3(0.0f, 0.0f, 0.0f));
    }
    void Follow()
    {
        static const char* const kNames[] = {"off", "smaa", "taa", "msaa2x", "msaa4x", "msaa8x"};
        renderer::SceneFrame& frame = *Gpu().Scene();
        renderer::RenderSettings wanted = frame.GetRenderer()->Settings();
        wanted.SetEnum(renderer::settings::kAntiAliasing, method_);
        wanted.SetFloat(renderer::settings::kRenderScale, scale_);
        frame.FollowSettings(wanted);
        out::Print("antialiasing %s, render scale %.1f\n", kNames[method_], static_cast<double>(scale_));
    }

    renderer::GpuMeshPtr bar_;
    UniquePtr<renderer::RenderScene> scene_;
    renderer::ObjectId object_;
    u32 method_ = static_cast<u32>(renderer::AntiAliasing::Taa);
    f32 scale_ = 1.0f;
    f32 angle_ = 0.15f;
};

}  // namespace

int EngineMain(int argc, char** argv)
{
    SmoothingEdges program;
    return program.Main(argc, argv);
}

ENGINE_WINDOWED_PROGRAM(EngineMain)
```

## What to look for

Stand close to the screen, or enlarge a screenshot.

1. **`off`:** the long edges of the bar are staircases, and the steps crawl as it turns.
2. **`smaa`:** the steps are gone, but a little crawling remains, because each frame is filtered alone.
3. **`taa`:** steady and smooth. It builds up over a few frames after you switch.
4. **`msaa4x`:** sharp and steady edges, with no history.
5. **`R`:** at scale 0.5 the bar is blurred and jagged whatever the method; at 2 even `off` looks smooth.

The line printed is what you asked for. When the device lacks a sample count it draws with a lower one and the log says so.

## Next

In a game, make the method a choice of the player's: it is the setting `renderer.antialiasing`, so the [settings screen](../guide/ui.md) and the configuration file already know it. If your camera can jump, call `CutHistory`
([Anti-aliasing](../guide/antialiasing.md), "Cameras that jump").
