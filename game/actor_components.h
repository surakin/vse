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

// How far the level has got, as `GameRules::phase` says it.
enum class LevelPhase : vse::i32
{
    Explore,  // the access code is still to be taken
    Alarm,    // it is taken: the reactor can be started
    Holdout,  // it is starting
    Won,
    Lost,
};

// `game_rules`: written by the level's script, read by the game.
struct GameRules
{
    vse::i32 phase = 0;    // a `LevelPhase`
    vse::f32 left = 0.0f;  // seconds until the reactor runs, while it starts
    vse::i32 wave = 0;     // one more as each wave is to come
};

inline constexpr vse::u32 kGameRulesId = 1002;
inline constexpr vse::u32 kActorBodyId = 1000;
inline constexpr vse::u32 kEnemyMindId = 1001;

bool RegisterActorComponents(vse::storage::ComponentRegistry* registry);

}  // namespace game
