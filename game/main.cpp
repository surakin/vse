// The game: the station, with the player walking in it, seen from above or from the player's eyes. WASD or the arrows
// move, Shift sprints, the pointer aims (from above) or looks (first person), the left button fires, R reloads, 1 and
// 2 choose the weapon, V changes view, Escape quits.

#include "app/application.h"
#include "audio/audio_settings.h"
#include "audio/audio_system.h"
#include "build_paths.h"
#include "containers/array.h"
#include "cstr/format.h"
#include "game_world.h"
#include "log/log.h"
#include "log/output.h"
#include "os/os.h"
#include "particles/particle_settings.h"
#include "platform/entry_point.h"
#include "presentation.h"
#include "renderer/scene_frame.h"
#include "view.h"

using namespace vse;

namespace
{

constexpr const char* kViews[] = {"top_down", "first_person"};

const char kUsage[] =
    "usage: game [--view top_down|first_person] [--pak FILE] [--frames N] [--screenshot out.ppm] [--backend wayland|x11|win32|cocoa]\n"
    "  --pak FILE      the game's assets (default: the pak the build made)\n"
    "  --frames N      stop after N frames\n"
    "  --screenshot P  draw offscreen, no window, and write the last frame to P (a binary PPM)\n"
    "Keys: W/A/S/D or the arrows move, Shift sprints, the pointer aims or looks, the left button fires,\n"
    "      R reloads, 1 and 2 choose the weapon, V changes view, Escape quits.\n";

void RegisterGameSettings(settings::Registry* registry, void*)
{
    settings::SettingDesc pak = settings::MakeText("game.pak", GAME_PAK_FILE);
    pak.env = "ENGINE_GAME_PAK";
    pak.flag = "pak";
    pak.label = "Game assets";
    pak.description = "the pak the game loads its assets from";
    pak.group = "game";
    registry->Register(pak);

    settings::SettingDesc scripts = settings::MakeText("game.scripts", "");
    scripts.env = "ENGINE_GAME_SCRIPTS";
    scripts.flag = "scripts";
    scripts.label = "Script sources";
    scripts.description = "a folder of the game's Lua sources, taken up again when they change (none when empty)";
    scripts.group = "game";
    scripts.flags = settings::kAdvanced;
    registry->Register(scripts);

    settings::SettingDesc view = settings::MakeEnum("game.view", kViews, 2, 0);
    view.env = "ENGINE_GAME_VIEW";
    view.flag = "view";
    view.label = "View";
    view.description = "where the game is seen from; V changes it while playing";
    view.group = "game";
    registry->Register(view);

    settings::SettingDesc look = settings::MakeFloat("game.mouse_sensitivity", 0.0025, 0.0001, 0.02);
    look.env = "ENGINE_GAME_MOUSE_SENSITIVITY";
    look.flag = "mouse-sensitivity";
    look.label = "Mouse sensitivity";
    look.description = "radians the first-person view turns for a pixel of the mouse";
    look.group = "game";
    registry->Register(look);

    settings::SettingDesc auto_fire = settings::MakeBool("game.auto_fire", false);
    auto_fire.env = "ENGINE_GAME_AUTO_FIRE";
    auto_fire.flag = "auto-fire";
    auto_fire.label = "Hold the trigger";
    auto_fire.description = "fires without a button, for the tests and for looking at the weapons";
    auto_fire.group = "game";
    auto_fire.flags = settings::kAdvanced;
    registry->Register(auto_fire);

    settings::SettingDesc mute = settings::MakeBool("game.mute", false);
    mute.env = "ENGINE_GAME_MUTE";
    mute.flag = "mute";
    mute.label = "No sound";
    mute.description = "opens no sound device; the game mixes into nothing";
    mute.group = "game";
    registry->Register(mute);

    settings::SettingDesc effects = settings::MakeFloat("game.sound_volume", 1.0, 0.0, 1.0);
    effects.env = "ENGINE_GAME_SOUND_VOLUME";
    effects.flag = "sound-volume";
    effects.label = "Sound volume";
    effects.description = "how loud the sounds of the game are";
    effects.group = "game";
    registry->Register(effects);

    settings::SettingDesc music = settings::MakeFloat("game.music_volume", 0.4, 0.0, 1.0);
    music.env = "ENGINE_GAME_MUSIC_VOLUME";
    music.flag = "music-volume";
    music.label = "Music volume";
    music.description = "how loud the music is";
    music.group = "game";
    registry->Register(music);

    audio::RegisterAudioSettings(registry);
    particles::RegisterParticleSettings(registry);

    settings::SettingDesc every = settings::MakeInt("game.switch_every", 0, 0, 100000);
    every.env = "ENGINE_GAME_SWITCH_EVERY";
    every.flag = "switch-every";
    every.label = "Change view every";
    every.description = "changes the view every so many ticks (0: never); for the tests and for looking at a switch";
    every.group = "game";
    every.flags = settings::kAdvanced;
    registry->Register(every);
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
        switch_ = actions.Add("input.switch_view", "v");
        fire_ = actions.Add("input.fire", "mouse_left");
        reload_ = actions.Add("input.reload", "r");
        rifle_ = actions.Add("input.weapon_1", "1");
        repeater_ = actions.Add("input.weapon_2", "2");
        use_ = actions.Add("input.use", "e");
        restart_ = actions.Add("input.restart", "enter");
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
        scripts_ = String<HeapAllocator>(
            HeapAllocator::Default(),
            snapshot->Get(Settings().GetRegistry().Find(StringView("game.scripts"))).AsText());
        frame.SetOverlay(false, StringView(), StringView());
        audio::AudioSystemConfig sound;
        sound.settings = audio::AudioSettingsFromRegistry(Settings().GetRegistry());
        // A picture drawn offscreen is for looking at, not for hearing.
        sound.kind = Setting("game.mute").AsBool() || Screenshot() ? audio::DeviceKind::Null
                                                                   : audio::DeviceKind::Platform;
        sound_.Init(sound, os::MonotonicTimeNanos());
        if (!StartLevel())
        {
            return false;
        }
        ApplyView();
        switches_ = 0;  // the view it starts in is no change
        return true;
    }

