# Tutorial: A Game with Two Views

**Goal:** the smallest version of the [game](../guide/game.md)'s shape: a world that knows nothing of the keyboard, played from above or through the eyes, with a pause menu.

**You need:** [Your first application](your-first-application.md). Background: [Application](../guide/application.md) (input actions, mouse look, the user interface).

## The idea

Three things, kept apart:

| Thing | Takes | Gives |
|---|---|---|
| the world | what the player asks of one tick | where things are |
| the view | the keys and the mouse | what the player asks, and a camera |
| the menu | clicks | pause and resume |

The world is a plain class, so a test can drive it without a window. The view is the only part that knows there are two of them.

## Steps

1. **Write the world.** `Controls` is a direction over the ground; `World::Tick` moves by it.
2. **Name what the player does** in `OnActions`. Each name is a setting, so a user can rebind it.
3. **Make the view.** It turns the move keys into world directions: the same from above, turned by the look in first person. It asks for mouse look only in first person.
4. **Put a menu over it** with `app::UiLayer`. A modal dialog takes the input and lets the pointer go, so the game needs no special case for it.

## The program

The sample's scene is empty, so only the menu shows; put a floor and a figure in it as in [A 3D scene in your window](a-3d-scene-in-your-window.md) to see the two cameras.

```cpp compile standalone
#include "app/application.h"
#include "app_ui/ui_layer.h"
#include "containers/unique_ptr.h"
#include "lang/scalar.h"
#include "platform/entry_point.h"
#include "renderer/camera.h"
#include "renderer/render_scene.h"
#include "ui/layout.h"
#include "ui/widgets/buttons.h"

using namespace vse;

namespace
{

// The world: what is asked of a tick goes in, where the player stands comes out.
struct Controls
{
    Vec3 move = Vec3(0.0f, 0.0f, 0.0f);
};

struct World
{
    Vec3 player = Vec3(0.0f, 0.0f, 0.0f);
    void Tick(const Controls& controls, f32 dt) { player = player + controls.move * (4.0f * dt); }
};

renderer::Camera ViewCamera(const Vec3& feet, bool first_person, f32 yaw, f32 aspect)
{
    renderer::Camera camera;
    const Vec3 up(0.0f, 1.0f, 0.0f);
    if (first_person)
    {
        const Vec3 eye = feet + Vec3(0.0f, 1.6f, 0.0f);
        camera.SetLookAt(eye, eye + Vec3(Sin(yaw), 0.0f, Cos(yaw)), up);
    }
    else
    {
        camera.SetLookAt(feet + Vec3(0.0f, 16.0f, 6.0f), feet, up);
    }
    camera.aspect = aspect;
    return camera;
}

app::ApplicationDesc Desc()
{
    app::ApplicationDesc desc;
    desc.name = "two_views";
    desc.drawing = app::DrawingLevel::Scene;
    return desc;
}

class TwoViews : public app::Application
{
public:
    TwoViews() : app::Application(Desc()) {}

protected:
    void OnActions(app::InputActions& actions) override
    {
        forward_ = actions.Add("input.forward", "w,up", "Move forward");
        back_ = actions.Add("input.back", "s,down", "Move back");
        left_ = actions.Add("input.left", "a,left", "Move left");
        right_ = actions.Add("input.right", "d,right", "Move right");
        switch_ = actions.Add("input.switch_view", "v", "Change view");
        pause_ = actions.Add("input.pause", "escape", "Pause");
    }

    bool OnStart() override
    {
        app::UiLayerDesc desc;
        desc.font_file = StringView("assets/fonts/LiberationSans-Regular.ttf");
        scene_ = MakeUnique<renderer::RenderScene>(renderer::RenderSceneDesc());
        return ui_.Start(*this, desc);
    }

    void OnInput(const app::Input& input) override
    {
        if (dialog_ == nullptr && Actions().Pressed(pause_, input))
        {
            ShowMenu();
        }
        else if (dialog_ == nullptr && Actions().Pressed(switch_, input))
        {
            first_person_ = !first_person_;
            SetMouseLook(first_person_);
        }
        if (first_person_)
        {
            yaw_ -= static_cast<f32>(input.edges.MotionX()) * 0.002f;
        }
    }

    void OnTick(const loop::TickInfo& tick, const app::Input& input) override
    {
        if (dialog_ != nullptr)
        {
            return;  // paused
        }
        const f32 ahead = Actions().Axis(back_, forward_, input);
        const f32 side = Actions().Axis(left_, right_, input);
        // From above, the screen's up is north (-Z). Through the eyes, ahead is where they look.
        const f32 yaw = first_person_ ? yaw_ : 3.14159265f;
        const Vec3 forward(Sin(yaw), 0.0f, Cos(yaw));
        const Vec3 right(-forward.z, 0.0f, forward.x);
        Controls controls;
        controls.move = forward * ahead + right * side;
        world_.Tick(controls, static_cast<f32>(tick.dt));
    }

    void OnRender(f32) override
    {
        Draw(*scene_, ViewCamera(world_.player, first_person_, yaw_, Gpu().AspectRatio()));
    }

    void OnShutdown() override { ui_.Stop(); }

private:
    void ShowMenu()
    {
        auto panel = MakeUnique<ui::BoxLayout>(ui::Orientation::Vertical, StringView("menu"));
        auto resume = MakeUnique<ui::Button>(StringView("resume"), StringView("Resume"));
        resume->OnClick().Connect(&TwoViews::Resume, this);
        panel->AddChild(UniquePtr<ui::Widget>(resume.Release()));
        dialog_ = ui_.Surface().ShowModal(UniquePtr<ui::Widget>(panel.Release()));
    }

    static void Resume(void* user, ui::Button*)
    {
        TwoViews& self = *static_cast<TwoViews*>(user);
        self.ui_.Surface().CloseModal(self.dialog_);
        self.dialog_ = nullptr;
    }

    app::UiLayer ui_;
    UniquePtr<renderer::RenderScene> scene_;
    ui::Widget* dialog_ = nullptr;  // owned by the surface
    World world_;
    u32 forward_ = 0, back_ = 0, left_ = 0, right_ = 0, switch_ = 0, pause_ = 0;
    f32 yaw_ = 0.0f;
    bool first_person_ = false;
};

}  // namespace

int EngineMain(int argc, char** argv)
{
    TwoViews program;
    return program.Main(argc, argv);
}

ENGINE_WINDOWED_PROGRAM(EngineMain)
```

## What to notice

- `World` has no input, no camera and no menu. Keep it so and it can be tested and saved.
- The view can change at any tick: nothing in the world depends on it.
- The menu is a modal, so mouse look and the program's presses stop while it is open, without a line of code for it.

## Next

The [game](../guide/game.md) goes on from here: aiming with the pointer from above, weapons, enemies in scripts, doors, sound and saving.
