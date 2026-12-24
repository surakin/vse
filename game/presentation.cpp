// The game's sounds and effects. See presentation.h.
#include "presentation.h"

#include "audio/asset_clip.h"
#include "audio/components.h"
#include "ecs/transform.h"
#include "lang/scalar.h"
#include "particles/particle_components.h"
#include "particles/particle_loader.h"
#include "log/output.h"
#include "particles_render/particle_draws.h"

namespace game
{
namespace
{

constexpr const char* kSoundNames[] = {"/audio/blaster_rifle", "/audio/blaster_repeater", "/audio/hit_wall",
                                       "/audio/hit_body",      "/audio/enemy_die",        "/audio/enemy_alert",
                                       "/audio/door_open",     "/audio/door_close",       "/audio/alarm",
                                       "/audio/reactor",       "/audio/footstep",         "/audio/pickup"};
constexpr const char* kMusicName = "/audio/music_explore";
constexpr const char* kAlarmMusicName = "/audio/music_alarm";
constexpr const char* kEffectNames[] = {"/effects/muzzle_flash", "/effects/impact", "/effects/sparks", "/effects/hit",
                                        "/effects/smoke"};

// An emitter's shapes and directions do not turn with its entity, so a place is all an effect has.
ecs::WorldTransform TransformAt(const Vec3& at)
{
    ecs::LocalTransform local;
    local.position = Vec3d(at.x, at.y, at.z);
    return ecs::WorldTransform::FromPlacement(local.ToPlacement());
}

}  // namespace

Presentation::~Presentation()
{
    if (mixer_ != nullptr && music_playing_)
    {
        static_cast<void>(mixer_->Stop(music_voice_));
    }
    system_.Reset();
    particles_.Reset();
}

bool Presentation::Fail(const char* what)
{
    error_ = what;
    return false;
}

bool Presentation::Load(GameWorld* world, audio::Mixer* mixer, const particles::ParticleConfig& particles)
{
    world_ = world;
    mixer_ = mixer;
    particles::RegisterParticleLoader(&world->Assets());
    for (usize i = 0; i < effect_ids_.Size(); ++i)
    {
        asset::ResourceId id;
        if (!world->Find(kEffectNames[i], &id))
        {
            return Fail("an effect of the game is not in the pak");
        }
        effect_ids_[i] = id.Value();
        // Held for as long as the game runs: an effect between two shots is not let go and read again.
        if (!world->Assets().Load<particles::ParticleBlobView>(id, &effect_assets_[i]).Ok())
        {
            return Fail("an effect of the game could not be loaded");
        }
        const particles::ParticleBlobView& view = *effect_assets_[i].Get();
        for (u32 e = 0; e < view.EmitterCount(); ++e)
        {
            asset::Handle<asset::GpuTextureAsset> texture;
            if (view.Emitter(e).texture.Value() == 0)
            {
                continue;
            }
            if (!world->Assets().Load<asset::GpuTextureAsset>(view.Emitter(e).texture, &texture).Ok())
            {
                return Fail("a particle's texture could not be loaded");
            }
            textures_.Push(Move(texture));
        }
    }
    particles_ = MakeUnique<particles::ParticleWorld>(particles, nullptr);
    system_ = MakeUnique<particles::ParticleSystem>(particles_.Get(), &world->Assets());
    if (mixer == nullptr)
    {
        return true;
    }
    const auto load = [&](const char* name, audio::AudioClipPtr* out)
    {
        asset::ResourceId id;
        if (!world->Find(name, &id))
        {
            out::PrintError("game: %s is not in the pak\n", name);
            return false;
        }
        const asset::Status status = audio::LoadAudioClip(world->Assets(), id, StringView(name), out);
        if (!status.Ok())
        {
            out::PrintError("game: %s: %s\n", name, status.Message());
        }
        return status.Ok();
    };
    for (usize i = 0; i < clips_.Size(); ++i)
    {
        if (!load(kSoundNames[i], &clips_[i]))
        {
            return Fail("a sound of the game could not be loaded");
        }
    }
    if (!load(kMusicName, &music_) || !load(kAlarmMusicName, &alarm_music_))
    {
        return Fail("the music could not be loaded");
    }
    // A level played again finds the buses the one before made.
    const auto bus = [mixer](StringView name, audio::BusId* out)
    {
        *out = mixer->FindBus(name);
        return out->IsValid() || mixer->CreateBus(name, audio::BusId{0}, out) == audio::MixerStatus::Ok;
    };
    if (!bus(StringView("sfx"), &sound_bus_) || !bus(StringView("music"), &music_bus_))
    {
        return Fail("the mixer refused a bus");
    }
    audio::SpatialAudioConfig config;
    spatial_.Init(mixer, config);
    // Only walls muffle: the ears are inside the player's own body.
    audio_physics::PhysicsOcclusionConfig walls;
    walls.layer_mask = 1u << kWallLayer;
    occlusion_ = MakeUnique<audio_physics::PhysicsOcclusion>(&world->Physics(), walls);
    spatial_.SetOcclusion(occlusion_.Get());
    listener_ = entities_.Create(ecs::WorldTransform{});
    const ecs::Status status = entities_.Add(listener_, audio::AudioListener{});
    return status == ecs::Status::Ok || Fail("the listener could not be made");
}

bool Presentation::Draw(rhi::Device* device, renderer::DeviceResources* resources, renderer::SceneFrame* frame)
{
    device_ = device;
    if (pass_.Init(resources, device) != particles::Status::Ok)
    {
        return Fail("this device draws no particles");
    }
    backend_ = MakeUnique<particles_render::GpuWorldBackend>();
    if (backend_->Init(resources, device) == particles::Status::Ok)
    {
        particles_->SetGpuBackend(backend_.Get());
    }
    else
    {
        backend_.Reset();  // simulated on the CPU
    }
    renderer::SceneFrameCompose compose;
    compose.after_lighting = &Presentation::DrawParticles;
    compose.user = this;
    frame->SetCompose(compose);
    return true;
}

void Presentation::StartMusic()
{
    // A level taken up from a save may be past its alarm, whose cue is long gone.
    alarmed_ = alarmed_ || (world_ != nullptr && world_->Phase() != LevelPhase::Explore);
    if (mixer_ == nullptr || music_playing_)
    {
        return;
    }
    audio::VoiceDesc voice;
    voice.clip = alarmed_ ? alarm_music_ : music_;
    voice.loop = true;
    voice.fade_in = true;
    voice.bus = music_bus_;
    voice.priority = 100;
    music_playing_ = mixer_->Play(voice, &music_voice_) == audio::MixerStatus::Ok;
}

void Presentation::SetVolumes(f32 sound, f32 music)
{
    if (mixer_ != nullptr)
    {
        static_cast<void>(mixer_->SetBusGain(sound_bus_, sound));
        static_cast<void>(mixer_->SetBusGain(music_bus_, music));
    }
}

void Presentation::Play(Sound sound, const Vec3& at, bool own, f32 gain)
{
    if (mixer_ == nullptr)
    {
        return;
    }
    if (sounds_.Size() == kMostSounds)
    {
        static_cast<void>(entities_.Destroy(sounds_.PopFront().entity));
    }
    const ecs::Entity entity = entities_.Create(TransformAt(at));
    audio::AudioSource source;
    source.clip = clips_[static_cast<usize>(sound)];
    source.bus = sound_bus_;
    source.gain = gain;
    source.spatial = !own;
    source.occlusion = !own;
    source.doppler = false;
    source.priority = own ? 10 : 0;
    source.attenuation.min_distance = 3.0f;
    source.attenuation.max_distance = 60.0f;  // as far as the rifle reaches
    if (entities_.Add(entity, Move(source)) == ecs::Status::Ok)
    {
        sounds_.PushBack(Live{entity, 0.0f, false, sound});
    }
}

void Presentation::Show(Effect effect, const Vec3& at, f32 seconds, f32 scale)
{
    if (effects_.Size() == kMostEffects)
    {
        static_cast<void>(entities_.Destroy(effects_.PopFront().entity));
    }
    const ecs::Entity entity = entities_.Create(TransformAt(at));
    particles::ParticleEmitter emitter;
    emitter.asset = effect_ids_[static_cast<usize>(effect)];
    emitter.scale = scale;
    emitter.seed = ++shown_;
    if (entities_.Add(entity, emitter) == ecs::Status::Ok)
    {
        effects_.PushBack(Live{entity, seconds});
    }
}

void Presentation::Tick(const renderer::Camera& listener, const Vec3& ears, f32 seconds, u64 nanos)
{
    ears_ = ears;
    cues_.Clear();
    world_->TakeCues(&cues_);
    for (const Cue& cue : cues_)
    {
        switch (cue.kind)
        {
        case Cue::Kind::RifleShot:
        case Cue::Kind::RepeaterShot:
            Play(cue.kind == Cue::Kind::RifleShot ? Sound::Rifle : Sound::Repeater, cue.position, cue.own, 0.6f);
            {
                // The player's own flash is at the muzzle of the weapon held before the eyes, when one is; that close
                // to the camera it is made small.
                const bool held = cue.own && world_->WeaponDrawn();
                Show(Effect::Muzzle, held ? world_->Muzzle() : cue.position, 0.2f, held ? 0.12f : 1.0f);
                break;
            }
        case Cue::Kind::WallHit:
            Play(Sound::WallHit, cue.position, false, 0.7f);
            // A little out of the wall, so that half of what flies is not inside it.
            Show(Effect::Impact, cue.position + cue.normal * 0.08f, 0.8f);
            Show(Effect::Sparks, cue.position + cue.normal * 0.08f, 0.8f);
            break;
        case Cue::Kind::BodyHit:
            Play(Sound::BodyHit, cue.position, false, 0.8f);
            Show(Effect::Hit, cue.position, 0.6f);
            break;
        case Cue::Kind::Death:
            Play(Sound::Death, cue.position, false, 1.0f);
            Show(Effect::Smoke, cue.position, 1.5f);
            break;
        case Cue::Kind::WindUp: Show(Effect::Sparks, cue.position, 0.5f); break;
        case Cue::Kind::EnemyShot:
            Play(Sound::Repeater, cue.position, false, 0.7f);
            Show(Effect::Muzzle, cue.position, 0.2f);
            break;
        case Cue::Kind::Hurt: Play(Sound::BodyHit, cue.position, true, 0.9f); break;
        case Cue::Kind::Alert: Play(Sound::Alert, cue.position, false, 0.7f); break;
        case Cue::Kind::DoorOpen: Play(Sound::DoorOpen, cue.position, false, 0.6f); break;
        case Cue::Kind::DoorClose: Play(Sound::DoorClose, cue.position, false, 0.5f); break;
        case Cue::Kind::Alarm:
            Play(Sound::Alarm, cue.position, true, 0.8f);
            // The other tune, from here on.
            alarmed_ = true;
            if (music_playing_)
            {
                static_cast<void>(mixer_->Stop(music_voice_));
                music_playing_ = false;
                StartMusic();
            }
            break;
        case Cue::Kind::Reactor: Play(Sound::Reactor, cue.position, false, 1.0f); break;
        case Cue::Kind::Won: Play(Sound::Pickup, cue.position, true, 1.0f); break;
        case Cue::Kind::Footstep: Play(Sound::Footstep, cue.position, cue.own, 0.5f); break;
        case Cue::Kind::Pickup: Play(Sound::Pickup, cue.position, cue.own, 0.7f); break;
        }
    }
    // Each one is taken from the front and, while it lasts, put back at the end: the order stays.
    for (usize i = effects_.Size(); i > 0; --i)
    {
        Live live = effects_.PopFront();
        live.left -= seconds;
        if (live.left <= 0.0f)
        {
            static_cast<void>(entities_.Destroy(live.entity));  // what is in the air lives out
            continue;
        }
        effects_.PushBack(live);
    }
    system_->Update(entities_, seconds, nanos);
    if (mixer_ == nullptr)
    {
        return;
    }
    ecs::WorldTransform* at = entities_.Get<ecs::WorldTransform>(listener_);
    // The camera's way of looking, from the ears.
    const Vec3 right = listener.Right();
    const Vec3 up = listener.Up();
    const Vec3 ahead = listener.Forward();
    Mat4 matrix = Mat4::Identity();
    matrix.col[0] = Vec4(right.x, right.y, right.z, 0.0f);
    matrix.col[1] = Vec4(up.x, up.y, up.z, 0.0f);
    matrix.col[2] = Vec4(-ahead.x, -ahead.y, -ahead.z, 0.0f);
    matrix.col[3] = Vec4(ears.x, ears.y, ears.z, 1.0f);
    *at = ecs::WorldTransform::FromMatrix(matrix);
    spatial_.Update(entities_, seconds);
    // A sound that got no voice in its first update (out of earshot, or too many) is not kept to be played later.
    for (usize i = sounds_.Size(); i > 0; --i)
    {
        Live live = sounds_.PopFront();
        const bool silent = !live.heard && !spatial_.IsReal(live.entity);
        live.heard = true;
        if (silent || spatial_.IsFinished(live.entity))
        {
            static_cast<void>(entities_.Destroy(live.entity));
            continue;
        }
        sounds_.PushBack(live);
    }
}

f32 Presentation::MostOcclusion(bool alerts) const
{
    f32 most = 0.0f;
    for (const Live& live : sounds_)
    {
        const f32 occlusion = alerts || live.sound != Sound::Alert ? spatial_.OcclusionOf(live.entity) : 0.0f;
        most = occlusion > most ? occlusion : most;
    }
    return most;
}

void Presentation::Assets(void* user, const particles::EmitterEntry& entry, renderer::GpuTexturePtr* texture,
                          renderer::GpuMeshPtr*)
{
    Presentation* self = static_cast<Presentation*>(user);
    asset::Handle<asset::GpuTextureAsset> loaded;
    if (entry.texture.Value() != 0 && self->world_->Assets().Load<asset::GpuTextureAsset>(entry.texture, &loaded).Ok())
    {
        *texture = loaded.Get()->texture;
    }
}

void Presentation::DrawParticles(const renderer::FrameContext& context, void* user,
                                 const renderer::GBufferTargets& targets, renderer::GraphResource accum)
{
    Presentation* self = static_cast<Presentation*>(user);
    if (self->backend_.Get() != nullptr && self->backend_->PendingSteps() != 0)
    {
        // Its own list, submitted before the frame's, so the particles are ready when they are drawn.
        rhi::CommandList* list = self->device_->CreateCommandList();
        if (list != nullptr)
        {
            list->Begin();
            self->backend_->Record(list);
            list->End();
            rhi::CommandList* lists[] = {list};
            static_cast<void>(self->device_->Submit(lists, 1));
        }
    }
    self->draws_.Clear();
    particles_render::CollectParticleDraws(*self->particles_, self->backend_.Get(), self->system_->Visible(),
                                           &Presentation::Assets, self, &self->draws_);
    if (self->draws_.Empty())
    {
        return;
    }
    particles_render::ParticleView view = particles_render::MakeParticleView(*context.camera);
    view.lighting = particles_render::MakeParticleLighting(*context.scene, context.camera->position);
    self->pass_.Prepare(view, self->draws_.Data(), static_cast<u32>(self->draws_.Size()), context.frame_index);
    self->pass_.AddToGraph(context.graph, targets, accum);
}

}  // namespace game