    void OnInput(const app::Input& input) override
    {
        if (Actions().Pressed(switch_, input))
        {
            SwitchView();
        }
        ApplyView();
        const f64 sensitivity = Setting("game.mouse_sensitivity").AsFloat();
        view_.Look(input.edges.MotionX(), input.edges.MotionY(), static_cast<f32>(sensitivity));
        if (Window() != nullptr && Window()->Width() != 0 && Window()->Height() != 0)
        {
            view_.Pointer(input.state.pointer_inside, static_cast<f32>(input.state.mouse_x / Window()->Width()),
                          static_cast<f32>(input.state.mouse_y / Window()->Height()));
        }
    }

    void OnDeviceReset(rhi::Device* device) override
    {
        world_->Rebind(device);
        if (show_.Get() != nullptr)
        {
            show_->Rebind(device);
        }
    }

    void OnTick(const loop::TickInfo& tick, const app::Input& input) override
    {
        if (Actions().Pressed(quit_, input))
        {
            Quit(0);
        }
        const i64 every = Setting("game.switch_every").AsInt();
        if (every > 0 && tick.index > 0 && tick.index % static_cast<u64>(every) == 0)
        {
            SwitchView();
            ApplyView();
        }
        const bool over = world_->Phase() == game::LevelPhase::Won || world_->Phase() == game::LevelPhase::Lost;
        if (over && Actions().Pressed(restart_, input))
        {
            if (!StartLevel())
            {
                Quit(1);
                return;
            }
            Gpu().Scene()->CutHistory();  // nothing of the old level is blended into the new one
        }
        game::PlayerControls controls = view_.Controls(
            Actions().Axis(left_, right_, input), Actions().Axis(back_, forward_, input),
            Actions().Down(sprint_, input), world_->PlayerPosition(), Gpu().AspectRatio());
        // A click shorter than a tick still fires.
        controls.fire = Actions().Down(fire_, input) || Actions().Pressed(fire_, input) ||
                        Setting("game.auto_fire").AsBool();
        controls.reload = Actions().Pressed(reload_, input);
        controls.use = Actions().Pressed(use_, input);
        controls.select = Actions().Pressed(rifle_, input) ? 1 : Actions().Pressed(repeater_, input) ? 2 : 0;
        if (++polled_ % 30 == 0 && world_->PollScripts() != 0)
        {
            out::Print("game: a script was taken up again\n");
        }
        world_->Tick(controls, tick.dt, tick.nanos, &Jobs());
        const renderer::Camera listener = view_.Camera(world_->PlayerPosition(), Gpu().AspectRatio());
        // From above, the camera is far over the station: it hears from the player's head, turned as the camera is.
        const Vec3 ears = view_.FirstPerson() ? listener.position : world_->PlayerPosition() + Vec3(0.0f, 1.6f, 0.0f);
        show_->SetVolumes(static_cast<f32>(Setting("game.sound_volume").AsFloat()),
                          static_cast<f32>(Setting("game.music_volume").AsFloat()));
        show_->Tick(listener, ears, static_cast<f32>(tick.dt), tick.nanos);
        sound_.Update(os::MonotonicTimeNanos());
        ShowStatus();
    }

    void OnRender(f32 alpha) override
    {
        if (Screenshot())
        {
            alpha = 1.0f;
        }
        const renderer::Camera camera = view_.Camera(world_->PlayerPosition(alpha), Gpu().AspectRatio());
        world_->Sync(alpha, view_.FirstPerson() ? &camera : nullptr);
        ++frames_;
        Draw(world_->Scene(), camera);
    }

    void OnShutdown() override
    {
        show_.Reset();  // before the device and the sound it uses
        sound_.Shutdown();
        if (Window() != nullptr)
        {
            out::Print("game: ran %llu frames in a window\n", static_cast<unsigned long long>(frames_));
        }
    }

