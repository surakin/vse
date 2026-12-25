// The game's sounds and effects: a scripted fight sounds the same twice, what is alive stays within its limits, and
// steps are heard while walking.
#include "audio/audio_settings.h"
#include "audio/device.h"
#include "audio/mixer.h"
#include "game_rig.h"
#include "io/directory.h"
#include "io/file.h"
#include "io/file_system.h"
#include "particles/particle_settings.h"
#include "presentation.h"

#include <catch2/catch_test_macros.hpp>

using namespace vse;

namespace
{

constexpr u64 kShowTickNanos = 16'666'667;
constexpr f32 kShowDt = 1.0f / 60.0f;

void Mix(void* user, f32* out, u32 frames)
{
    static_cast<audio::Mixer*>(user)->Render(out, frames);
}

struct Show : GameRig
{
    audio::Mixer mixer;
    game::Presentation presentation;
    u32 most_sounds = 0;
    u32 most_effects = 0;
    u32 most_voices = 0;
    Vector<f32> mixed;
    bool ears_away = false;

    void Open()
    {
        REQUIRE(Load());
        REQUIRE(mixer.Init(audio::MixerConfigFromSettings(audio::AudioSettings{}, 48000)) == audio::MixerStatus::Ok);
        particles::ParticleConfig config;
        config.simulation = particles::SimulationChoice::Cpu;
        INFO(presentation.Error());
        REQUIRE(presentation.Load(&world, &mixer, config));
        presentation.StartMusic();
    }

    void Run(const game::PlayerControls& controls, u32 count, audio::AudioDevice* audio_device = nullptr)
    {
        for (u32 i = 0; i < count; ++i)
        {
            ++ticks;
            world.Tick(controls, kShowDt, kShowTickNanos, nullptr);
            world.Sync(1.0f);
            const renderer::Camera camera;
            presentation.Tick(camera,
                              ears_away ? Vec3(500.0f, 0.0f, 0.0f) : world.PlayerPosition() + Vec3(0.0f, 1.6f, 0.0f),
                              kShowDt, kShowTickNanos);
            if (audio_device != nullptr)
            {
                REQUIRE(audio_device->Pump(800) == audio::DeviceStatus::Ok);
            }
            else
            {
                mixed.Resize(1600);
                mixer.Render(mixed.Data(), 800);
            }
            most_voices = mixer.VoiceCount() > most_voices ? mixer.VoiceCount() : most_voices;
            most_sounds = presentation.Sounds() > most_sounds ? presentation.Sounds() : most_sounds;
            most_effects = presentation.Effects() > most_effects ? presentation.Effects() : most_effects;
        }
    }
};

game::PlayerControls Shooting(bool fire)
{
    game::PlayerControls controls;
    controls.turning = true;
    controls.yaw = 3.14159265f;
    controls.fire = fire;
    return controls;
}

Vector<u8> Fight(const io::Path& path)
{
    Show show;
    show.Open();
    UniquePtr<audio::AudioDevice> device = audio::CreateWavFileDevice(path);
    device->SetCallbacks(&Mix, nullptr, &show.mixer);
    audio::DeviceConfig config;
    config.sample_rate = 48000;
    REQUIRE(device->Open(config) == audio::DeviceStatus::Ok);
    REQUIRE(device->Start() == audio::DeviceStatus::Ok);
    show.world.PlacePlayer(Vec3(-6.0f, 0.0f, 6.0f));
    show.Run(Shooting(true), 90, device.Get());
    game::PlayerControls walk = Shooting(false);
    walk.move_x = 1.0f;
    show.Run(walk, 90, device.Get());
    REQUIRE(device->Close() == audio::DeviceStatus::Ok);
    Vector<u8> bytes;
    io::FilePtr file;
    REQUIRE(io::File::Open(path, io::OpenMode::Read, 0, &file).Ok());
    REQUIRE(io::ReadAll(*file, &bytes).Ok());
    return bytes;
}

}  // namespace

