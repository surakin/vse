#pragma once
// A game world a test runs and looks at.
#include "game_rig.h"
#include "lang/scalar.h"
#include "math/vector.h"
#include "script/script_runtime.h"

namespace game_test
{

using namespace vse;

inline constexpr u64 kEnemyTickNanos = 16'666'667;
inline constexpr f64 kEnemyDt = 1.0 / 60.0;

struct Watch : GameRig
{
    void Run(const game::PlayerControls& controls, u32 count, jobs::Scheduler* scheduler = nullptr)
    {
        for (u32 i = 0; i < count; ++i)
        {
            ++ticks;
            world.Tick(controls, kEnemyDt, kEnemyTickNanos, scheduler);
            world.Sync(1.0f);
        }
    }

    // The enemy that stands nearest to (x, z).
    u32 Near(f32 x, f32 z) const
    {
        u32 best = 0;
        f32 least = 1.0e9f;
        for (u32 i = 0; i < world.Enemies(); ++i)
        {
            const Vec3 at = world.EnemyPosition(i);
            const f32 far = (at.x - x) * (at.x - x) + (at.z - z) * (at.z - z);
            if (far < least)
            {
                best = i;
                least = far;
            }
        }
        return best;
    }

    // How far its facing is from the direction of `point`, in radians.
    f32 TurnedFrom(u32 enemy, const Vec3& point) const
    {
        const Vec3 at = world.EnemyPosition(enemy);
        const f32 turn = Atan2(point.x - at.x, point.z - at.z) - world.EnemyYaw(enemy);
        return Abs(Atan2(Sin(turn), Cos(turn)));
    }

    bool NoScriptFailed() { return world.Scripts().RecentErrors().Empty(); }

    // Runs until the enemy does `state`, `most` ticks at the longest.
    bool Until(u32 enemy, game::EnemyState state, u32 most)
    {
        for (u32 i = 0; i < most && world.EnemyDoing(enemy) != state; ++i)
        {
            Run(game::PlayerControls(), 1);
        }
        return world.EnemyDoing(enemy) == state;
    }

    bool Cued(game::Cue::Kind kind)
    {
        Vector<game::Cue> cues;
        world.TakeCues(&cues);
        for (const game::Cue& cue : cues)
        {
            if (cue.kind == kind)
            {
                return true;
            }
        }
        return false;
    }

    f32 From(u32 enemy, const Vec3& point) const
    {
        const Vec3 away = world.EnemyPosition(enemy) - point;
        return Sqrt(away.x * away.x + away.z * away.z);
    }
};

}  // namespace game_test

using game_test::kEnemyDt;
using game_test::kEnemyTickNanos;
using game_test::Watch;