    bool OnScreenshot(Span<const byte>, u32, u32) override
    {
        const Vec3 at = world_->PlayerPosition();
        out::Print("game: wrote %s (player at %.2f %.2f %.2f, %s view, %u changes)\n", ScreenshotPath(),
                   static_cast<f64>(at.x), static_cast<f64>(at.y), static_cast<f64>(at.z),
                   kViews[view_.FirstPerson() ? 1 : 0], switches_);
        return true;
    }

private:
    // A fresh world and what shows it: at the start, and again after a level is won or lost.
    bool StartLevel()
    {
        renderer::SceneFrame& frame = *Gpu().Scene();
        show_.Reset();
        world_.Reset();
        world_ = MakeUnique<game::GameWorld>();
        if (!world_->Load(pak_.View(), Gpu().Device(), frame.Materials(), frame.Templates(), &Gpu().Resources()))
        {
            out::PrintError("game: %s\n", world_->Error());
            return false;
        }
        if (scripts_.View().Length() != 0 && !world_->WatchScripts(scripts_.View()))
        {
            out::PrintError("game: the scripts in %s cannot be read\n", scripts_.CStr());
            return false;
        }
        show_ = MakeUnique<game::Presentation>();
        if (!show_->Load(world_.Get(), &sound_.GetMixer(),
                         particles::ParticleConfigFromSettings(Settings().GetRegistry())) ||
            !show_->Draw(Gpu().Device(), &Gpu().Resources(), &frame))
        {
            out::PrintError("game: %s\n", show_->Error());
            return false;
        }
        show_->StartMusic();
        return true;
    }

    void ShowStatus()
    {
        const game::Arsenal& weapons = world_->Weapons();
        const game::Weapon current = weapons.Current();
        const char* reloading = weapons.Reloading() ? " (reloading)" : "";
        Array<char, 96> text;
        if (weapons.Reserve(current) == game::kUnlimited)
        {
            FormatTo(text.Data(), text.Size(), "Health %d   Rifle %u%s", world_->Health(), weapons.Magazine(current),
                     reloading);
        }
        else
        {
            FormatTo(text.Data(), text.Size(), "Health %d   Repeater %u / %u%s", world_->Health(),
                     weapons.Magazine(current), weapons.Reserve(current), reloading);
        }
        Array<char, 160> line;
        const char* goal = "";
        switch (world_->Phase())
        {
        case game::LevelPhase::Explore: goal = "Find the access code (E at its terminal)"; break;
        case game::LevelPhase::Alarm: goal = "Start the reactor (E at the console in the reactor room)"; break;
        case game::LevelPhase::Holdout: goal = "Hold out"; break;
        case game::LevelPhase::Won: goal = "The reactor is running. Enter: play again"; break;
        case game::LevelPhase::Lost: goal = "You are down. Enter: play again"; break;
        }
        if (world_->Phase() == game::LevelPhase::Holdout)
        {
            FormatTo(line.Data(), line.Size(), "%s   %s %d", text.Data(), goal,
                     static_cast<i32>(world_->SecondsLeft()) + 1);
        }
        else
        {
            FormatTo(line.Data(), line.Size(), "%s   %s", text.Data(), goal);
        }
        Gpu().Scene()->SetOverlay(true, StringView("Blackout Station"), StringView(line.Data()));
    }

    settings::Value Setting(const char* key)
    {
        return Settings().Get().Snapshot()->Get(Settings().GetRegistry().Find(StringView(key)));
    }

    void SwitchView()
    {
        const u32 next = view_.FirstPerson() ? 0 : 1;
        const settings::SettingId id = Settings().GetRegistry().Find(StringView("game.view"));
        static_cast<void>(Settings().Get().Set(id, settings::Value::FromEnum(next)));
    }

    // Follows the setting, however it was changed.
    void ApplyView()
    {
        const bool first_person = Setting("game.view").AsEnum() == 1;
        if (first_person == view_.FirstPerson())
        {
            return;
        }
        view_.SetFirstPerson(first_person, world_->PlayerYaw());
        SetMouseLook(first_person);
        Gpu().Scene()->CutHistory();
        ++switches_;
    }

    // In this order: what is shown uses the sound's mixer and the world.
    audio::AudioSystem sound_;
    u32 polled_ = 0;
    UniquePtr<game::GameWorld> world_;
    String<HeapAllocator> scripts_{HeapAllocator::Default()};
    UniquePtr<game::Presentation> show_;
    game::PlayerView view_;
    u32 switch_ = 0;
    u32 fire_ = 0;
    u32 reload_ = 0;
    u32 rifle_ = 0;
    u32 repeater_ = 0;
    u32 use_ = 0;
    u32 restart_ = 0;
    u32 switches_ = 0;
    String<HeapAllocator> pak_{HeapAllocator::Default()};
    u32 forward_ = 0;
    u32 back_ = 0;
    u32 left_ = 0;
    u32 right_ = 0;
    u32 sprint_ = 0;
    u32 quit_ = 0;
    u64 frames_ = 0;
};

}  // namespace

int EngineMain(int argc, char** argv)
{
    Game game;
    return game.Main(argc, argv);
}

ENGINE_WINDOWED_PROGRAM(EngineMain)
