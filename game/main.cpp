// The game: the station from above, with the player walking in it. WASD or the arrows move, Shift sprints, the player
// faces what the pointer is over, Escape quits.

#include "app/application.h"
#include "build_paths.h"
#include "camera.h"
#include "game_world.h"
#include "log/log.h"
#include "log/output.h"
#include "platform/entry_point.h"
#include "renderer/scene_frame.h"

using namespace vse;

namespace
{

constexpr f32 kGunHeight = 1.0f;

const char
    kUsage[] = "usage: game [--pak FILE] [--frames N] [--screenshot out.ppm] [--backend wayland|x11|win32|cocoa]\n"
               "  --pak FILE      the game's assets (default: the pak the build made)\n"
               "  --frames N      stop after N frames\n"
               "  --screenshot P  draw offscreen, no window, and write the last frame to P (a binary PPM)\n"
               "Keys: W/A/S/D or the arrows move, Shift sprints, the pointer aims, Escape quits.\n";

void RegisterGameSettings(settings::Registry* registry, void*)
{
    settings::SettingDesc pak = settings::MakeText("game.pak", GAME_PAK_FILE);
    pak.env = "ENGINE_GAME_PAK";
    pak.flag = "pak";
    pak.label = "Game assets";
    pak.description = "the pak the game loads its assets from";
    pak.group = "game";
    registry->Register(pak);
}

app::ApplicationDesc Desc()
{
    app::ApplicationDesc desc;
    desc.name = "game";
    desc.headless_option = false;
    desc.usage = kUsage;
    desc.register_settings = &RegisterGameSettings;
    desc.fixed_tick_rate = true;
    desc.drawing = app::DrawingLevel::Scene;
    desc.screenshot_frames = 60;
    return desc;
}

class Game final : public app::Application
{
public:
    Game() : app::Application(Desc()) {}

protected:
    bool OnCommandLine(const os::CommandLine<HeapAllocator>& line) override
    {
        if (line.ArgCount() != 0)
        {
            out::PrintError("game: unexpected argument\n");
            return false;
        }
        return true;
    }

    void OnActions(app::InputActions& actions) override
    {
        forward_ = actions.Add("input.forward", "w,up");
        back_ = actions.Add("input.back", "s,down");
        left_ = actions.Add("input.left", "a,left");
        right_ = actions.Add("input.right", "d,right");
        sprint_ = actions.Add("input.sprint", "leftshift,rightshift");
        quit_ = actions.Add("input.pause", "escape");
    }

    void OnSceneSetup(renderer::SceneFrameSetup& setup) override
    {
        setup.max_objects = 4096;
        setup.max_lights = 64;
        setup.font_path = build_paths::LIBERATION_SANS_FONT_FILE;
    }

    bool OnStart() override
    {
        const SharedPtr<const settings::SettingsSnapshot> snapshot = Settings().Get().Snapshot();
        pak_ = String<HeapAllocator>(HeapAllocator::Default(),
                                     snapshot->Get(Settings().GetRegistry().Find(StringView("game.pak"))).AsText());
        renderer::SceneFrame& frame = *Gpu().Scene();
        if (!world_.Load(pak_.View(), Gpu().Device(), frame.Materials(), frame.Templates(), &Gpu().Resources()))
        {
            out::PrintError("game: %s\n", world_.Error());
            return false;
        }
        frame.SetOverlay(false, StringView(), StringView());
        return true;
    }

    void OnDeviceReset(rhi::Device* device) override { world_.Rebind(device); }

    void OnTick(const loop::TickInfo& tick, const app::Input& input) override
    {
        if (Actions().Pressed(quit_, input))
        {
            Quit(0);
        }
        game::PlayerControls controls;
        controls.move_x = Actions().Axis(left_, right_, input);
        controls.move_z = Actions().Axis(forward_, back_, input);
        controls.sprint = Actions().Down(sprint_, input);
        // No aim until the pointer has been over the window: the player then faces the way it walks.
        const os::InputState& state = InputNow();
        aimed_ = aimed_ || state.pointer_inside;
        if (aimed_ && Window() != nullptr && Window()->Width() != 0 && Window()->Height() != 0)
        {
            const renderer::Camera camera = game::TopDownCamera(world_.PlayerPosition(), Gpu().AspectRatio());
            controls.aiming = game::PointUnderPointer(camera, static_cast<f32>(state.mouse_x / Window()->Width()),
                                                      static_cast<f32>(state.mouse_y / Window()->Height()), kGunHeight,
                                                      &controls.aim);
        }
        world_.Tick(controls, tick.dt, tick.nanos, &Jobs());
    }

    void OnRender(f32 alpha) override
    {
        if (Screenshot())
        {
            alpha = 1.0f;
        }
        world_.Sync(alpha);
        ++frames_;
        Draw(world_.Scene(), game::TopDownCamera(world_.PlayerPosition(alpha), Gpu().AspectRatio()));
    }

    void OnShutdown() override
    {
        if (Window() != nullptr)
        {
            out::Print("game: ran %llu frames in a window\n", static_cast<unsigned long long>(frames_));
        }
    }

    bool OnScreenshot(Span<const byte>, u32, u32) override
    {
        const Vec3 at = world_.PlayerPosition();
        out::Print("game: wrote %s (player at %.2f %.2f %.2f)\n", ScreenshotPath(), static_cast<f64>(at.x),
                   static_cast<f64>(at.y), static_cast<f64>(at.z));
        return true;
    }

private:
    game::GameWorld world_;
    String<HeapAllocator> pak_{HeapAllocator::Default()};
    u32 forward_ = 0;
    u32 back_ = 0;
    u32 left_ = 0;
    u32 right_ = 0;
    u32 sprint_ = 0;
    u32 quit_ = 0;
    u64 frames_ = 0;
    bool aimed_ = false;
};

}  // namespace

int EngineMain(int argc, char** argv)
{
    Game game;
    return game.Main(argc, argv);
}

ENGINE_WINDOWED_PROGRAM(EngineMain)
