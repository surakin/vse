#pragma once

//! Hands navigation's wishes to physics character controllers: an agent whose `NavAgent::drive` is `Controller` is
//! moved by its character, not by the navigation system. This is the one place that names the navigation system and the
//! character set together.

#include "ecs/world.h"
#include "navigation/nav_components.h"
#include "physics/character_set.h"
#include "physics/world.h"
#include "types.h"

namespace vse::nav_physics
{

/// Feeds the characters of controller-driven agents and copies their positions back to the entities.
///
/// For every entity with a `NavAgent` whose drive is `Controller`, a `NavAgentState` and a character in `characters`,
/// the character's wish becomes the agent's desired velocity (`CharacterSet::SetMove`), and the entity's
/// `LocalTransform` position becomes where the character stands now (the feet: the capsule's centre lowered by half its
/// height), which `NavSystem` follows on its next update. Call it after `NavSystem::Update` and before the physics
/// step. An agent with no character is left alone.
///
/// - Param world: the ECS world; not iterated by the caller.
/// - Param characters: the characters of `physics`.
/// - Param physics: the physics world the characters live in.
/// - Returns: the number of agents handled.
/// - Ownership: borrows both worlds for the call.
/// - Aborts: called while the ECS world is being iterated.
/// - Fails: an entity that is gone, or has no character, is skipped.
u32 DriveCharacters(ecs::World& world, physics::CharacterSet* characters, const physics::PhysicsWorld& physics);

}  // namespace vse::nav_physics
