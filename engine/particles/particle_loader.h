#pragma once

//! Loading an effect through the resource manager: a load by asset id gives the checked effect.
//!
//! The textures and meshes the effect names are loaded first, by the manager's closure rules, with no silent fallback.

#include "asset/resource_manager.h"
#include "particles/particle_blob.h"

namespace vse::asset
{

/// A particle effect is loaded as a [[particles::ParticleBlobView]] over the manager's buffer.
///
/// - Thread-safety: thread-safe, a compile-time constant.
template <> struct ResourceTraits<particles::ParticleBlobView>
{
    static constexpr ResourceType kType = types::kParticles;                         ///< `PRTC`.
    static constexpr u32 kKind = ResourceType::FromChars('v', 'P', 'R', 'T').Tag();  ///< The code of the C++ type.
};

}  // namespace vse::asset

namespace vse::particles
{

/// Registers the loader of particle effects with a manager.
///
/// - Param manager: the manager; not null; a later registration for the type replaces this one.
/// - Ownership: the manager keeps the loader; nothing is borrowed.
/// - Fails: never.
void RegisterParticleLoader(asset::ResourceManager* manager);

}  // namespace vse::particles
