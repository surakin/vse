#pragma once
// What the game and its scripts tell each other about an actor: two components on the body's entity.
#include "math/vector.h"
#include "storage/component_registry.h"
#include "types.h"

namespace game
{

// `game_body`: written by the game after every tick, for the scripts to read.
struct ActorBody
{
    vse::f32 yaw = 0.0f;  // which way it faces: forward is (sin yaw, 0, cos yaw)
    vse::i32 health = 0;
};

// What an enemy is doing, as `EnemyMind::state` says it.
enum class EnemyState : vse::i32
{
    Patrol,
    Notice,
    Chase,
    Attack,
    Cover,
};

// `game_mind`: written by an enemy's script, read by the game.
struct EnemyMind
{
    vse::Vec3 look = vse::Vec3(0.0f, 0.0f, 0.0f);  // the point it turns toward while `looking`
    bool looking = false;
    bool aware = false;                           // it has seen or heard something
    vse::i32 state = 0;                           // an `EnemyState`
    vse::i32 windups = 0;                         // one more as each attack begins to be seen
    vse::i32 attacks = 0;                         // one more as each attack is made
    vse::Vec3 aim = vse::Vec3(0.0f, 0.0f, 0.0f);  // where it attacks
};

inline constexpr vse::u32 kActorBodyId = 1000;
inline constexpr vse::u32 kEnemyMindId = 1001;

bool RegisterActorComponents(vse::storage::ComponentRegistry* registry);

}  // namespace game
