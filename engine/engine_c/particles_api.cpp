#include "engine_c/particles_api.h"

#include "ecs/transform.h"
#include "engine_c/engine_internal.h"
#include "engine_c/handles.h"
#include "engine_c/resources.h"
#include "engine_c/runtime.h"
#include "lang/scalar.h"
#include "lang/utility.h"
#include "particles/particle_blob.h"
#include "particles/particle_components.h"
#include "sync/mutex.h"

namespace vse::engine_c
{

static_assert(static_cast<u32>(particles::ParticleEntityStatus::Playing) == ENGINE_PARTICLE_PLAYING &&
                  static_cast<u32>(particles::ParticleEntityStatus::Sleeping) == ENGINE_PARTICLE_SLEEPING &&
                  static_cast<u32>(particles::ParticleEntityStatus::NoAsset) == ENGINE_PARTICLE_NO_EFFECT &&
                  static_cast<u32>(particles::ParticleEntityStatus::Refused) == ENGINE_PARTICLE_REFUSED &&
                  static_cast<u32>(particles::ParticleEntityStatus::Ended) == ENGINE_PARTICLE_ENDED &&
                  static_cast<u32>(particles::SimulationChoice::Auto) == ENGINE_PARTICLES_AUTO &&
                  static_cast<u32>(particles::SimulationChoice::Gpu) == ENGINE_PARTICLES_GPU &&
                  static_cast<u32>(particles::SimulationChoice::Cpu) == ENGINE_PARTICLES_CPU,
              "the C API's numbers are the module's");

ParticleHost::ParticleHost(asset::ResourceManager* manager, const particles::ParticleConfig& config) : config_(config)
{
    effects_ = MakeUnique<particles::ParticleWorld>(config_, nullptr);
    effects_->KeepHistory();  // a surface may take the simulation over at any frame
    system_ = MakeUnique<particles::ParticleSystem>(effects_.Get(), manager);
}

void ParticleHost::Shutdown()
{
    LockGuard<Mutex> lock(mutex);
    system_.Reset();  // destroys its emitters, in the simulator that has them
    effects_.Reset();
    if (gpu_)
    {
        device_->WaitIdle();
        gpu_.Reset();
        device_ = nullptr;
    }
}

Span<const particles::ParticleInstance> ParticleHost::Visible() const
{
    return system_ ? system_->Visible() : Span<const particles::ParticleInstance>();
}

void ParticleHost::Attach(rhi::Device* device)
{
    LockGuard<Mutex> lock(mutex);
    if (!effects_ || config_.simulation == particles::SimulationChoice::Cpu)
    {
        DetachLocked();
        return;
    }
    if (device == device_ || device == refused_)
    {
        return;
    }
    DetachLocked();
    UniquePtr<particles_render::GpuWorldBackend> made = MakeUnique<particles_render::GpuWorldBackend>();
    if (made->Init(nullptr, device) != particles::Status::Ok)
    {
        refused_ = device;
        return;
    }
    gpu_ = Move(made);
    device_ = device;
    effects_->ReplaceGpuBackend(gpu_.Get());
}

void ParticleHost::Detach(rhi::Device* device)
{
    LockGuard<Mutex> lock(mutex);
    if (device != nullptr && device == refused_)
    {
        refused_ = nullptr;  // the device is going: another may take its address
    }
    if (device == nullptr || device == device_)
    {
        DetachLocked();
    }
}

void ParticleHost::DetachLocked()
{
    if (!gpu_)
    {
        return;
    }
    if (effects_)
    {
        effects_->ReplaceGpuBackend(nullptr);
    }
    device_->WaitIdle();  // frames may still read the rings
    gpu_.Reset();
    device_ = nullptr;
}

void ParticleHost::SetView(const Frustum& frustum, const Vec3& eye)
{
    LockGuard<Mutex> lock(mutex);
    if (system_)
    {
        system_->SetView(frustum, eye);
    }
}

void ParticleHost::ClearView()
{
    LockGuard<Mutex> lock(mutex);
    if (system_)
    {
        system_->ClearView();
    }
}

void ParticleHost::SetSimulation(particles::SimulationChoice choice)
{
    LockGuard<Mutex> lock(mutex);
    config_.simulation = choice;
    if (effects_)
    {
        effects_->ApplyConfig(config_);
    }
}

void ParticleHost::Keep(const engine_particle_event& event)
{
    if (events.Size() < kParticleMaxEvents)
    {
        events.Push(event);
    }
}

void ParticleHost::Tick(ecs::World& world, f64 dt)
{
    LockGuard<Mutex> lock(mutex);
    if (!system_)
    {
        return;
    }
    system_->Update(world, static_cast<f32>(dt));
    for (const particles::ParticleEvent& event : effects_->Events())
    {
        engine_particle_event out = {};
        out.struct_size = sizeof(out);
        switch (event.event.kind)
        {
        case particles::ParticleEventKind::Death: out.kind = ENGINE_PARTICLE_EVENT_DEATH; break;
        case particles::ParticleEventKind::Collision: out.kind = ENGINE_PARTICLE_EVENT_COLLISION; break;
        case particles::ParticleEventKind::Finished: out.kind = ENGINE_PARTICLE_EVENT_FINISHED; break;
        case particles::ParticleEventKind::Birth: continue;
        }
        const ecs::Entity entity = system_->EntityOf(event.emitter);
        if (!entity.IsValid())
        {
            continue;
        }
        const Vec3 at = event.event.position + system_->OriginOf(event.emitter);
        out.entity = entity.ToU64();
        out.position[0] = at.x;
        out.position[1] = at.y;
        out.position[2] = at.z;
        out.velocity[0] = event.event.velocity.x;
        out.velocity[1] = event.event.velocity.y;
        out.velocity[2] = event.event.velocity.z;
        out.index = event.event.spawn_index;
        Keep(out);
    }
    for (const particles::ParticleSystemEvent& event : system_->Events())
    {
        if (event.kind == particles::ParticleSystemEventKind::Ended)
        {
            continue;
        }
        engine_particle_event out = {};
        out.struct_size = sizeof(out);
        out.kind = event.kind == particles::ParticleSystemEventKind::LoadFailed ? ENGINE_PARTICLE_EVENT_LOAD_FAILED
                                                                                : ENGINE_PARTICLE_EVENT_REFUSED;
        out.entity = event.entity.ToU64();
        Keep(out);
    }
}

void ParticleTickWorld(WorldObject& object, f64 dt)
{
    if (object.particles)
    {
        object.particles->Tick(object.world, dt);
    }
}

namespace
{

constexpr f64 kPtcPointLimit = 1.0e7;
constexpr u32 kPtcMaxBurst = 10000;

// Resolves the world, and the entity when `with_entity`, under the world mutex.
template <class Fn> engine_status PtcWithWorld(engine_handle world, bool with_entity, u64 key, Fn&& fn)
{
    Runtime* runtime = CurrentRuntime();
    if (runtime == nullptr)
    {
        return Fail(world.value == 0 ? ENGINE_ERROR_INVALID_ARGUMENT : ENGINE_ERROR_STALE_HANDLE, "no engine exists");
    }
    LockGuard<Mutex> lock(runtime->world_mutex);
    engine_status status = ENGINE_OK;
    WorldObject* object = FindWorld(*runtime, world, &status);
    if (object == nullptr)
    {
        return status;
    }
    ecs::Entity entity;
    if (with_entity)
    {
        if (key == 0)
        {
            return Fail(ENGINE_ERROR_INVALID_ARGUMENT, "the entity key is zero");
        }
        entity = ecs::Entity::FromU64(key);
        if (!object->world.Exists(entity))
        {
            return Fail(ENGINE_ERROR_STALE_HANDLE, "the entity was destroyed");
        }
    }
    return fn(*object, entity);
}

// As `PtcWithWorld` for an entity that must carry an effect.
template <class Fn> engine_status PtcWithEffect(engine_handle world, u64 key, Fn&& fn)
{
    return PtcWithWorld(world, true, key,
                        [&](WorldObject& object, ecs::Entity entity)
                        {
                            if (!object.world.Has<particles::ParticleEmitter>(entity))
                            {
                                return Fail(ENGINE_ERROR_NOT_FOUND, "the entity has no particle effect");
                            }
                            return fn(object, entity);
                        });
}

bool PtcPositionOk(const double* p)
{
    return Abs(p[0]) <= kPtcPointLimit && Abs(p[1]) <= kPtcPointLimit && Abs(p[2]) <= kPtcPointLimit;  // false for NaN
}

// All zero is no rotation; else normalised. False for a length far from 1 or not finite.
bool PtcReadRotation(const float* r, Quaternion* out)
{
    const f32 length = r[0] * r[0] + r[1] * r[1] + r[2] * r[2] + r[3] * r[3];
    if (length == 0.0f)
    {
        *out = Quaternion::Identity();
        return true;
    }
    if (!(length > 0.5f && length < 2.0f))
    {
        return false;
    }
    *out = Quaternion(r[0], r[1], r[2], r[3]).Normalized();
    return true;
}

engine_status PtcCommand(engine_handle world, u64 key, particles::ParticleCommand command, u32 count)
{
    return PtcWithEffect(
        world, key,
        [&](WorldObject& object, ecs::Entity entity)
        {
            particles::ParticleControl control;
            const particles::ParticleControl* had = object.world.Peek<particles::ParticleControl>(entity);
            if (had != nullptr)
            {
                control = *had;
            }
            particles::AddParticleCommand(&control, command, count, kPtcMaxBurst);
            const ecs::Status status = had != nullptr ? object.world.Set<particles::ParticleControl>(entity, control)
                                                      : object.world.Add<particles::ParticleControl>(entity, control);
            return status == ecs::Status::Ok ? ENGINE_OK
                                             : Fail(ENGINE_ERROR_LIMIT_EXCEEDED, "the world refused the command");
        });
}

}  // namespace

engine_status ParticlesLoadFn(engine_handle world, const engine_particle_effect* effect, u64* out_key)
{
    if (effect == nullptr || out_key == nullptr)
    {
        return Fail(ENGINE_ERROR_INVALID_ARGUMENT, "`effect` or `out_key` is NULL");
    }
    *out_key = 0;
    if (StructSizeOf(effect) < sizeof(engine_particle_effect))
    {
        return Fail(ENGINE_ERROR_STRUCT_SIZE, "engine_particle_effect.struct_size is smaller than the struct");
    }
    Quaternion rotation;
    const f32 scale = effect->scale == 0.0f ? 1.0f : effect->scale;
    particles::ParticleEmitter emitter;
    if (effect->resource == 0 || (effect->flags & ~(ENGINE_PARTICLE_ONCE | ENGINE_PARTICLE_PAUSED)) != 0 ||
        !particles::SetParticleParameter(&emitter, 0, static_cast<f64>(scale)) || !PtcPositionOk(effect->position) ||
        !PtcReadRotation(effect->rotation, &rotation))
    {
        return Fail(ENGINE_ERROR_INVALID_ARGUMENT,
                    "resource 0, an unknown flag, or a position, rotation or scale not finite or out of range");
    }
    Runtime* runtime = CurrentRuntime();
    if (runtime == nullptr)
    {
        return Fail(ENGINE_ERROR_STALE_HANDLE, "no engine exists");
    }
    ResourceHost* resources = runtime->Resources();
    // Loaded before the world's lock: a resource that is not a particle effect is refused here, not at the next frame.
    asset::Handle<particles::ParticleBlobView> loaded;
    const asset::Status status = resources->Manager().Load<particles::ParticleBlobView>(
        asset::ResourceId::FromValue(effect->resource), &loaded);
    if (!status.Ok() || !loaded.IsValid())
    {
        return Fail(ENGINE_ERROR_NOT_FOUND, "no particle effect has that resource id");
    }
    emitter.asset = effect->resource;
    emitter.seed = effect->seed;
    emitter.remove_when_done = (effect->flags & ENGINE_PARTICLE_ONCE) != 0;
    emitter.play_on_start = (effect->flags & ENGINE_PARTICLE_PAUSED) == 0;
    emitter.playing = emitter.play_on_start;
    return PtcWithWorld(
        world, effect->entity != 0, effect->entity,
        [&](WorldObject& object, ecs::Entity entity)
        {
            if (effect->entity == 0)
            {
                ecs::LocalTransform at;
                at.position = Vec3d(effect->position[0], effect->position[1], effect->position[2]);
                at.rotation = rotation;
                entity = ecs::CreateTransformEntity(object.world, at);
                if (!entity.IsValid())
                {
                    return Fail(ENGINE_ERROR_LIMIT_EXCEEDED, "the world refused the entity");
                }
            }
            else if (!object.world.Has<ecs::WorldTransform>(entity))
            {
                return Fail(ENGINE_ERROR_INVALID_ARGUMENT, "the entity has no transform to play at");
            }
            if (!object.particles)
            {
                object.particles = MakeShared<ParticleHost>(&resources->Manager(), runtime->particle_config);
            }
            const ecs::Status added = object.world.Has<particles::ParticleEmitter>(entity)
                                          ? object.world.Set<particles::ParticleEmitter>(entity, emitter)
                                          : object.world.Add<particles::ParticleEmitter>(entity, emitter);
            if (added != ecs::Status::Ok)
            {
                return Fail(ENGINE_ERROR_LIMIT_EXCEEDED, "the world refused the effect component");
            }
            if (object.particles->System() != nullptr)
            {
                LockGuard<Mutex> hold(object.particles->mutex);
                object.particles->System()->Remake(entity);  // a load starts the effect, also the same one again
            }
            *out_key = entity.ToU64();
            return ENGINE_OK;
        });
}

engine_status ParticlesUnloadFn(engine_handle world, u64 key)
{
    return PtcWithEffect(world, key,
                         [&](WorldObject& object, ecs::Entity entity)
                         {
                             object.world.Remove<particles::ParticleEmitter>(entity);
                             if (object.world.Has<particles::ParticleControl>(entity))
                             {
                                 object.world.Remove<particles::ParticleControl>(entity);
                             }
                             return ENGINE_OK;
                         });
}

engine_status ParticlesPlayFn(engine_handle world, u64 key)
{
    return PtcCommand(world, key, particles::ParticleCommand::Play, 0);
}

engine_status ParticlesStopFn(engine_handle world, u64 key)
{
    return PtcCommand(world, key, particles::ParticleCommand::Stop, 0);
}

engine_status ParticlesBurstFn(engine_handle world, u64 key, u32 count)
{
    if (count == 0 || count > kPtcMaxBurst)
    {
        return Fail(ENGINE_ERROR_INVALID_ARGUMENT, "a burst is from 1 to 10000 particles");
    }
    return PtcCommand(world, key, particles::ParticleCommand::Burst, count);
}

engine_status ParticlesSetTransformFn(engine_handle world, u64 key, const double* position, const float* rotation)
{
    Quaternion turn;
    if (position == nullptr || !PtcPositionOk(position) || (rotation != nullptr && !PtcReadRotation(rotation, &turn)))
    {
        return Fail(ENGINE_ERROR_INVALID_ARGUMENT, "`position` is NULL, or a value is not finite or out of range");
    }
    return PtcWithEffect(world, key,
                         [&](WorldObject& object, ecs::Entity entity)
                         {
                             const ecs::LocalTransform* had = object.world.Peek<ecs::LocalTransform>(entity);
                             if (had == nullptr)
                             {
                                 return Fail(ENGINE_ERROR_INVALID_ARGUMENT, "the entity has no transform to move");
                             }
                             ecs::LocalTransform moved = *had;
                             moved.position = Vec3d(position[0], position[1], position[2]);
                             if (rotation != nullptr)
                             {
                                 moved.rotation = turn;
                             }
                             object.world.Set<ecs::LocalTransform>(entity, moved);
                             return ENGINE_OK;
                         });
}

engine_status ParticlesSetParameterFn(engine_handle world, u64 key, u32 parameter, float value)
{
    particles::ParticleEmitter probe;
    if (!particles::SetParticleParameter(&probe, parameter, static_cast<f64>(value)))
    {
        return Fail(ENGINE_ERROR_INVALID_ARGUMENT, "an unknown parameter, or a value outside its range");
    }
    return PtcWithEffect(world, key,
                         [&](WorldObject& object, ecs::Entity entity)
                         {
                             particles::ParticleEmitter emitter = *object.world.Peek<particles::ParticleEmitter>(
                                 entity);
                             particles::SetParticleParameter(&emitter, parameter, static_cast<f64>(value));
                             object.world.Set<particles::ParticleEmitter>(entity, emitter);
                             return ENGINE_OK;
                         });
}

engine_status ParticlesGetStateFn(engine_handle world, u64 key, engine_particle_state* out)
{
    if (out == nullptr)
    {
        return Fail(ENGINE_ERROR_INVALID_ARGUMENT, "`out` is NULL");
    }
    if (StructSizeOf(out) < sizeof(engine_particle_state))
    {
        return Fail(ENGINE_ERROR_STRUCT_SIZE, "engine_particle_state.struct_size is smaller than the struct");
    }
    return PtcWithEffect(
        world, key,
        [&](WorldObject& object, ecs::Entity entity)
        {
            const particles::ParticleEmitter& emitter = *object.world.Peek<particles::ParticleEmitter>(entity);
            const particles::ParticleState* state = object.world.Peek<particles::ParticleState>(entity);
            out->status = ENGINE_PARTICLE_PLAYING;
            out->live = 0;
            out->gpu_emitters = 0;
            if (state != nullptr)
            {
                out->status = static_cast<u32>(state->status);
                out->live = state->live;
                out->gpu_emitters = state->gpu_emitters;
            }
            out->emitters = 0;
            if (object.particles && object.particles->Effects() != nullptr)
            {
                LockGuard<Mutex> hold(object.particles->mutex);  // a surface may be detaching
                Vector<particles::ParticleInstance> own;
                object.particles->System()->Emitters(entity, &own);
                out->emitters = static_cast<u32>(own.Size());
            }
            out->playing = emitter.playing ? 1 : 0;
            out->age = emitter.age;
            return ENGINE_OK;
        });
}

engine_status ParticlesGetParticlesFn(engine_handle world, u64 key, engine_particle* out, u32 capacity, u32* out_count)
{
    if (out_count == nullptr || (out == nullptr && capacity != 0))
    {
        return Fail(ENGINE_ERROR_INVALID_ARGUMENT, "`out_count` is NULL, or `out` is NULL with a capacity");
    }
    *out_count = 0;
    return PtcWithEffect(
        world, key,
        [&](WorldObject& object, ecs::Entity entity)
        {
            if (!object.particles || object.particles->Effects() == nullptr)
            {
                return ENGINE_OK;
            }
            LockGuard<Mutex> hold(object.particles->mutex);  // a surface may be detaching
            const particles::ParticleWorld& effects = *object.particles->Effects();
            u32 count = 0;
            u32 index = 0;
            Vector<particles::ParticleInstance> own;
            object.particles->System()->Emitters(entity, &own);
            for (const particles::ParticleInstance& instance : own)
            {
                if (effects.Simulator(instance.handle) == particles::SimulatorKind::Gpu)
                {
                    return Fail(ENGINE_ERROR_UNSUPPORTED,
                                "an emitter of the effect is on the GPU; see particles_set_simulation");
                }
                const particles::CpuEmitterState* state = effects.State(instance.handle);
                if (state == nullptr)
                {
                    continue;
                }
                const particles::ParticleBuffer& b = state->buffer;
                const Vec3 origin = object.particles->System()->OriginOf(instance.handle);
                for (u32 i = 0; i < b.count; ++i)
                {
                    const u32 s = b.Slot(i);
                    if ((b.flags[s] & particles::kParticleDead) != 0)
                    {
                        continue;
                    }
                    if (count < capacity)
                    {
                        engine_particle& p = out[count];
                        p.position[0] = b.position_x[s] + origin.x;
                        p.position[1] = b.position_y[s] + origin.y;
                        p.position[2] = b.position_z[s] + origin.z;
                        p.velocity[0] = b.velocity_x[s];
                        p.velocity[1] = b.velocity_y[s];
                        p.velocity[2] = b.velocity_z[s];
                        p.color[0] = b.colour_r[s];
                        p.color[1] = b.colour_g[s];
                        p.color[2] = b.colour_b[s];
                        p.color[3] = b.colour_a[s];
                        p.size = b.size[s];
                        p.rotation = b.rotation[s];
                        p.age = b.age[s];
                        p.lifetime = b.lifetime[s];
                        p.emitter = index;
                    }
                    ++count;
                }
                ++index;
            }
            *out_count = count;
            if (out != nullptr && count > capacity)
            {
                return Fail(ENGINE_ERROR_TOO_LARGE, "`capacity` is smaller than the number of particles");
            }
            return ENGINE_OK;
        });
}

engine_status ParticlesPollEventsFn(engine_handle world, engine_particle_event* out, u32 capacity, u32* out_count,
                                    u32* out_remaining)
{
    if (out_count == nullptr || (out == nullptr && capacity != 0))
    {
        return Fail(ENGINE_ERROR_INVALID_ARGUMENT, "`out_count` is NULL, or `out` is NULL with a capacity");
    }
    *out_count = 0;
    if (out_remaining != nullptr)
    {
        *out_remaining = 0;
    }
    if (capacity != 0 && StructSizeOf(out) < sizeof(engine_particle_event))
    {
        return Fail(ENGINE_ERROR_STRUCT_SIZE, "engine_particle_event.struct_size is smaller than the struct");
    }
    return PtcWithWorld(world, false, 0,
                        [&](WorldObject& object, ecs::Entity)
                        {
                            if (!object.particles)
                            {
                                return ENGINE_OK;
                            }
                            Vector<engine_particle_event>& held = object.particles->events;
                            const u32 total = static_cast<u32>(held.Size());
                            const u32 take = total < capacity ? total : capacity;
                            for (u32 i = 0; i < take; ++i)
                            {
                                out[i] = held[i];
                            }
                            if (take != 0)
                            {
                                Vector<engine_particle_event> rest;
                                for (u32 i = take; i < total; ++i)
                                {
                                    rest.Push(held[i]);
                                }
                                held = Move(rest);
                            }
                            *out_count = take;
                            if (out_remaining != nullptr)
                            {
                                *out_remaining = total - take;
                            }
                            return ENGINE_OK;
                        });
}

engine_status ParticlesSetSimulationFn(engine_handle world, u32 simulation)
{
    if (simulation > ENGINE_PARTICLES_CPU)
    {
        return Fail(ENGINE_ERROR_INVALID_ARGUMENT, "not an ENGINE_PARTICLES_* value");
    }
    Runtime* runtime = CurrentRuntime();
    ResourceHost* resources = runtime != nullptr ? runtime->Resources() : nullptr;
    return PtcWithWorld(world, false, 0,
                        [&](WorldObject& object, ecs::Entity)
                        {
                            if (!object.particles)
                            {
                                object.particles = MakeShared<ParticleHost>(&resources->Manager(),
                                                                            runtime->particle_config);
                            }
                            object.particles->SetSimulation(static_cast<particles::SimulationChoice>(simulation));
                            return ENGINE_OK;
                        });
}

engine_status ParticlesStateHashFn(engine_handle world, u64* out_hash)
{
    if (out_hash == nullptr)
    {
        return Fail(ENGINE_ERROR_INVALID_ARGUMENT, "`out_hash` is NULL");
    }
    *out_hash = 0;
    return PtcWithWorld(world, false, 0,
                        [&](WorldObject& object, ecs::Entity)
                        {
                            if (object.particles && object.particles->Effects() != nullptr)
                            {
                                LockGuard<Mutex> hold(object.particles->mutex);
                                *out_hash = object.particles->Effects()->Hash();
                            }
                            return ENGINE_OK;
                        });
}

}  // namespace vse::engine_c
