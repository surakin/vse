#pragma once
//! The game's world: the station, the player in it and one tick of both. It needs a device for the meshes (a null one
//! will do) and no window, so that tests drive it.

#include "animation/components.h"
#include "animation/manager_resolver.h"
#include "asset/gpu_loaders.h"
#include "asset/pak_backend.h"
#include "asset/resource_manager.h"
#include "containers/unique_ptr.h"
#include "containers/vector.h"
#include "ecs/schedule.h"
#include "ecs/world.h"
#include "jobs/scheduler.h"
#include "physics/character_set.h"
#include "renderer/camera.h"
#include "renderer/device_resources.h"
#include "renderer/material.h"
#include "renderer/render_scene.h"
#include "rhi/rhi.h"
#include "scene/level_spawner.h"
#include "scene/transform_history.h"
#include "storage/component_registry.h"
#include "storage/identity.h"
#include "string/string.h"
#include "types.h"

namespace game
{

using namespace vse;

/// What the player asks of one tick.
struct PlayerControls
{
    f32 move_x = 0.0f;  ///< East (+X), -1 to 1.
    f32 move_z = 0.0f;  ///< South (+Z), -1 to 1.
    bool sprint = false;
    bool aiming = false;  ///< Whether `aim` is a point to face.
    Vec3 aim = Vec3(0.0f, 0.0f, 0.0f);
    bool turning = false;  ///< Whether `yaw` is the way to face, over `aim`.
    f32 yaw = 0.0f;
};

/// What the player's body is doing, as drawn.
enum class Gait : u8
{
    Idle,
    Walk,
    Sprint,
};

class GameWorld
{
public:
    GameWorld() = default;
    GameWorld(const GameWorld&) = delete;
    GameWorld& operator=(const GameWorld&) = delete;
    ~GameWorld();

    /// Loads the level and the player from the pak at `pak`, with the meshes on `device`. Call once.
    ///
    /// - Returns: false when something could not be loaded; `Error()` says what.
    bool Load(StringView pak, rhi::Device* device, renderer::MaterialSystem* materials,
              const renderer::GBufferTemplates& templates, renderer::DeviceResources* resources);
    /// The device after a reset (null while there is none).
    void Rebind(rhi::Device* device);

    /// One tick of `seconds` (a whole part of a second). The result does not depend on the scheduler's thread count.
    void Tick(const PlayerControls& controls, f64 seconds, u64 nanos, jobs::Scheduler* scheduler);
    /// Mirrors the world into `Scene()`, `alpha` of the way from the tick before last to the last. `held` is the
    /// first-person camera, which the weapon is held before; null draws the player's body instead. Neither touches the
    /// simulation.
    void Sync(f32 alpha, const renderer::Camera* held = nullptr);
    /// Whether the last `Sync` drew the weapon in hand, for tests.
    bool WeaponDrawn() const;
    /// Whether it drew the player's body.
    bool BodyDrawn() const;

    const renderer::RenderScene& Scene() const { return *scene_; }
    /// The point the player's feet are on.
    Vec3 PlayerPosition() const { return position_; }
    /// The same between the last two ticks, for a camera that follows what is drawn.
    Vec3 PlayerPosition(f32 alpha) const { return previous_ + (position_ - previous_) * alpha; }
    /// Where the drawn character is: its mesh's place in the world after the last tick.
    Vec3 DrawnPosition() const;
    /// The way the drawn character faces, as `PlayerYaw`.
    f32 DrawnYaw() const;
    /// The way the player faces, radians about +Y from +Z.
    f32 PlayerYaw() const { return yaw_; }
    Gait PlayerGait() const { return gait_; }
    /// A hash of the simulation's state, equal for equal runs.
    u64 StateHash() const;
    const char* Error() const { return error_.CStr(); }

private:
    bool Fail(const char* what);
    bool SpawnColliders();
    bool SetUpPlayer();
    void Hold(const renderer::Camera* held);
    void Animate(Gait gait);
    void PrepareMeshes();

    rhi::Device* device_ = nullptr;
    String<HeapAllocator> error_{HeapAllocator::Default()};
    asset::TypeRegistry types_;
    UniquePtr<asset::PakBackend> backend_;
    UniquePtr<asset::ResourceManager> manager_;
    asset::GpuAssetContext context_;
    storage::ComponentRegistry registry_;
    storage::KeyIndex index_;
    UniquePtr<renderer::RenderScene> scene_;
    UniquePtr<ecs::World> world_;
    UniquePtr<ecs::Schedule> schedule_;
    UniquePtr<ecs::Schedule> transforms_;
    UniquePtr<physics::CharacterSet> characters_;
    UniquePtr<animation::ManagerResolver> resolver_;
    UniquePtr<animation::AnimationSystem> animation_;
    scene::TransformHistory history_;
    scene::SpawnedLevel station_;
    scene::SpawnedLevel player_prefab_;
    scene::SpawnedLevel weapon_prefab_;
    Vector<asset::Handle<asset::ClipView>> clips_;
    u64 clip_ids_[3][2] = {};  // by gait, then skin
    ecs::Entity player_;       // the physics character, at the capsule's centre
    ecs::Entity visual_;       // the drawn character's root, at the feet
    ecs::Entity skins_[2];
    ecs::Entity weapon_;           // the held weapon's root
    ecs::Entity weapon_parts_[3];  // its meshes
    bool holding_ = false;
    Vec3 position_ = Vec3(0.0f, 0.0f, 0.0f);
    Vec3 previous_ = Vec3(0.0f, 0.0f, 0.0f);
    f32 yaw_ = 3.14159265f;  // north, into the station
    Gait gait_ = Gait::Idle;
};

}  // namespace game
