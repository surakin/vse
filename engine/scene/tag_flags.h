#pragma once

//! The render flags an entity's tags stand for, shared by the sync systems.

#include "ecs/schedule.h"
#include "renderer/render_scene.h"
#include "scene/components.h"

namespace vse::scene
{

/// Returns the `renderer::ObjectFlags` bits of an entity's [[scene::Hidden]], [[scene::NoShadow]] and
/// [[scene::ShadowOnly]] tags.
///
/// - Param context: the running system's; it must have declared that it reads `NoShadow` and `ShadowOnly`.
/// - Param entity: the entity.
/// - Param hidden: whether it has `Hidden`, which the sync systems know from their query.
/// - Returns: the bits.
/// - Fails: never.
/// - Internal: for the sync systems.
inline u32 TagFlags(ecs::SystemContext& context, ecs::Entity entity, bool hidden)
{
    return (hidden ? renderer::ObjectFlags::kHidden : 0u) |
           (context.Has<NoShadow>(entity) ? renderer::ObjectFlags::kNoShadow : 0u) |
           (context.Has<ShadowOnly>(entity) ? renderer::ObjectFlags::kShadowOnly : 0u);
}

}  // namespace vse::scene
