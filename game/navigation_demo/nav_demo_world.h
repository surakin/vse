// The navigation demonstration level and its simulation: stairs, a ramp at the slope limit, a bridge over open ground
// (two layers), water, a door and a crate that are obstacles, a gap with a jump link, a crowd of 200 crossing a plaza
// in two rings and a few walkers that cross the door. The scene is built in code and baked with the module's own bake;
// it holds no renderer or window object, so a test and the bench run it as it is.
#pragma once

#include "containers/vector.h"
#include "ecs/world.h"
#include "jobs/scheduler.h"
#include "containers/unique_ptr.h"
#include "navigation/nav_cache.h"
#include "navigation/nav_components.h"
#include "navigation/nav_mesh.h"
#include "navigation/nav_system.h"
#include "types.h"

namespace vse::nav_demo
{

/// The level's side in metres.
inline constexpr f32 kLevelSide = 80.0f;

/// An agent as the picture draws it.
///
/// - Thread-safety: thread-compatible plain data.
struct DemoAgent
{
    nav::CrowdAgentView view;  ///< Where it is and what it does.
    bool walker = false;       ///< One of the walkers that cross the door and the stairs (not of the plaza crowd).
};

/// The demonstration world.
///
/// - Thread-safety: thread-compatible; one thread steps it.
/// - Ownership: owns everything it makes.
class DemoWorld
{
public:
    /// Bakes the level and makes the agents.
    ///
    /// - Param threads: the scheduler's participants (1 to 16).
    /// - Param ring_agents: the agents of the plaza crowd (0 to 1000).
    /// - Fails: aborts when the level does not bake (a defect, not an input).
    DemoWorld(usize threads, u32 ring_agents);
    /// The same, on a program's scheduler: a program has one job system.
    ///
    /// - Param scheduler: borrowed; it outlives the world.
    /// - Param ring_agents: as above.
    /// - Fails: as above.
    DemoWorld(jobs::Scheduler& scheduler, u32 ring_agents);
    DemoWorld(const DemoWorld&) = delete;
    DemoWorld& operator=(const DemoWorld&) = delete;

    /// Runs one fixed step; the door, the crate and the walkers' goals change at fixed frames.
    ///
    /// - Fails: never.
    void Step();
    /// Returns a hash of the navigation state and the mesh revision.
    ///
    /// - Fails: never.
    u64 Hash() const;
    /// Returns the number of the next frame.
    ///
    /// - Fails: never.
    u32 Frame() const { return frame_; }
    /// Returns the number of agents in the system.
    ///
    /// - Fails: never.
    u32 AgentCount() const { return system_->AgentCount(); }
    /// Returns how many agents are in a state.
    ///
    /// - Param state: the state to count.
    /// - Fails: never.
    u32 CountState(nav::CrowdState state);
    /// Returns the loaded mesh.
    ///
    /// - Fails: never.
    const nav::NavMesh& Mesh() const { return mesh_; }
    /// Returns the level's triangles, the geometry the mesh was baked from.
    ///
    /// - Fails: never.
    const nav::TriangleSet& Level() const { return set_; }
    /// Returns the agents as they are now, in the order they were made (the plaza crowd, then the walkers).
    ///
    /// - Param out: receives one entry per agent (cleared first).
    /// - Fails: an agent the crowd does not hold is left out.
    void Agents(Vector<DemoAgent>* out) const;
    /// Returns whether the door is shut now.
    ///
    /// - Fails: never.
    bool DoorShut() const { return door_shut_; }
    /// Returns where the door's obstacle stands (meaningful while it is shut); its radius is 2.5 m.
    ///
    /// - Fails: never.
    static Vec3 DoorPlace() { return Vec3(34.5f, 1.0f, 30.0f); }
    /// Returns the crate's place now.
    ///
    /// - Fails: never.
    Vec3 CratePlace() const;
    /// Returns how many tiles the bake made.
    ///
    /// - Fails: never.
    u32 TileCount() const { return mesh_.TileCount(); }
    /// Returns the seconds the bake took.
    ///
    /// - Fails: never.
    f64 BakeSeconds() const { return bake_seconds_; }

private:
    void Build(u32 ring_agents);
    void AddWalkers();
    void AddRing(u32 count);

    UniquePtr<jobs::Scheduler> own_;  // null when the scheduler is the program's
    jobs::Scheduler& scheduler_;
    nav::TileGrid grid_;
    nav::TriangleSet set_;
    nav::TileBins bins_;
    nav::AgentType agent_;
    Vector<nav::AreaVolume> volumes_;
    nav::NavMesh mesh_;
    UniquePtr<nav::TileCache> cache_;
    ecs::World world_;
    UniquePtr<nav::NavSystem> system_;
    Vector<ecs::Entity> walkers_;
    Vector<Vec3> walker_start_;
    Vector<Vec3> walker_goal_;
    bool walkers_home_ = false;
    Vector<ecs::Entity> agents_;
    u32 ring_count_ = 0;
    ecs::Entity door_;
    ecs::Entity crate_;
    bool door_shut_ = false;
    u32 frame_ = 0;
    f64 bake_seconds_ = 0.0;
};

}  // namespace vse::nav_demo
