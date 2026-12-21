#include "particles/particle_components.h"

#include "storage/field.h"

namespace vse::particles
{

bool RegisterParticleComponents(storage::ComponentRegistry* registry)
{
    using storage::Field;
    using storage::FieldOptions;
    bool ok = true;
    ok &= registry
              ->Register<ParticleEmitter>(
                  {.id = kParticleEmitterId,
                   .name = "particle_emitter",
                   .fields = {Field<&ParticleEmitter::asset>(
                                  "asset", FieldOptions::Reference(storage::ResourceTag('P', 'R', 'T', 'C'), true)),
                              Field<&ParticleEmitter::seed>("seed"), Field<&ParticleEmitter::priority>("priority"),
                              Field<&ParticleEmitter::remove_when_done>("remove_when_done"),
                              Field<&ParticleEmitter::play_on_start>("play_on_start"),
                              Field<&ParticleEmitter::stop_mode>("stop_mode", FieldOptions::Enum(0, 1)),
                              Field<&ParticleEmitter::offscreen>("offscreen", FieldOptions::Enum(0, 3)),
                              Field<&ParticleEmitter::scale>("scale"),
                              Field<&ParticleEmitter::time_scale>("time_scale"),
                              Field<&ParticleEmitter::kill_delay>("kill_delay"),
                              Field<&ParticleEmitter::lod_near>("lod_near"),
                              Field<&ParticleEmitter::lod_far>("lod_far"),
                              Field<&ParticleEmitter::lod_rate>("lod_rate"),
                              Field<&ParticleEmitter::cull_distance>("cull_distance"),
                              Field<&ParticleEmitter::playing>("playing"), Field<&ParticleEmitter::age>("age")}})
              .Ok();
    ok &= registry
              ->Register<ParticleControl>(
                  {.id = kParticleControlId,
                   .name = "particle_control",
                   .fields = {Field<&ParticleControl::command>("command", FieldOptions::Enum(0, 3)),
                              Field<&ParticleControl::count>("count")}})
              .Ok();
    ok &= registry
              ->Register<ParticleState>(
                  {.id = kParticleStateId, .name = "particle_state", .flags = storage::kComponentDerived})
              .Ok();
    ok &= registry
              ->Register<ParticleBounds>(
                  {.id = kParticleBoundsId, .name = "particle_bounds", .flags = storage::kComponentDerived})
              .Ok();
    return ok;
}

namespace
{

struct PcParameter
{
    const char* name;
    f32 ParticleEmitter::* field;
    f32 low;
    f32 high;
};

constexpr PcParameter kPcParameters[kParticleParameterCount] = {
    {"scale", &ParticleEmitter::scale, 0.01f, 100.0f},
    {"time_scale", &ParticleEmitter::time_scale, 0.0f, 100.0f},
    {"kill_delay", &ParticleEmitter::kill_delay, 0.0f, 3600.0f},
    {"lod_near", &ParticleEmitter::lod_near, 0.0f, 100000.0f},
    {"lod_far", &ParticleEmitter::lod_far, 0.0f, 100000.0f},
    {"lod_rate", &ParticleEmitter::lod_rate, 0.0f, 1.0f},
    {"cull_distance", &ParticleEmitter::cull_distance, 0.0f, 100000.0f},
};

}  // namespace

const char* ParticleParameterName(u32 parameter)
{
    return parameter < kParticleParameterCount ? kPcParameters[parameter].name : nullptr;
}

bool SetParticleParameter(ParticleEmitter* emitter, u32 parameter, f64 value)
{
    if (parameter >= kParticleParameterCount)
    {
        return false;
    }
    const PcParameter& p = kPcParameters[parameter];
    if (!(value >= static_cast<f64>(p.low) && value <= static_cast<f64>(p.high)))
    {
        return false;
    }
    emitter->*p.field = static_cast<f32>(value);
    return true;
}

void AddParticleCommand(ParticleControl* control, ParticleCommand command, u32 count, u32 limit)
{
    if (command == ParticleCommand::Burst)
    {
        control->count = control->count > limit || count > limit - control->count ? limit : control->count + count;
    }
    if (command != ParticleCommand::Burst || control->command == ParticleCommand::None)
    {
        control->command = command;
    }
}

}  // namespace vse::particles
