// The weapons' rules. See combat.h.
#include "combat.h"

namespace game
{

const WeaponSpec& SpecOf(Weapon weapon)
{
    static constexpr WeaponSpec kRifle{34, 20, 12, 72, 0.0f, 60.0f, 0};
    static constexpr WeaponSpec kRepeater{12, 8, 30, 90, 18.0f, 40.0f, 120};
    return weapon == Weapon::Rifle ? kRifle : kRepeater;
}

void Arsenal::Give(Weapon weapon, u32 reserve)
{
    const u32 i = static_cast<u32>(weapon);
    if (has_[i])
    {
        static_cast<void>(AddAmmunition(weapon, reserve));
        return;
    }
    has_[i] = true;
    magazine_[i] = SpecOf(weapon).magazine;
    static_cast<void>(AddAmmunition(weapon, reserve));  // what was found before it is kept
    current_ = weapon;
    reloading_ = 0;
    cooldown_ = 0;
}

bool Arsenal::AddAmmunition(Weapon weapon, u32 count)
{
    const u32 most = SpecOf(weapon).most;
    u32& reserve = reserve_[static_cast<u32>(weapon)];
    if (reserve == kUnlimited || reserve >= most)
    {
        return false;
    }
    reserve = count >= most - reserve ? most : reserve + count;
    return true;
}

bool Arsenal::Tick(u32 select, bool fire, bool reload)
{
    if (select >= 1 && select <= kWeapons && has_[select - 1] && static_cast<u32>(current_) != select - 1)
    {
        current_ = static_cast<Weapon>(select - 1);
        reloading_ = 0;  // a reload cut short is lost
    }
    if (cooldown_ != 0)
    {
        --cooldown_;
    }
    const u32 i = static_cast<u32>(current_);
    const WeaponSpec& spec = SpecOf(current_);
    if (reloading_ != 0)
    {
        if (--reloading_ == 0)
        {
            const u32 wanted = spec.magazine - magazine_[i];
            const u32 taken = reserve_[i] == kUnlimited || reserve_[i] >= wanted ? wanted : reserve_[i];
            magazine_[i] += taken;
            reserve_[i] -= reserve_[i] == kUnlimited ? 0 : taken;
        }
        return false;
    }
    if ((reload || magazine_[i] == 0) && magazine_[i] < spec.magazine && reserve_[i] != 0)
    {
        reloading_ = spec.reload;
        return false;
    }
    if (!fire || cooldown_ != 0 || magazine_[i] == 0)
    {
        return false;
    }
    --magazine_[i];
    cooldown_ = spec.interval;
    return true;
}

}  // namespace game
