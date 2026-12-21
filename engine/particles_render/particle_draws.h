#pragma once

//! The draws of a particle system's visible emitters, for the particle pass.

#include "containers/span.h"
#include "containers/vector.h"
#include "particles/particle_system.h"
#include "particles_render/gpu_world_backend.h"
#include "particles_render/particle_pass.h"
#include "types.h"

namespace vse::particles_render
{

/// Gives the loaded texture and mesh an emitter of an effect names (`EmitterEntry::texture`, `mesh`); each is left null
/// when there is none.
using ParticleAssetResolver = void (*)(void* user, const particles::EmitterEntry& entry,
                                       renderer::GpuTexturePtr* texture, renderer::GpuMeshPtr* mesh);

/// Appends one `ParticleDraw` per emitter that has something to draw.
///
/// An emitter on the GPU is drawn in its ring's own order (no sort).
///
/// - Param world: the particle world the system fills.
/// - Param backend: the world's GPU simulator, or null when it has none.
/// - Param visible: `ParticleSystem::Visible()`, or any list of the world's emitters.
/// - Param resolve: finds textures and meshes, or null to draw every emitter as plain white quads.
/// - Param user: passed to `resolve`.
/// - Param out: receives the draws after what it holds; not null.
/// - Ownership: the draws borrow from the world, the backend and the system; use them in this frame only.
/// - Aborts: `out` is null.
/// - Fails: never; stale and empty emitters are left out.
void CollectParticleDraws(const particles::ParticleWorld& world, GpuWorldBackend* backend,
                          Span<const particles::ParticleInstance> visible, ParticleAssetResolver resolve, void* user,
                          Vector<ParticleDraw>* out);

}  // namespace vse::particles_render
