#pragma once

// The night scene's simulation, without a window or a device: the effects on entities of an ECS world, the particle
// system that plays them, the planes and the physics height field they collide with, the bouncing ball.

#include "asset/memory_backend.h"
#include "asset/resource_manager.h"
#include "containers/unique_ptr.h"
#include "ecs/world.h"
#include "jobs/scheduler.h"
#include "math/vector.h"
#include "particles/particles.h"
#include "particles_physics/physics_collision.h"
#include "physics/world.h"
#include "types.h"

namespace particles_demo
{

using namespace vse;

inline constexpr f32 kStepSeconds = 1.0f / 60.0f;
inline constexpr f32 kMoundRadius = 3.0f;
inline constexpr f32 kMoundHeight = 1.2f;
inline constexpr f32 kBallRadius = 0.25f;

/// Where the mound stands.
Vec3 MoundCentre();

struct WorldOptions
{
    particles::SimulationChoice simulation = particles::SimulationChoice::Auto;
    bool impact = false;  // the ball, and the sparks where it hits
};

class DemoWorld
{
public:
    DemoWorld() = default;
    DemoWorld(const DemoWorld&) = delete;
    DemoWorld& operator=(const DemoWorld&) = delete;

    /// Loads the effects and places them. `gpu` may be null (then every emitter runs on the CPU); it must outlive the
    /// world and be given here, before the first step.
    bool Build(const WorldOptions& options, jobs::Scheduler* scheduler, particles::ParticleGpuBackend* gpu);

    /// One step of 1/60 s.
    void Step();

    void SetSimulation(particles::SimulationChoice choice);
    particles::SimulationChoice Simulation() const { return config_.simulation; }

    particles::ParticleWorld& Particles() { return *particles_; }
    particles::ParticleSystem& System() { return *system_; }
    Vec3 Ball() const { return ball_; }
    bool Impact() const { return impact_; }
    u32 Impacts() const { return impacts_; }
    const char* Error() const { return error_; }

private:
    bool Fail(const char* what);
    bool LoadEffect(const char* name, u64* id);
    ecs::Entity Place(u64 asset, const Vec3& at);
    void MoveTo(ecs::Entity entity, const Vec3& at);

    const char* error_ = "";
    asset::TypeRegistry types_;
    UniquePtr<asset::HostMemoryBackend> backend_;
    UniquePtr<asset::ResourceManager> manager_;
    particles::AnalyticCollision planes_;
    physics::PhysicsWorld physics_;
    UniquePtr<particles_physics::PhysicsCollision> collision_;
    particles::ParticleConfig config_;
    UniquePtr<particles::ParticleWorld> particles_;
    UniquePtr<particles::ParticleSystem> system_;
    ecs::World entities_;
    ecs::Entity sparks_;
    bool impact_ = false;
    Vec3 ball_ = Vec3(-3.0f, 3.0f, 2.0f);
    f32 ball_speed_ = 0.0f;
    u32 impacts_ = 0;
};

}  // namespace particles_demo
