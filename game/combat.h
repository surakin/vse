#pragma once
//! The weapons' rules: what each does, and the player's magazines, reserves, reloading and rate of fire.

#include "containers/array.h"
#include "types.h"

namespace game
{

using namespace vse;

enum class Weapon : u8
{
    Rifle,     ///< Hits at once.
    Repeater,  ///< Fires projectiles that can be seen and dodged.
};

inline constexpr u32 kWeapons = 2;
/// A reserve that never runs out.
inline constexpr u32 kUnlimited = 0xFFFFFFFFu;

struct WeaponSpec
{
    i32 damage;
    u32 interval;  ///< Ticks between shots.
    u32 magazine;  ///< Shots a magazine holds.
    u32 reload;    ///< Ticks a reload takes.
    f32 speed;     ///< The projectile's, in metres a second; 0 hits at once.
    f32 range;     ///< How far a shot reaches, in metres.
    u32 most;      ///< The most shots carried besides the magazine.
};

const WeaponSpec& SpecOf(Weapon weapon);

/// The player's weapons, counted in simulation ticks.
class Arsenal
{
public:
    bool Has(Weapon weapon) const { return has_[static_cast<u32>(weapon)]; }
    Weapon Current() const { return current_; }
    u32 Magazine(Weapon weapon) const { return magazine_[static_cast<u32>(weapon)]; }
    u32 Reserve(Weapon weapon) const { return reserve_[static_cast<u32>(weapon)]; }
    bool Reloading() const { return reloading_ != 0; }

    /// Gives the weapon with a full magazine and `reserve` more, and takes it in hand; one already owned only gains
    /// the ammunition.
    void Give(Weapon weapon, u32 reserve);
    /// Adds to a reserve, up to the most carried. Returns false when it is full, or the weapon's never runs out.
    bool AddAmmunition(Weapon weapon, u32 count);
    /// Ticks until the next shot may leave, and left of a reload.
    u32 Cooldown() const { return cooldown_; }
    u32 ReloadLeft() const { return reloading_; }

    /// One tick: changes weapon (`select` 1 or 2, 0 for none), reloads when asked or when the magazine is empty, and
    /// says whether a shot leaves now.
    bool Tick(u32 select, bool fire, bool reload);

private:
    Array<bool, kWeapons> has_ = {{true, false}};
    Array<u32, kWeapons> magazine_ = {{12, 0}};
    Array<u32, kWeapons> reserve_ = {{kUnlimited, 0}};
    Weapon current_ = Weapon::Rifle;
    u32 cooldown_ = 0;
    u32 reloading_ = 0;  // ticks left
};

}  // namespace game
