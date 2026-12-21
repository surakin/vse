#pragma once

//! The particle effects of a world for the C API: the particle world and the system that drives it from the entities,
//! the events not yet polled and, while one surface shows the world, its GPU simulator.

#include "containers/shared_ptr.h"
#include "containers/span.h"
#include "containers/unique_ptr.h"
#include "containers/vector.h"
#include "ecs/world.h"
#include "engine/engine_c.h"
#include "particles/particle_system.h"
#include "particles/particle_world.h"
#include "particles_render/gpu_world_backend.h"
#include "rhi/device.h"
#include "sync/mutex.h"
#include "types.h"

namespace vse::engine_c
{

struct WorldObject;

/// The most events a world keeps for `particles_poll_events`.
inline constexpr u32 kParticleMaxEvents = 4096;

/// What a world holds of particles. The world and a surface that simulates it share it.
///
/// - Thread-safety: the runtime's world mutex guards the frame and the C API calls; a surface is destroyed or rebound
///   without it, so what a detach changes is also guarded by the host's own `mutex` (taken after the others).
/// - Ownership: owns the particle world, the system and the GPU simulator; borrows the resource manager until
///   `Shutdown`.
class ParticleHost
{
public:
    /// Makes a host whose effects are loaded by `manager`.
    ///
    /// - Param manager: a manager with the particle loader; it must outlive `Shutdown`.
    /// - Param config: the engine's particle settings.
    ParticleHost(asset::ResourceManager* manager, const particles::ParticleConfig& config);
    ~ParticleHost() { Shutdown(); }
    ParticleHost(const ParticleHost&) = delete;
    ParticleHost& operator=(const ParticleHost&) = delete;

    /// Ends the effects: the world is going.
    void Shutdown();

    /// Runs one frame of the effects and keeps their events.
    void Tick(ecs::World& world, f64 dt);

    /// Puts the simulation on `device` when the settings allow and it can; detaches from another device first.
    void Attach(rhi::Device* device);

    /// Takes the simulation back to the CPU, when it is on `device` (null: on any).
    void Detach(rhi::Device* device);

    /// Gives the camera that culling and level of detail are about from the next frame on: the one surface's.
    void SetView(const Frustum& frustum, const Vec3& eye);
    /// Forgets the camera: everything is in sight and near.
    void ClearView();

    /// The particle world, or null after `Shutdown`.
    particles::ParticleWorld* Effects() { return effects_.Get(); }
    /// The system, or null after `Shutdown`.
    particles::ParticleSystem* System() { return system_.Get(); }
    /// The emitters in sight after the last tick.
    Span<const particles::ParticleInstance> Visible() const;
    /// The GPU simulator when it is on `device`, else null.
    particles_render::GpuWorldBackend* Backend(rhi::Device* device)
    {
        return device != nullptr && device == device_ ? gpu_.Get() : nullptr;
    }
    /// Sets where the effects are simulated.
    void SetSimulation(particles::SimulationChoice choice);

    Mutex mutex;  ///< Held by a caller that reads `Effects`; the methods that change it take it themselves.

    Vector<engine_particle_event> events;  ///< Events not yet polled, oldest first (at most `kParticleMaxEvents`).

private:
    void Keep(const engine_particle_event& event);
    void DetachLocked();

    particles::ParticleConfig config_;
    UniquePtr<particles::ParticleWorld> effects_;
    UniquePtr<particles::ParticleSystem> system_;  // over `effects_`
    UniquePtr<particles_render::GpuWorldBackend> gpu_;
    rhi::Device* device_ = nullptr;   // of `gpu_`
    rhi::Device* refused_ = nullptr;  // a device whose simulator could not be set up, not tried again
};

/// The shared pointer to a world's particles.
using ParticleHostPtr = SharedPtr<ParticleHost>;

/// Runs the world's effects for one frame; does nothing for a world that never had one.
///
/// - Param object: the world; the runtime's world mutex is held.
/// - Param dt: the frame's time in seconds.
/// - Fails: never.
void ParticleTickWorld(WorldObject& object, f64 dt);

/// See `engine_api.particles_load`.
engine_status ParticlesLoadFn(engine_handle world, const engine_particle_effect* effect, u64* out_key);
/// See `engine_api.particles_unload`.
engine_status ParticlesUnloadFn(engine_handle world, u64 key);
/// See `engine_api.particles_play`.
engine_status ParticlesPlayFn(engine_handle world, u64 key);
/// See `engine_api.particles_stop`.
engine_status ParticlesStopFn(engine_handle world, u64 key);
/// See `engine_api.particles_burst`.
engine_status ParticlesBurstFn(engine_handle world, u64 key, u32 count);
/// See `engine_api.particles_set_transform`.
engine_status ParticlesSetTransformFn(engine_handle world, u64 key, const double* position, const float* rotation);
/// See `engine_api.particles_set_parameter`.
engine_status ParticlesSetParameterFn(engine_handle world, u64 key, u32 parameter, float value);
/// See `engine_api.particles_get_state`.
engine_status ParticlesGetStateFn(engine_handle world, u64 key, engine_particle_state* out);
/// See `engine_api.particles_get_particles`.
engine_status ParticlesGetParticlesFn(engine_handle world, u64 key, engine_particle* out, u32 capacity, u32* out_count);
/// See `engine_api.particles_poll_events`.
engine_status ParticlesPollEventsFn(engine_handle world, engine_particle_event* out, u32 capacity, u32* out_count,
                                    u32* out_remaining);
/// See `engine_api.particles_set_simulation`.
engine_status ParticlesSetSimulationFn(engine_handle world, u32 simulation);
/// See `engine_api.particles_state_hash`.
engine_status ParticlesStateHashFn(engine_handle world, u64* out_hash);

}  // namespace vse::engine_c
