// The game: the station, with the player walking in it, seen from above or from the player's eyes. WASD or the arrows
// move, Shift sprints, the pointer aims (from above) or looks (first person), the left button fires, R reloads, 1 and
// 2 choose the weapon, V changes view, E uses, F5 saves, F9 loads, F11 is fullscreen, Escape pauses.

#include "app/application.h"
#include "audio/audio_settings.h"
#include "audio/audio_system.h"
#include "data_files.h"
#include "containers/array.h"
#include "cstr/format.h"
#include "app_ui/ui_layer.h"
#include "game_ui.h"
#include "game_world.h"
#include "renderer/shared_settings.h"
#include "renderer/ui_renderer.h"
#include "log/log.h"
#include "log/output.h"
#include "os/os.h"
#include "particles/particle_settings.h"
#include "platform/entry_point.h"
#include "io/file_system.h"
#include "io/path.h"
#include "presentation.h"
#include "renderer/scene_frame.h"
#include "save_file.h"
#include "view.h"

using namespace vse;

namespace
{

constexpr const char* kViews[] = {"top_down", "first_person"};

const char kUsage[] =
    "usage: game [--view top_down|first_person] [--pak FILE] [--frames N] [--screenshot out.ppm] [--backend wayland|x11|win32|cocoa]\n"
    "  --pak FILE      the game's assets (default: game.pak beside the program, else the build's)\n"
    "  --frames N      stop after N frames\n"
    "  --screenshot P  draw offscreen, no window, and write the last frame to P (a binary PPM)\n"
    "Keys: W/A/S/D or the arrows move, Shift sprints, the pointer aims or looks, the left button fires,\n"
    "      R reloads, 1 and 2 choose the weapon, V changes view, E uses, F5 saves, F9 loads, F11 is fullscreen, Escape pauses.\n";

// The files beside the program in a package, else the build's: looked up once.
const game::DataFiles& Files()
{
    static const game::DataFiles files = []
    {
        io::Path folder;
        return game::FindDataFiles(io::ExecutableDirectory(&folder).Ok() ? folder : io::Path());
    }();
    return files;
}

void RegisterGameSettings(settings::Registry* registry, void*)
{
    settings::SettingDesc pak = settings::MakeText("game.pak", Files().pak.CStr());
    pak.env = "ENGINE_GAME_PAK";
    pak.flag = "pak";
    pak.label = "Game assets";
    pak.description = "the pak the game loads its assets from";
    pak.group = "game";
    pak.flags = settings::kAdvanced | settings::kRestartRequired;  // read once, at start
    registry->Register(pak);

    settings::SettingDesc scripts = settings::MakeText("game.scripts", "");
    scripts.env = "ENGINE_GAME_SCRIPTS";
    scripts.flag = "scripts";
    scripts.label = "Script sources";
    scripts.description = "a folder of the game's Lua sources, taken up again when they change (none when empty)";
    scripts.group = "game";
    scripts.flags = settings::kAdvanced | settings::kRestartRequired;
    registry->Register(scripts);

    settings::SettingDesc save = settings::MakeText("game.save", "");
    save.env = "ENGINE_GAME_SAVE";
    save.flag = "save";
    save.label = "Saved game";
    save.description = "the file of the saved game (in the user's state folder when empty)";
    save.group = "game";
    save.flags = settings::kAdvanced | settings::kRestartRequired;
    registry->Register(save);

    settings::SettingDesc view = settings::MakeEnum("game.view", kViews, 2, 0);
    view.env = "ENGINE_GAME_VIEW";
    view.flag = "view";
    view.label = "View";
    view.description = "where the game is seen from; V changes it while playing";
    view.group = "game";
    registry->Register(view);

    settings::SettingDesc look = settings::MakeFloat("game.mouse_sensitivity", 1.0, 0.1, 5.0);
    look.env = "ENGINE_GAME_MOUSE_SENSITIVITY";
    look.flag = "mouse-sensitivity";
    look.label = "Mouse sensitivity";
    look.description = "how far the first-person view turns for a movement of the mouse";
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
    mute.flags = settings::kRestartRequired;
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

    settings::SettingDesc skip = settings::MakeBool("game.skip_title", false);
    skip.env = "ENGINE_GAME_SKIP_TITLE";
    skip.flag = "skip-title";
    skip.label = "Start in the level";
    skip.description = "starts playing without the title menu";
    skip.group = "game";
    skip.flags = settings::kAdvanced;
    registry->Register(skip);
    settings::SettingDesc disrupt = settings::MakeInt("game.disrupt_every", 0, 0, 100000);
    disrupt.env = "ENGINE_GAME_DISRUPT_EVERY";
    disrupt.flag = "disrupt-every";
    disrupt.label = "Disrupt every";
    disrupt.description = "every so many frames, in turn: fullscreen, a device reset, a window again, a lost focus "
                          "(0: never); for the tests";
    disrupt.group = "game";
    disrupt.flags = settings::kAdvanced;
    registry->Register(disrupt);

    settings::SettingDesc crowd = settings::MakeInt("game.crowd", 0, 0, 2000);
    crowd.env = "ENGINE_GAME_CROWD";
    crowd.flag = "crowd";
    crowd.label = "Crowd";
    crowd.description = "for measuring: so many more enemies, a player who cannot be hurt, and the time a frame took "
                        "printed at the end";
    crowd.group = "game";
    crowd.flags = settings::kAdvanced | settings::kRestartRequired;
    registry->Register(crowd);

    settings::SettingDesc threads = settings::MakeInt("game.threads", 0, 0, 256);
    threads.env = "ENGINE_GAME_THREADS";
    threads.flag = "threads";
    threads.label = "Threads";
    threads.description = "how many threads the game's jobs run on (0: one for each of the processor's)";
    threads.group = "game";
    threads.flags = settings::kAdvanced | settings::kRestartRequired;
    registry->Register(threads);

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
    jobs::Scheduler::Config OnSchedulerConfig() override
    {
        jobs::Scheduler::Config config;
        const i64 threads = Setting("game.threads").AsInt();
        if (threads > 0)
        {
            config.participants = static_cast<usize>(threads);
        }
        return config;
    }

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
        forward_ = actions.Add("input.forward", "w,up", "Move forward");
        back_ = actions.Add("input.back", "s,down", "Move back");
        left_ = actions.Add("input.left", "a,left", "Move left");
        right_ = actions.Add("input.right", "d,right", "Move right");
        sprint_ = actions.Add("input.sprint", "leftshift,rightshift", "Sprint");
        quit_ = actions.Add("input.pause", "escape", "Pause");
        switch_ = actions.Add("input.switch_view", "v", "Change view");
        fire_ = actions.Add("input.fire", "mouse_left", "Fire");
        reload_ = actions.Add("input.reload", "r", "Reload");
        rifle_ = actions.Add("input.weapon_1", "1", "Rifle");
        repeater_ = actions.Add("input.weapon_2", "2", "Repeater");
        use_ = actions.Add("input.use", "e", "Use");
        save_ = actions.Add("input.save", "f5", "Save");
        load_ = actions.Add("input.load", "f9", "Load");
        fullscreen_ = actions.Add("input.fullscreen", "f11", "Fullscreen");
    }

