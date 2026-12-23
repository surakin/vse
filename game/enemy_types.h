#pragma once
// The three kinds of enemy, described as data: what the game needs of one, and what its script is told.
#include "types.h"

namespace game
{

enum class EnemyAttack : vse::u8
{
    Ray,    // hits at once what it was aimed at when the wind-up began
    Melee,  // hits the player within reach
    Shot,   // a projectile that flies to where the player is
};

struct EnemyType
{
    const char* name;
    const char* prefab;
    vse::i32 health;
    vse::f32 speed;  // metres per second

    // Senses: how far and how wide it sees, how far it hears a shot, how long it attends to what it noticed, and how
    // long it takes to act on it.
    vse::f32 sight;
    vse::f32 half_angle;  // degrees either side of ahead
    vse::f32 hearing;
    vse::f32 memory;    // seconds
    vse::f32 reaction;  // seconds

    EnemyAttack attack;
    vse::f32 range;     // metres it attacks from
    vse::f32 windup;    // seconds, seen before each attack
    vse::f32 cooldown;  // seconds after it
    vse::i32 damage;
    vse::f32 shot_speed;  // of a `Shot`

    const char* hurt;  // what it does when hit: "advance", "rush" or "cover"
};

// In the order of `EnemyKind`.
inline constexpr EnemyType kEnemyTypes[3] = {
    {"drone", "/prefabs/enemy_drone", 100, 1.6f, 18.0f, 55.0f, 25.0f, 5.0f, 0.5f, EnemyAttack::Ray, 12.0f, 0.8f, 1.2f,
     15, 0.0f, "advance"},
    {"skitterer", "/prefabs/enemy_skitterer", 60, 3.8f, 10.0f, 65.0f, 40.0f, 4.0f, 0.2f, EnemyAttack::Melee, 1.4f,
     0.25f, 0.7f, 10, 0.0f, "rush"},
    {"trooper", "/prefabs/enemy_trooper", 120, 2.6f, 22.0f, 60.0f, 30.0f, 6.0f, 0.4f, EnemyAttack::Shot, 14.0f, 0.3f,
     0.8f, 8, 14.0f, "cover"},
};

}  // namespace game
