#include "script_particles/particle_script.h"

#include "cstr/mem_ops.h"
#include "ecs/transform.h"
#include "ecs/world.h"
#include "lang/scalar.h"
#include "script/merge_services.h"
#include "script/partition_context.h"

namespace vse::script_particles
{

using script::CommandKind;
using script::CommandKindTable;
using script::MergeContext;
using script::PartitionContext;
using script::ThreadRule;
using script::Value;

namespace
{

PartitionContext* PcContext()
{
    PartitionContext* context = script::CurrentPartitionContext();
    if (context == nullptr || context->world == nullptr)
    {
        script::RaiseScriptError("no world is available to this script");
        return nullptr;
    }
    return context;
}

bool PcRecord(PartitionContext* context, u16 kind, ecs::Entity target, const void* payload, u32 size)
{
    if (context->commands == nullptr)
    {
        script::RaiseScriptError("this script cannot change the world (no command buffer)");
        return false;
    }
    if (!context->commands->Record(kind, context->current_entity_key, target, payload, size))
    {
        script::RaiseScriptError("the command buffer is full");
        return false;
    }
    return true;
}

// An entity spawned this tick cannot be looked at yet: the merge skips what turns out to have no effect.
bool PcEmitter(PartitionContext* context, ecs::Entity e)
{
    if (!e.IsPlaceholder() && !context->world->Has<particles::ParticleEmitter>(e))
    {
        script::RaiseScriptError("the entity has no `particle_emitter`");
        return false;
    }
    return true;
}

void ParticlesPlay(ecs::Entity e)
{
    PartitionContext* context = PcContext();
    if (context != nullptr && PcEmitter(context, e))
    {
        PcRecord(context, kCommandParticlePlay, e, nullptr, 0);
    }
}

void ParticlesStop(ecs::Entity e)
{
    PartitionContext* context = PcContext();
    if (context != nullptr && PcEmitter(context, e))
    {
        PcRecord(context, kCommandParticleStop, e, nullptr, 0);
    }
}

void ParticlesBurst(ecs::Entity e, i64 count)
{
    PartitionContext* context = PcContext();
    if (context == nullptr || !PcEmitter(context, e))
    {
        return;
    }
    if (count < 1 || count > static_cast<i64>(kMaxScriptBurst))
    {
        script::RaiseScriptError("a burst is from 1 to 10000 particles");
        return;
    }
    const u32 n = static_cast<u32>(count);
    PcRecord(context, kCommandParticleBurst, e, &n, sizeof(n));
}

struct SpawnPayload
{
    f64 position[3];
    f32 rotation[4];
    u64 asset;
};

ecs::Entity ParticlesSpawnAt(StringView name, Vec3d position, Value rotation)
{
    PartitionContext* context = PcContext();
    if (context == nullptr)
    {
        return ecs::Entity();
    }
    const auto* services = static_cast<const ParticleScriptServices*>(context->extensions[script::kServiceParticles]);
    if (services == nullptr || services->resolve == nullptr)
    {
        script::RaiseScriptError("this world has no particle effects to spawn");
        return ecs::Entity();
    }
    if (!(Abs(position.x) <= 1.0e7 && Abs(position.y) <= 1.0e7 && Abs(position.z) <= 1.0e7))
    {
        script::RaiseScriptError("the position must be finite and within 1e7 of the origin");
        return ecs::Entity();
    }
    Quaternion turn = Quaternion::Identity();
    if (rotation.Kind() == script::ValueKind::Quat)
    {
        turn = rotation.AsQuat();
        const f32 length = turn.x * turn.x + turn.y * turn.y + turn.z * turn.z + turn.w * turn.w;
        if (!(length > 0.5f && length < 2.0f))
        {
            script::RaiseScriptError("the rotation must be a unit quaternion");
            return ecs::Entity();
        }
        turn = turn.Normalized();
    }
    else if (!rotation.IsNil())
    {
        script::RaiseScriptError("the rotation is nil or a quaternion");
        return ecs::Entity();
    }
    SpawnPayload payload = {};
    payload.asset = name.Length() > 0 && name.Length() <= 256 ? services->resolve(services->user, name) : 0;
    if (payload.asset == 0)
    {
        script::RaiseScriptError("no effect has that name");
        return ecs::Entity();
    }
    // A count of its own beside the entity's other costly calls: the same table under another key.
    const u64 key = context->current_entity_key;
    context->current_entity_key = key ^ 0x9E3779B97F4A7C15ull;
    const u32 made = script::CountQuery(context);
    context->current_entity_key = key;
    if (made > services->max_spawns_per_entity)
    {
        script::RaiseScriptError("too many effects spawned this tick");
        return ecs::Entity();
    }
    if (context->commands == nullptr)
    {
        script::RaiseScriptError("this script cannot change the world (no command buffer)");
        return ecs::Entity();
    }
    payload.position[0] = position.x;
    payload.position[1] = position.y;
    payload.position[2] = position.z;
    payload.rotation[0] = turn.x;
    payload.rotation[1] = turn.y;
    payload.rotation[2] = turn.z;
    payload.rotation[3] = turn.w;
    const ecs::Entity placeholder = context->commands->Reserve();
    if (!PcRecord(context, kCommandParticleSpawnAt, placeholder, &payload, sizeof(payload)))
    {
        return ecs::Entity();
    }
    return placeholder;
}

struct Parameter
{
    const char* name;
    f32 particles::ParticleEmitter::* field;
    f32 low;
    f32 high;
};

constexpr Parameter kParameters[] = {
    {"scale", &particles::ParticleEmitter::scale, 0.01f, 100.0f},
    {"time_scale", &particles::ParticleEmitter::time_scale, 0.0f, 100.0f},
    {"kill_delay", &particles::ParticleEmitter::kill_delay, 0.0f, 3600.0f},
    {"lod_near", &particles::ParticleEmitter::lod_near, 0.0f, 100000.0f},
    {"lod_far", &particles::ParticleEmitter::lod_far, 0.0f, 100000.0f},
    {"lod_rate", &particles::ParticleEmitter::lod_rate, 0.0f, 1.0f},
    {"cull_distance", &particles::ParticleEmitter::cull_distance, 0.0f, 100000.0f},
};

struct ParameterPayload
{
    u32 parameter;
    f32 value;
};

void ParticlesSetParameter(ecs::Entity e, StringView name, f64 value)
{
    PartitionContext* context = PcContext();
    if (context == nullptr || !PcEmitter(context, e))
    {
        return;
    }
    for (u32 i = 0; i < sizeof(kParameters) / sizeof(kParameters[0]); ++i)
    {
        const Parameter& p = kParameters[i];
        if (name != StringView(p.name))
        {
            continue;
        }
        if (!(value >= static_cast<f64>(p.low) && value <= static_cast<f64>(p.high)))
        {
            script::RaiseScriptError("the value is outside the parameter's range");
            return;
        }
        const ParameterPayload payload{i, static_cast<f32>(value)};
        PcRecord(context, kCommandParticleSetParameter, e, &payload, sizeof(payload));
        return;
    }
    script::RaiseScriptError("no parameter has that name");
}

const particles::ParticleState* PcState(ecs::Entity e)
{
    PartitionContext* context = PcContext();
    return context == nullptr || e.IsPlaceholder() ? nullptr : context->world->Get<particles::ParticleState>(e);
}

Value ParticlesLiveCount(ecs::Entity e)
{
    const particles::ParticleState* state = PcState(e);
    return state == nullptr ? Value() : Value::FromInt(static_cast<i64>(state->live));
}

Value ParticlesSimulator(ecs::Entity e)
{
    const particles::ParticleState* state = PcState(e);
    return state == nullptr ? Value() : Value::FromText(state->gpu_emitters > 0 ? "gpu" : "cpu");
}

// ------------------------------------------------------------------ the merge

template <class T> bool PcRead(Span<const u8> payload, T* out)
{
    if (payload.Size() != sizeof(T))
    {
        return false;
    }
    MemCopy(out, payload.Data(), sizeof(T));
    return true;
}

bool PcControl(MergeContext& context, ecs::Entity target, particles::ParticleCommand command, u32 count)
{
    if (!context.World()->Has<particles::ParticleEmitter>(target))
    {
        return false;
    }
    particles::ParticleControl control;
    particles::ParticleControl* had = context.World()->Get<particles::ParticleControl>(target);
    if (had != nullptr)
    {
        control = *had;
    }
    // Bursts of one tick add up, beside a play or a stop; of those the last in the merge order stands.
    if (command == particles::ParticleCommand::Burst)
    {
        control.count = control.count > kMaxScriptBurst - count ? kMaxScriptBurst : control.count + count;
    }
    if (command != particles::ParticleCommand::Burst || control.command == particles::ParticleCommand::None)
    {
        control.command = command;
    }
    if (had == nullptr)
    {
        return context.World()->Add(target, control) == ecs::Status::Ok;
    }
    *had = control;
    return true;
}

bool ApplyPlay(MergeContext& context, ecs::Entity target, Span<const u8>)
{
    return PcControl(context, target, particles::ParticleCommand::Play, 0);
}

bool ApplyStop(MergeContext& context, ecs::Entity target, Span<const u8>)
{
    return PcControl(context, target, particles::ParticleCommand::Stop, 0);
}

bool ApplyBurst(MergeContext& context, ecs::Entity target, Span<const u8> payload)
{
    u32 count = 0;
    return PcRead(payload, &count) && PcControl(context, target, particles::ParticleCommand::Burst, count);
}

bool ApplySpawnAt(MergeContext& context, ecs::Entity placeholder, Span<const u8> payload)
{
    SpawnPayload p;
    if (!PcRead(payload, &p))
    {
        return false;
    }
    ecs::LocalTransform at;
    at.position = Vec3d(p.position[0], p.position[1], p.position[2]);
    at.rotation = Quaternion(p.rotation[0], p.rotation[1], p.rotation[2], p.rotation[3]);
    const ecs::Entity made = ecs::CreateTransformEntity(*context.World(), at);
    if (!made.IsValid())
    {
        return false;
    }
    particles::ParticleEmitter emitter;
    emitter.asset = p.asset;
    emitter.remove_when_done = true;
    if (context.World()->Add(made, emitter) != ecs::Status::Ok)
    {
        return false;
    }
    context.Bind(placeholder, made);
    return true;
}

bool ApplySetParameter(MergeContext& context, ecs::Entity target, Span<const u8> payload)
{
    ParameterPayload p;
    particles::ParticleEmitter* e = PcRead(payload, &p) ? context.World()->Get<particles::ParticleEmitter>(target)
                                                        : nullptr;
    if (e == nullptr || p.parameter >= sizeof(kParameters) / sizeof(kParameters[0]))
    {
        return false;
    }
    e->*kParameters[p.parameter].field = p.value;
    return true;
}

u32 ParameterKey(Span<const u8> payload)
{
    ParameterPayload p;
    return PcRead(payload, &p) ? p.parameter : 0;
}

}  // namespace

bool RegisterParticleCommandKinds(CommandKindTable* kinds)
{
    bool ok = true;
    ok &= kinds->Register(kCommandParticlePlay,
                          CommandKind{"particles.play", &ApplyPlay, false, true, false, nullptr, kCommandParticlePlay});
    ok &= kinds->Register(kCommandParticleStop,
                          CommandKind{"particles.stop", &ApplyStop, false, true, false, nullptr, kCommandParticlePlay});
    ok &= kinds->Register(kCommandParticleBurst, CommandKind{"particles.burst", &ApplyBurst});
    ok &= kinds->Register(kCommandParticleSpawnAt, CommandKind{"particles.spawn_at", &ApplySpawnAt, true});
    ok &= kinds->Register(kCommandParticleSetParameter, CommandKind{"particles.set_parameter", &ApplySetParameter,
                                                                    false, true, false, &ParameterKey});
    return ok;
}

bool RegisterParticleBindings(script::BindingRegistry* registry)
{
    bool ok = true;
    ok &= registry->Add<&ParticlesPlay>("particles", "play", ThreadRule::WorldWrite, "e",
                                        "Plays the effect of `e` (a one-shot from its beginning).");
    ok &= registry->Add<&ParticlesStop>("particles", "stop", ThreadRule::WorldWrite, "e",
                                        "Stops the effect of `e` spawning; its particles live out their time.");
    ok &= registry->Add<&ParticlesBurst>("particles", "burst", ThreadRule::WorldWrite, "e, count",
                                         "Spawns `count` (1 to 10000) more particles in every emitter of the effect of "
                                         "`e` that has a schedule; the bursts of one tick add up.");
    ok &= registry->Add<&ParticlesSpawnAt>(
        "particles", "spawn_at", ThreadRule::WorldWrite, "name, position, rotation",
        "Spawns the effect called `name` at `position` with `rotation` (nil or a quaternion) and returns its entity, "
        "which plays the effect once (a looping one runs a single cycle) and is destroyed when it has finished. One entity may spawn "
        "a limited number per tick.");
    ok &= registry->Add<&ParticlesSetParameter>(
        "particles", "set_parameter", ThreadRule::WorldWrite, "e, name, value",
        "Sets a parameter of the effect of `e`: scale, time_scale, kill_delay, lod_near, lod_far, lod_rate or "
        "cull_distance, within its range. A new scale rebuilds the particles, keeping the age and whether it plays.");
    ok &= registry->Add<&ParticlesLiveCount>("particles", "live_count", ThreadRule::WorldRead, "e",
                                             "Returns how many particles the effect of `e` had at the last update (an "
                                             "upper bound on the GPU), or nil.");
    ok &= registry->Add<&ParticlesSimulator>("particles", "simulator", ThreadRule::WorldRead, "e",
                                             "Returns 'gpu' or 'cpu', whichever the effect of `e` ran on at the last "
                                             "update, or nil.");
    return ok;
}

}  // namespace vse::script_particles