    void OnSceneSetup(renderer::SceneFrameSetup& setup) override
    {
        setup.max_objects = 4096;
        setup.max_lights = 64;
        setup.font_path = Files().text_font.CStr();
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
        app::UiLayerDesc ui;
        ui.font_file = Files().ui_font.View();
        if (!ui_.Start(*this, ui) || !StartLevel())
        {
            return false;
        }
        renderer::Renderer* renderer = frame.GetRenderer();
        Settings().Get().SetCapabilityCheck(&renderer::RendererCapability, renderer);
        screens_ = MakeUnique<game::GameUi>(ui_.Surface(), ui_.Root(), &Settings().Get(), &renderer::ApplySharedChange,
                                            renderer);
        save_path_ = SavePath(Setting("game.save").AsText());
        screens_->SetHasSave(HasSave());
        if (!Setting("game.skip_title").AsBool())
        {
            screens_->Show(game::Screen::Title);
        }
        ApplyView();
        switches_ = 0;  // the view it starts in is no change
        return true;
    }

    // What is played is not left running behind another window.
    void OnEvent(const os::InputEvent& event) override
    {
        // A run that plays by itself is not paused by whatever else happens on the desktop.
        if (event.type == os::InputEventType::FocusLost && !Unattended())
        {
            PauseForFocus();
        }
    }

