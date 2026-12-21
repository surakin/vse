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

}  // namespace vse::particles