TEST_CASE("Game: a scripted fight sounds the same twice", "[game][show]")
{
    io::Path temporary;
    io::Path dir;
    REQUIRE(io::TempDirectory(&temporary).Ok());
    REQUIRE(io::CreateTempDirectory(temporary, "re_game_show", &dir).Ok());
    const Vector<u8> one = Fight(dir.Join(StringView("one.wav")));
    const Vector<u8> other = Fight(dir.Join(StringView("other.wav")));
    static_cast<void>(io::RemoveAll(dir));
    REQUIRE(one.Size() > 500'000);  // three seconds of stereo
    REQUIRE(one.Size() == other.Size());
    usize different = 0;
    usize heard = 0;
    for (usize i = 44; i < one.Size(); ++i)
    {
        different += one[i] != other[i] ? 1 : 0;
        heard += one[i] != 0 ? 1 : 0;
    }
    CHECK(different == 0);
    CHECK(heard > one.Size() / 4);
}

TEST_CASE("Game: the sounds and effects alive stay within their limits and end", "[game][show]")
{
    Show show;
    show.Open();
    show.world.PlacePlayer(Vec3(-6.0f, 0.0f, 6.0f));
    show.world.GiveRepeater(120);
    show.Run(Shooting(true), 900);
    CHECK(show.most_sounds > 0);
    CHECK(show.most_sounds <= game::kMostSounds);
    CHECK(show.most_effects > 0);
    CHECK(show.most_effects <= game::kMostEffects);
    CHECK(show.most_voices > 1);
    CHECK(show.most_voices <= game::kMostSounds + 1);  // and the music
    CHECK(show.presentation.Particles() < 2000);
    // Nobody is left to open a door or make another sound.
    for (u32 i = 0; i < show.world.Enemies(); ++i)
    {
        show.world.DamageEnemy(i, 1000);
    }
    show.Run(Shooting(false), 300);
    CHECK(show.presentation.Sounds() == 0);
    CHECK(show.presentation.Effects() == 0);
    CHECK(show.presentation.Particles() == 0);
}

TEST_CASE("Game: a level played again takes the same mixer", "[game][show]")
{
    audio::Mixer mixer;
    REQUIRE(mixer.Init(audio::MixerConfigFromSettings(audio::AudioSettings{}, 48000)) == audio::MixerStatus::Ok);
    particles::ParticleConfig config;
    config.simulation = particles::SimulationChoice::Cpu;
    Vector<f32> mixed;
    mixed.Resize(1600);
    for (u32 level = 0; level < 3; ++level)
    {
        GameRig game;
        REQUIRE(game.Load());
        game::Presentation presentation;
        INFO(level << " " << presentation.Error());
        REQUIRE(presentation.Load(&game.world, &mixer, config));
        presentation.StartMusic();
        mixer.Render(mixed.Data(), 800);
        CHECK(mixer.VoiceCount() <= 2);  // the music of this level, and the last one's fading out
    }
}

TEST_CASE("Game: steps are cues while walking and not while standing", "[game][show]")
{
    GameRig game;
    REQUIRE(game.Load());
    const auto steps = [&](f32 move, bool sprint)
    {
        game::PlayerControls controls;
        controls.move_z = move;
        controls.sprint = sprint;
        Vector<game::Cue> cues;
        for (u32 i = 0; i < 120; ++i)
        {
            ++game.ticks;
            game.world.Tick(controls, kShowDt, kShowTickNanos, nullptr);
        }
        game.world.TakeCues(&cues);
        u32 count = 0;
        for (const game::Cue& cue : cues)
        {
            count += cue.kind == game::Cue::Kind::Footstep ? 1 : 0;
        }
        return count;
    };
    CHECK(steps(0.0f, false) == 0);
    const u32 walked = steps(-1.0f, false);
    CHECK(walked >= 3);
    CHECK(walked <= 6);
}

TEST_CASE("Game: a sound in the open is not muffled by the player's own body", "[game][show]")
{
    Show show;
    show.Open();
    // The rifle into the drone from across the hub: nothing stands between.
    show.world.PlacePlayer(Vec3(-6.0f, 0.0f, 6.0f));
    show.Run(Shooting(true), 1);
    f32 most = 0.0f;
    for (u32 i = 0; i < 20; ++i)
    {
        show.Run(Shooting(false), 1);
        const f32 now = show.presentation.MostOcclusion(false);
        most = now > most ? now : most;
    }
    CHECK(most == 0.0f);
}

TEST_CASE("Game: a sound out of earshot is dropped, not kept to be played later", "[game][show]")
{
    Show show;
    show.Open();
    show.ears_away = true;
    // No one to shoot back: being hit is heard wherever the ears are.
    for (u32 i = 0; i < show.world.Enemies(); ++i)
    {
        show.world.DamageEnemy(i, 1000);
    }
    show.world.PlacePlayer(Vec3(-6.0f, 0.0f, 6.0f));
    show.Run(Shooting(true), 1);
    CHECK(show.presentation.Sounds() > 0);
    show.Run(Shooting(false), 90);  // the player's own shot has ended by now
    CHECK(show.presentation.Sounds() == 0);
}

TEST_CASE("Game: the effects and their textures stay loaded between shots", "[game][show]")
{
    Show show;
    show.Open();
    asset::ResourceId muzzle;
    REQUIRE(show.world.Find("/effects/muzzle_flash", &muzzle));
    CHECK(show.world.Assets().IsLoaded(muzzle));
    show.Run(Shooting(true), 1);
    show.Run(Shooting(false), 60);
    CHECK(show.world.Assets().IsLoaded(muzzle));
}

TEST_CASE("Game: a level taken up after the alarm starts with the alarm's music", "[game][show]")
{
    GameRig game;
    REQUIRE(game.Load());
    game::Presentation calm;
    REQUIRE(calm.Load(&game.world, nullptr, particles::ParticleConfig()));
    calm.StartMusic();
    CHECK_FALSE(calm.Alarmed());
    // As a loaded game finds it: the alarm is on and its cue long gone.
    game.world.PlacePlayer(Vec3(-35.0f, 0.0f, 0.0f));
    game::PlayerControls controls;
    for (u32 i = 0; i < 8; ++i)
    {
        controls.use = i == 1;
        game.world.Tick(controls, kShowDt, kShowTickNanos, nullptr);
    }
    REQUIRE(game.world.Phase() == game::LevelPhase::Alarm);
    game::Presentation after;
    REQUIRE(after.Load(&game.world, nullptr, particles::ParticleConfig()));
    after.StartMusic();
    CHECK(after.Alarmed());
}