    void OnInput(const app::Input& input) override
    {
        screens_->Update();
        switch (screens_->TakeCommand())
        {
        case game::UiCommand::Quit: Quit(0); return;
        case game::UiCommand::Restart:
            if (!StartLevel())
            {
                Quit(1);
                return;
            }
            Reaim();
            Gpu().Scene()->CutHistory();  // nothing of the old level is blended into the new one
            break;
        case game::UiCommand::Save: SaveGame(); break;
        case game::UiCommand::Load:
            if (!LoadGame())
            {
                Quit(1);
                return;
            }
            break;
        case game::UiCommand::Play:
        case game::UiCommand::None: break;
        }
        const bool playing = !screens_->Blocking();
        if (playing && Actions().Pressed(quit_, input))
        {
            screens_->Show(game::Screen::Paused);
        }
        else if (playing && Actions().Pressed(switch_, input))
        {
            SwitchView();
        }
        else if (playing && Actions().Pressed(fullscreen_, input))
        {
            ToggleFullscreen();
            screens_->Save();  // kept, as a choice made on the settings screen is
        }
        else if (playing && Actions().Pressed(save_, input))
        {
            SaveGame();
        }
        else if (playing && Actions().Pressed(load_, input) && !LoadGame())
        {
            Quit(1);
            return;
        }
        ReportSave();
        ApplyView();
        const f64 sensitivity = Setting("game.mouse_sensitivity").AsFloat();
        view_.Look(input.edges.MotionX(), input.edges.MotionY(), static_cast<f32>(sensitivity) * kRadiansPerPixel);
        if (Window() != nullptr && Window()->Width() != 0 && Window()->Height() != 0)
        {
            const f32 x = static_cast<f32>(input.state.mouse_x / Window()->Width());
            const f32 y = static_cast<f32>(input.state.mouse_y / Window()->Height());
            view_.Pointer(input.state.pointer_inside, x, y);
            pointer_ = ui::Point{x * ui_.Surface().Width(), y * ui_.Surface().Height()};
            pointer_inside_ = input.state.pointer_inside;
        }
        ShowHud();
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
        show_->SetVolumes(static_cast<f32>(Setting("game.sound_volume").AsFloat()),
                          static_cast<f32>(Setting("game.music_volume").AsFloat()));
        sound_.Update(os::MonotonicTimeNanos());
        if (Frozen())
        {
            return;
        }
        const i64 every = Setting("game.switch_every").AsInt();
        if (every > 0 && tick.index > 0 && tick.index % static_cast<u64>(every) == 0)
        {
            SwitchView();
            ApplyView();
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
        const u64 before = os::MonotonicTimeNanos();
        world_->Tick(controls, tick.dt, tick.nanos, &Jobs());
        ticking_.Add(os::MonotonicTimeNanos() - before);
        const renderer::Camera listener = view_.Camera(world_->PlayerPosition(), Gpu().AspectRatio());
        // From above, the camera is far over the station: it hears from the player's head, turned as the camera is.
        const Vec3 ears = view_.FirstPerson() ? listener.position : world_->PlayerPosition() + Vec3(0.0f, 1.6f, 0.0f);
        show_->Tick(listener, ears, static_cast<f32>(tick.dt), tick.nanos);
        // The end is seen for a moment before its screen covers it.
        const bool over = world_->Phase() == game::LevelPhase::Won || world_->Phase() == game::LevelPhase::Lost;
        over_ticks_ = over ? over_ticks_ + 1 : 0;
        if (over_ticks_ == kEndDelayTicks && !screens_->Blocking())
        {
            screens_->Show(world_->Phase() == game::LevelPhase::Won ? game::Screen::Won : game::Screen::Lost);
        }
    }

    void OnRender(f32 alpha) override
    {
        if (Screenshot() || Frozen())
        {
            alpha = 1.0f;
        }
        const renderer::Camera camera = view_.Camera(world_->PlayerPosition(alpha), Gpu().AspectRatio());
        const u64 before = os::MonotonicTimeNanos();
        world_->Sync(alpha, view_.FirstPerson() ? &camera : nullptr);
        // A redraw from the system's loop (a window being resized) is no frame of the run.
        const bool counted = !RedrawingInModalLoop();
        frames_ += counted ? 1 : 0;
        // By frames, which a run is counted in: ticks follow the clock, and a fast display draws more frames a tick.
        const i64 disrupt = Setting("game.disrupt_every").AsInt();
        if (counted && disrupt > 0 && frames_ % static_cast<u64>(disrupt) == 0)
        {
            Disrupt();
        }
        const u64 synced = os::MonotonicTimeNanos();
        Draw(world_->Scene(), camera);
        syncing_.Add(synced - before);
        drawing_.Add(os::MonotonicTimeNanos() - synced);
        if (crowd_ != 0)
        {
            f64 gpu = 0.0;  // of the last frame whose times are in
            for (const renderer::PassTiming& pass : Gpu().Scene()->GetRenderer()->PassTimings())
            {
                gpu += pass.milliseconds;
            }
            graphics_.Add(static_cast<u64>(gpu * 1.0e6));
        }
    }

    void OnShutdown() override
    {
        // Closed from the settings screen: what was changed there is kept, as by its Back button.
        if (screens_.Get() != nullptr && screens_->Current() == game::Screen::Settings)
        {
            screens_->Save();
        }
        writer_.Wait();    // a save under way is finished
        screens_.Reset();  // before the layer whose widgets they are
        ui_.Stop();
        show_.Reset();  // before the device and the sound it uses
        sound_.Shutdown();
        if (crowd_ != 0)
        {
            out::Print("game: %u enemies on %u threads; ms mean/worst: tick %.2f/%.2f, sync %.2f/%.2f, "
                       "draw %.2f/%.2f, gpu %.2f/%.2f\n",
                       enemies_, static_cast<u32>(Jobs().ParticipantCount()), ticking_.Mean(), ticking_.Worst(),
                       syncing_.Mean(), syncing_.Worst(), drawing_.Mean(), drawing_.Worst(), graphics_.Mean(),
                       graphics_.Worst());
        }
        if (Window() != nullptr)
        {
            out::Print("game: ran %llu frames in a window%s\n", static_cast<unsigned long long>(frames_),
                       Window()->IsFullscreen() ? ", fullscreen" : "");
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
    // What a part of a frame took, but for the first ones, in which everything is made.
    struct Timing
    {
        static constexpr u32 kSkipped = 60;
        u32 count = 0;
        u64 total = 0;
        u64 worst = 0;
        void Add(u64 nanos)
        {
            if (++count > kSkipped)
            {
                total += nanos;
                worst = nanos > worst ? nanos : worst;
            }
        }
        f64 Mean() const { return count > kSkipped ? static_cast<f64>(total) / (count - kSkipped) / 1.0e6 : 0.0; }
        f64 Worst() const { return static_cast<f64>(worst) / 1.0e6; }
    };
    static constexpr u32 kEndDelayTicks = 90;
    static constexpr f32 kRadiansPerPixel = 0.0025f;  // of the mouse, at a sensitivity of 1

    // Whether a menu holds the game still.
    bool Frozen() const
    {
        const game::Screen screen = screens_->Current();
        return screen == game::Screen::Title || screen == game::Screen::Paused || screen == game::Screen::Settings;
    }

    // The HUD's pictures, from the world's pak: they go and come with the world.
    bool LoadImages()
    {
        constexpr struct
        {
            ui::ImageId id;
            const char* name;
        } kImages[] = {{game::kImageHealth, "/textures/plus"},
                       {game::kImageCrosshair, "/textures/crosshair"},
                       {game::kImageReticle, "/textures/target"}};
        for (const auto& wanted : kImages)
        {
            asset::ResourceId id;
            const usize slot = wanted.id - 1;
            if (!world_->Find(wanted.name, &id) ||
                !world_->Assets().Load<asset::GpuTextureAsset>(id, &textures_[slot]).Ok())
            {
                out::PrintError("game: %s could not be loaded\n", wanted.name);
                return false;
            }
            images_[slot] = MakeUnique<renderer::GpuTextureImage>(textures_[slot].Get()->texture.Get());
            ui_.SetImage(wanted.id, images_[slot].Get());
        }
        return true;
    }

    void DropImages()
    {
        for (usize i = 0; i < 3; ++i)
        {
            ui_.SetImage(static_cast<ui::ImageId>(i + 1), nullptr);
            images_[i].Reset();
            textures_[i] = {};
        }
    }

    static constexpr u64 kNoticeNanos = 3'000'000'000ull;

    // The setting's file, or the one in the user's state folder; empty when there is none to be had.
    static String<HeapAllocator> SavePath(StringView set)
    {
        io::Path folder;
        if (set.Length() == 0 && io::UserStateDirectory(StringView("game"), &folder).Ok())
        {
            return String<HeapAllocator>(HeapAllocator::Default(), folder.Join(StringView("save.db")).View());
        }
        return String<HeapAllocator>(HeapAllocator::Default(), set);
    }

    bool HasSave() const
    {
        io::Path file;
        return io::Path::Parse(save_path_.View(), io::NativePathStyle(), &file) && io::Exists(file);
    }

    void Notice(const char* text)
    {
        screens_->SetNotice(StringView(text));
        notice_until_ = os::MonotonicTimeNanos() + kNoticeNanos;
    }

    // The state is taken now, between ticks; the file is written by a job.
    void SaveGame()
    {
        if (writer_.Busy())
        {
            return;
        }
        ReportSave();  // of one just written, before its task is replaced
        bytes::ByteWriter state;
        if (!world_->Save(&state))
        {
            Notice("Cannot save now");
            return;
        }
        Vector<byte> data;
        data.Append(state.Bytes().Data(), state.Bytes().Size());
        static_cast<void>(writer_.Start(Jobs(), save_path_.View(), Move(data)));
    }

    void ReportSave()
    {
        bool written = false;
        if (writer_.Poll(&written))
        {
            Notice(written ? "Game saved" : "Could not save");
            screens_->SetHasSave(HasSave());
        }
        if (notice_until_ != 0 && os::MonotonicTimeNanos() > notice_until_)
        {
            screens_->SetNotice(StringView());
            notice_until_ = 0;
        }
    }

    // Takes the saved game up in place of the level as it is, which stays when there is nothing to take. False only
    // when the level itself cannot be made.
    bool LoadGame()
    {
        writer_.Wait();
        ReportSave();
        if (!HasSave())
        {
            Notice("No saved game");
            return true;
        }
        Vector<byte> data;
        if (!game::ReadSaveFile(save_path_.View(), &data))
        {
            Notice("Save is damaged or old");
            return true;
        }
        UniquePtr<game::GameWorld> world = MakeWorld();
        if (world.Get() == nullptr)
        {
            return false;
        }
        if (!world->Restore(ByteSpan(data.Data(), data.Size())))
        {
            Notice("Save is damaged or old");
            return true;
        }
        if (!Begin(Move(world)))
        {
            return false;
        }
        // The eyes look where the loaded player does.
        Reaim();
        Gpu().Scene()->CutHistory();
        screens_->Show(game::Screen::Playing);
        Notice("Game loaded");
        return true;
    }

    UniquePtr<game::GameWorld> MakeWorld()
    {
        renderer::SceneFrame& frame = *Gpu().Scene();
        UniquePtr<game::GameWorld> world = MakeUnique<game::GameWorld>();
        if (!world->Load(pak_.View(), Gpu().Device(), frame.Materials(), frame.Templates(), &Gpu().Resources()))
        {
            out::PrintError("game: %s\n", world->Error());
            world.Reset();
        }
        return world;
    }

    // The view looks the way the player of a new or loaded level faces.
    void Reaim()
    {
        const bool first_person = view_.FirstPerson();
        view_.SetFirstPerson(!first_person, world_->PlayerYaw());
        view_.SetFirstPerson(first_person, world_->PlayerYaw());
    }

    // A fresh world and what shows it: at the start, and again after a level is won or lost.
    bool StartLevel()
    {
        UniquePtr<game::GameWorld> world = MakeWorld();
        return world.Get() != nullptr && Begin(Move(world));
    }

    bool Begin(UniquePtr<game::GameWorld> world)
    {
        renderer::SceneFrame& frame = *Gpu().Scene();
        over_ticks_ = 0;
        show_.Reset();
        DropImages();
        world_ = Move(world);
        crowd_ = static_cast<u32>(Setting("game.crowd").AsInt());
        if (crowd_ != 0)
        {
            static_cast<void>(world_->AddCrowd(crowd_));
            renderer::Renderer* renderer = frame.GetRenderer();
            renderer::RenderSettings timed = renderer->Settings();
            static_cast<void>(timed.SetBool(renderer::settings::kGpuTimings, true));
            static_cast<void>(renderer->ApplySettings(timed));
        }
        enemies_ = world_->Enemies();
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
        return LoadImages();
    }

    void ShowHud()
    {
        const game::Arsenal& weapons = world_->Weapons();
        const game::Weapon current = weapons.Current();
        const char* reloading = weapons.Reloading() ? " (reloading)" : "";
        Array<char, 64> weapon;
        if (weapons.Reserve(current) == game::kUnlimited)
        {
            FormatTo(weapon.Data(), weapon.Size(), "Rifle  %u%s", weapons.Magazine(current), reloading);
        }
        else
        {
            FormatTo(weapon.Data(), weapon.Size(), "Repeater  %u / %u%s", weapons.Magazine(current),
                     weapons.Reserve(current), reloading);
        }
        Array<char, 96> goal;
        switch (world_->Phase())
        {
        case game::LevelPhase::Explore: FormatTo(goal.Data(), goal.Size(), "Find the access code"); break;
        case game::LevelPhase::Alarm: FormatTo(goal.Data(), goal.Size(), "Start the reactor"); break;
        case game::LevelPhase::Holdout:
            FormatTo(goal.Data(), goal.Size(), "Hold out  %d", static_cast<i32>(world_->SecondsLeft()) + 1);
            break;
        case game::LevelPhase::Won:
        case game::LevelPhase::Lost: goal[0] = '\0'; break;
        }
        game::HudState hud;
        hud.health = world_->Health();
        hud.weapon = StringView(weapon.Data());
        hud.objective = StringView(goal.Data());
        hud.prompt = world_->UsePrompt();
        hud.first_person = view_.FirstPerson();
        hud.pointer_inside = pointer_inside_;
        hud.pointer = pointer_;
        screens_->SetHud(hud);
    }

    settings::Value Setting(const char* key)
    {
        return Settings().Get().Snapshot()->Get(Settings().GetRegistry().Find(StringView(key)));
    }

    // As the settings screen changes it, so that the two agree.
    void ToggleFullscreen()
    {
        const settings::SettingId id = Settings().GetRegistry().Find(StringView("renderer.fullscreen"));
        renderer::Renderer* renderer = Gpu().Scene()->GetRenderer();
        renderer::RenderSettings wanted = renderer->Settings();
        const bool on = !wanted.GetBool(renderer::settings::kFullscreen);
        static_cast<void>(wanted.SetBool(renderer::settings::kFullscreen, on));
        if (!renderer->ApplySettings(wanted).ok)
        {
            Notice("Fullscreen is not to be had here");
            return;
        }
        static_cast<void>(Settings().Get().Set(id, settings::Value::FromBool(on)));
    }

    // The next of what can happen to a window and its device while playing. Of a lost focus, the pause it brings is
    // made and left at once, so that the run goes on.
    void Disrupt()
    {
        if (Window() == nullptr)
        {
            return;
        }
        switch (disruptions_++ % 4)
        {
        case 0:
        case 2: ToggleFullscreen(); break;
        case 1:
        {
            const renderer::ApplyResult result = Gpu().Scene()->GetRenderer()->ForceDeviceReset();
            resets_ += result.ok ? 1 : 0;
            break;
        }
        case 3:
        {
            PauseForFocus();
            if (screens_->Current() == game::Screen::Paused)
            {
                ++paused_by_focus_;
                screens_->Show(game::Screen::Playing);
            }
            break;
        }
        }
        out::Print("game: disruption %u, window %u x %u, %u resets, %u pauses\n", disruptions_, Window()->Width(),
                   Window()->Height(), resets_, paused_by_focus_);
    }

    void SwitchView()
    {
        const u32 next = view_.FirstPerson() ? 0 : 1;
        const settings::SettingId id = Settings().GetRegistry().Find(StringView("game.view"));
        static_cast<void>(Settings().Get().Set(id, settings::Value::FromEnum(next)));
    }

    bool Unattended()
    {
        return Setting("game.auto_fire").AsBool() || Setting("game.switch_every").AsInt() > 0 ||
               Setting("game.disrupt_every").AsInt() > 0 || crowd_ != 0;
    }

    void PauseForFocus()
    {
        if (screens_.Get() != nullptr && !screens_->Blocking())
        {
            screens_->Show(game::Screen::Paused);
        }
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
        SetMouseLook(first_person);  // a menu has the pointer back while it is up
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
    asset::Handle<asset::GpuTextureAsset> textures_[3];
    UniquePtr<renderer::GpuTextureImage> images_[3];
    app::UiLayer ui_;
    UniquePtr<game::GameUi> screens_;
    ui::Point pointer_;
    bool pointer_inside_ = false;
    u32 over_ticks_ = 0;
    u32 switch_ = 0;
    u32 fire_ = 0;
    u32 reload_ = 0;
    u32 rifle_ = 0;
    u32 repeater_ = 0;
    u32 use_ = 0;
    u32 save_ = 0;
    u32 load_ = 0;
    u32 switches_ = 0;
    u32 fullscreen_ = 0;
    u32 crowd_ = 0;
    u32 enemies_ = 0;
    Timing ticking_;
    Timing syncing_;
    Timing drawing_;
    Timing graphics_;
    u32 disruptions_ = 0;
    u32 resets_ = 0;
    u32 paused_by_focus_ = 0;
    u64 notice_until_ = 0;
    String<HeapAllocator> save_path_{HeapAllocator::Default()};
    game::SaveWriter writer_;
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
