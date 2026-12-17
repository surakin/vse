#pragma once

//! The navigation of a world for the C API: a mesh loaded from a blob, the agents on it and their events.

#include "containers/unique_ptr.h"
#include "containers/vector.h"
#include "ecs/world.h"
#include "engine/engine_c.h"
#include "navigation/nav_mesh.h"
#include "navigation/nav_system.h"
#include "types.h"

namespace vse::engine_c
{

struct WorldObject;

/// What a world holds of navigation: the mesh, the system that walks the agents and the events not yet polled.
///
/// - Thread-safety: thread-compatible; the runtime's world mutex guards it.
/// - Ownership: owns the mesh and the system (which borrows the mesh).
struct NavWorld
{
    nav::NavMesh mesh;                 ///< The loaded mesh.
    UniquePtr<nav::NavSystem> system;  ///< Walks the agents; runs on the calling thread (no scheduler).
    Vector<nav::NavEvent> events;      ///< Events not yet polled, oldest first (at most `kNavMaxEvents`).
};

/// The most events a world keeps for `nav_poll_events`.
inline constexpr u32 kNavMaxEvents = 4096;

/// Runs the world's agents for one frame and keeps their events; does nothing for a world with no mesh.
///
/// - Param object: the world; the runtime's world mutex is held.
/// - Param dt: the frame's time in seconds.
/// - Fails: never.
void NavTickWorld(WorldObject& object, f64 dt);

/// See `engine_api.nav_load`.
engine_status NavLoadFn(engine_handle world, const void* blob, size_t size);
/// See `engine_api.nav_unload`.
engine_status NavUnloadFn(engine_handle world);
/// See `engine_api.nav_find_path`.
engine_status NavFindPathFn(engine_handle world, const engine_nav_query* query, float* out_points, u32 capacity,
                            u32* out_count, int* out_partial);
/// See `engine_api.nav_nearest_point`.
engine_status NavNearestPointFn(engine_handle world, const engine_nav_query* query, const float* half_extents,
                                float* out_point, int* out_found);
/// See `engine_api.nav_raycast`.
engine_status NavRaycastFn(engine_handle world, const engine_nav_query* query, float* out_point, float* out_fraction,
                           int* out_hit);
/// See `engine_api.nav_add_agent`.
engine_status NavAddAgentFn(engine_handle world, u64 key, const engine_nav_agent* agent);
/// See `engine_api.nav_remove_agent`.
engine_status NavRemoveAgentFn(engine_handle world, u64 key);
/// See `engine_api.nav_set_goal`.
engine_status NavSetGoalFn(engine_handle world, u64 key, const float* point);
/// See `engine_api.nav_clear_goal`.
engine_status NavClearGoalFn(engine_handle world, u64 key);
/// See `engine_api.nav_get_agent`.
engine_status NavGetAgentFn(engine_handle world, u64 key, engine_nav_agent_state* out);
/// See `engine_api.nav_poll_events`.
engine_status NavPollEventsFn(engine_handle world, engine_nav_event* out, u32 capacity, u32* out_count,
                              u32* out_remaining);
/// See `engine_api.nav_state_hash`.
engine_status NavStateHashFn(engine_handle world, u64* out_hash);

}  // namespace vse::engine_c
