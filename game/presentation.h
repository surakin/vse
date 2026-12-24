#pragma once
//! What the game's cues are heard and seen as: positional sound and music on the mixer, and particle effects. It reads
//! the world and changes nothing in it.

#include "asset/gpu_loaders.h"
#include "audio/clip.h"
#include "audio/mixer.h"
#include "audio/spatial_audio.h"
#include "audio_physics/physics_occlusion.h"
#include "containers/array.h"
#include "containers/deque.h"
#include "containers/unique_ptr.h"
#include "containers/vector.h"
#include "ecs/world.h"
#include "game_world.h"
#include "particles/particle_loader.h"
#include "particles/particle_system.h"
#include "particles/particle_world.h"
#include "particles_render/gpu_world_backend.h"
#include "particles_render/particle_pass.h"
#include "renderer/camera.h"
#include "renderer/scene_frame.h"
#include "types.h"

namespace game
{

using namespace vse;

/// The most sounds and effects alive at once; the oldest goes when one more is wanted.
inline constexpr u32 kMostSounds = 48;
inline constexpr u32 kMostEffects = 64;

class Presentation
{
public:
    Presentation() = default;
    Presentation(const Presentation&) = delete;
    Presentation& operator=(const Presentation&) = delete;
    ~Presentation();

    /// Loads the sounds and effects of `world`'s pak. `mixer` may be null for silence; both must outlive this.
    ///
    /// - Returns: false when something could not be loaded; `Error()` says what.
    bool Load(GameWorld* world, audio::Mixer* mixer, const particles::ParticleConfig& particles);
    /// Draws the particles from now on, on `frame`'s device, simulating them there when it can. Without this they are
    /// only simulated.
    bool Draw(rhi::Device* device, renderer::DeviceResources* resources, renderer::SceneFrame* frame);
    void Rebind(rhi::Device* device) { device_ = device; }
    /// Starts the music, once.
    void StartMusic();
    void SetVolumes(f32 sound, f32 music);
    // Whether the music is, or will be, the alarm's.
    bool Alarmed() const { return alarmed_; }

    /// One tick after the world's: takes its cues and moves the sounds and particles on. `listener` is the camera of
    /// the view shown, and `ears` where it hears from.
    void Tick(const renderer::Camera& listener, const Vec3& ears, f32 seconds, u64 nanos);

    u32 Sounds() const { return static_cast<u32>(sounds_.Size()); }
    u32 Effects() const { return static_cast<u32>(effects_.Size()); }
    u64 Particles() const { return particles_->LiveParticles(); }
    Vec3 Ears() const { return ears_; }
    /// The most any live sound is muffled, 0 to 1. The calls of enemies, who may be behind walls, can be left out.
    f32 MostOcclusion(bool alerts = true) const;
    const char* Error() const { return error_; }

private:
    enum class Sound : u8
    {
        Rifle,
        Repeater,
        WallHit,
        BodyHit,
        Death,
        Alert,
        DoorOpen,
        DoorClose,
        Alarm,
        Reactor,
        Footstep,
        Pickup,
        Count,
    };
    enum class Effect : u8
    {
        Muzzle,
        Impact,
        Sparks,
        Hit,
        Smoke,
        Count,
    };
    struct Live
    {
        ecs::Entity entity;
        f32 left = 0.0f;     // seconds
        bool heard = false;  // had its first update
        Sound sound = Sound::Count;
    };

    bool Fail(const char* what);
    void Play(Sound sound, const Vec3& at, bool own, f32 gain);
    void Show(Effect effect, const Vec3& at, f32 seconds, f32 scale = 1.0f);
    static void DrawParticles(const renderer::FrameContext& context, void* user,
                              const renderer::GBufferTargets& targets, renderer::GraphResource accum);
    static void Assets(void* user, const particles::EmitterEntry& entry, renderer::GpuTexturePtr* texture,
                       renderer::GpuMeshPtr* mesh);

    const char* error_ = "";
    GameWorld* world_ = nullptr;
    audio::Mixer* mixer_ = nullptr;
    rhi::Device* device_ = nullptr;
    ecs::World entities_;  // of the sounds, the listener and the effects: apart from the simulation's
    UniquePtr<particles_render::GpuWorldBackend> backend_;
    UniquePtr<particles::ParticleWorld> particles_;
    UniquePtr<particles::ParticleSystem> system_;
    particles_render::ParticlePass pass_;
    Vector<particles_render::ParticleDraw> draws_;
    audio::SpatialAudio spatial_;
    UniquePtr<audio_physics::PhysicsOcclusion> occlusion_;
    Array<audio::AudioClipPtr, static_cast<usize>(Sound::Count)> clips_;
    audio::AudioClipPtr music_;
    audio::AudioClipPtr alarm_music_;
    bool alarmed_ = false;
    Array<u64, static_cast<usize>(Effect::Count)> effect_ids_ = {};
    Array<asset::Handle<particles::ParticleBlobView>, static_cast<usize>(Effect::Count)> effect_assets_;
    Vector<asset::Handle<asset::GpuTextureAsset>> textures_;
    u32 shown_ = 0;  // effects made: each has a seed of its own
    audio::BusId sound_bus_ = {0};
    audio::BusId music_bus_ = {0};
    audio::VoiceId music_voice_;
    bool music_playing_ = false;
    ecs::Entity listener_;
    Deque<Live> sounds_;   // oldest first
    Deque<Live> effects_;  // oldest first
    Vector<Cue> cues_;
    Vec3 ears_ = Vec3(0.0f, 0.0f, 0.0f);
};

}  // namespace game
