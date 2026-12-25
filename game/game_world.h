#pragma once
//! The game's world: the station, the player, the enemies, what lies about and one tick of all of it. It needs a device
//! for the meshes (a null one will do) and no window, so that tests drive it.

#include "animation/components.h"
#include "animation/manager_resolver.h"
#include "asset/gpu_loaders.h"
#include "bytes/byte_writer.h"
#include "containers/span.h"
#include "asset/pak_backend.h"
#include "asset/resource_manager.h"
#include "asset/resource_table.h"
#include "combat.h"
#include "containers/array.h"
#include "containers/deque.h"
#include "containers/unique_ptr.h"
#include "actor_components.h"
#include "containers/vector.h"
#include "ecs/schedule.h"
#include "ecs/world.h"
#include "io/path.h"
#include "jobs/scheduler.h"
#include "navigation/nav_bake.h"
#include "navigation/nav_cache.h"
#include "navigation/nav_geometry.h"
#include "navigation/nav_mesh.h"
#include "navigation/nav_system.h"
#include "navigation/tile_grid.h"
#include "physics/character_set.h"
#include "renderer/camera.h"
#include "renderer/device_resources.h"
#include "renderer/material.h"
#include "renderer/render_scene.h"
#include "rhi/rhi.h"
#include "scene/level_spawner.h"
#include "scene/transform_history.h"
#include "script/backend.h"
#include "script/bindings.h"
#include "script/component_catalog.h"
#include "script/script_assets.h"
#include "script/script_reload.h"
#include "script/script_runtime.h"
#include "script_navigation/nav_script.h"
#include "script_physics/physics_bindings.h"
#include "script_physics/physics_layers.h"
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
    bool use = false;      // pressed this tick: the terminal at the reactor
    bool turning = false;  ///< Whether `yaw` is the way to face, over `aim`.
    f32 yaw = 0.0f;
    bool fire = false;  ///< The trigger is held.
    bool reload = false;
    u32 select = 0;          ///< Takes weapon 1 or 2 in hand; 0 for neither.
    f32 pitch = 0.0f;        ///< Of a shot, up from level.
    f32 shot_height = 1.0f;  ///< Where a shot leaves, above the feet.
};

/// What a character's body is doing, as drawn.
enum class Gait : u8
{
    Idle,
    Walk,
    Sprint,
    Dead,
};

enum class EnemyKind : u8
{
    Drone,
    Skitterer,
    Trooper,
};

enum class PickupKind : u8
{
    Keycard,
    Health,
    Ammunition,
    Repeater,
};

inline constexpr i32 kPlayerHealth = 100;
inline constexpr f32 kUseReach = 2.0f;  // metres the access code's terminal is used from
/// The collision layer of what is built: walls and crates, which muffle sound. Characters are on another.
inline constexpr u8 kWallLayer = 1;

/// Something that happened in a tick, for what is heard and seen. It changes nothing in the world.
struct Cue
{
    enum class Kind : u8
    {
        RifleShot,
        RepeaterShot,
        WallHit,
        BodyHit,
        Death,
        Alert,      // an enemy noticed something
        WindUp,     // an enemy is about to attack
        EnemyShot,  // it fired
        Hurt,       // an enemy hit the player
        DoorOpen,
        DoorClose,
        Alarm,    // the access code was taken
        Reactor,  // the reactor is starting
        Won,
        Footstep,
        Pickup,
    };

    Kind kind = Kind::Footstep;
    Vec3 position = Vec3(0.0f, 0.0f, 0.0f);
    Vec3 normal = Vec3(0.0f, 1.0f, 0.0f);  ///< Away from what was hit; a shot's direction.
    bool own = false;                      ///< Made by the player: heard without a place.
};

/// The game's events, as the scripts hear them: `hit` (`target`, `damage`, `health`, `weapon`), `killed` (`target`) and
/// `pickup` (`kind`).
class GameWorld
{
public:
    GameWorld() = default;
    GameWorld(const GameWorld&) = delete;
    GameWorld& operator=(const GameWorld&) = delete;
    ~GameWorld();

    /// Loads the level and the prefabs from the pak at `pak`, with the meshes on `device`. Call once.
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

    const renderer::RenderScene& Scene() const { return *scene_; }
    script::ScriptRuntime& Scripts() { return *runtime_; }
    /// Appends what happened since the last call, and forgets it. Only the newest are kept when nobody asks.
    void TakeCues(Vector<Cue>* out);
    /// What the game's assets are loaded through, for the sounds and effects.
    asset::ResourceManager& Assets() { return *manager_; }
    /// The resource named `name` in the game's pak.
    bool Find(const char* name, asset::ResourceId* id) const { return names_.Resolve(StringView(name), id); }
    const physics::PhysicsWorld& Physics() const;
    /// Where the held weapon's muzzle was at the last `Sync` with a held camera.
    Vec3 Muzzle() const { return muzzle_; }
    /// The entities of the world, for what is added to them from outside.
    ecs::World& Entities() { return *world_; }

    /// The point the player's feet are on.
    Vec3 PlayerPosition() const { return position_; }
    /// The same between the last two ticks, for a camera that follows what is drawn.
    Vec3 PlayerPosition(f32 alpha) const { return previous_ + (position_ - previous_) * alpha; }
    /// Puts the player's feet on a point at once.
    void PlacePlayer(const Vec3& feet);
    /// The way the player faces, radians about +Y from +Z.
    f32 PlayerYaw() const { return yaw_; }
    Gait PlayerGait() const { return player_.gait; }
    i32 Health() const { return player_.health; }
    /// Takes `amount` of the player's health; at none the player is dead, and stays so.
    void DamagePlayer(i32 amount);
    const Arsenal& Weapons() const { return arsenal_; }
    /// Puts the repeater in the player's hands, with `reserve` more shots, as finding it does.
    void GiveRepeater(u32 reserve) { arsenal_.Give(Weapon::Repeater, reserve); }
    /// The projectiles in flight.
    u32 Projectiles() const;

    u32 Enemies() const { return static_cast<u32>(enemies_.Size()); }
    EnemyKind KindOfEnemy(u32 enemy) const { return enemies_[enemy]->kind; }
    Vec3 EnemyPosition(u32 enemy) const { return enemies_[enemy]->position; }
    /// 0 when dead.
    i32 EnemyHealth(u32 enemy) const { return enemies_[enemy]->health; }
    f32 EnemyYaw(u32 enemy) const;     // which way it faces: forward is (sin yaw, 0, cos yaw)
    bool EnemyAware(u32 enemy) const;  // it has seen or heard something and attends to it
    EnemyState EnemyDoing(u32 enemy) const;
    LevelPhase Phase() const { return phase_; }
    // What E would do where the player stands, as words for the HUD; empty for nothing.
    StringView UsePrompt() const;
    u32 TerminalsShown() const;                // of the access code's
    f32 SecondsLeft() const { return left_; }  // until the reactor runs, while it starts
    u32 Doors() const { return static_cast<u32>(doors_.Size()); }
    Vec3 DoorPosition(u32 door) const { return doors_[door].at; }
    f32 DoorOpenness(u32 door) const { return doors_[door].open; }  // 0 shut to 1 open
    bool DoorLocked(u32 door) const { return doors_[door].locked; }
    u32 Crates() const { return static_cast<u32>(crates_.Size()); }
    Vec3 CratePosition(u32 crate) const;
    // Shoves a crate at `velocity`, as a body running into it would.
    void PushCrate(u32 crate, const Vec3& velocity);
    const nav::NavMesh& Navigation() const { return nav_mesh_; }
    void DamageEnemy(u32 enemy, i32 damage);  // as a hit of the rifle's would
    // From now on a changed `enemy.lua` or `fsm.lua` in `directory` is taken up by `PollScripts`. False when either
    // cannot be read there.
    bool WatchScripts(StringView directory);
    u32 PollScripts();  // reads them again; how many modules were reloaded
    // Why the last change read was not taken up; empty when it was.
    StringView ScriptProblem() const { return script_problem_.View(); }

    /// Where the drawn character is: its mesh's place in the world after the last tick.
    Vec3 DrawnPosition() const;
    /// The way the drawn character faces, as `PlayerYaw`.
    f32 DrawnYaw() const;
    /// Whether the last `Sync` drew the weapon in hand, for tests.
    bool WeaponDrawn() const;
    /// Whether it drew the player's body.
    bool BodyDrawn() const;
    // For measuring: up to `count` more enemies, spread over the floor away from the player, all after them, and the
    // player can no longer be hurt. Returns how many found a place; a second call adds no one where one stands.
    u32 AddCrowd(u32 count);
    // Writes everything the level's play has changed, between ticks. False, writing nothing, once the level is won or
    // lost. The navigation crowd is started afresh, here as after `Restore`: what follows a save and what follows its
    // load are then the same, tick for tick.
    bool Save(bytes::ByteWriter* out);
    // Takes what `Save` wrote, into a world just loaded and not yet ticked. False for bytes that are damaged, of
    // another version or of another level; the world is then in no usable state and is thrown away.
    bool Restore(ByteSpan data);

    /// A hash of the simulation's state, equal for equal runs.
    u64 StateHash() const;
    const char* Error() const { return error_.CStr(); }

private:
    // A prefab spawned once: its root and the entities with meshes.
    struct Prop
    {
        scene::SpawnedLevel level;
        ecs::Entity root;
        Vector<ecs::Entity> parts;
        bool shown = true;
    };
    // The player or an enemy.
    struct Actor
    {
        UniquePtr<Prop> prop;
        UniquePtr<Prop> gun;  // none for who claws
        ecs::Entity body;     // the physics character, at the capsule's centre
        u32 model = 0;
        EnemyKind kind = EnemyKind::Drone;
        Gait gait = Gait::Idle;
        f32 yaw = 0.0f;      // which way an enemy faces
        bool aware = false;  // its script has seen or heard something
        EnemyState state = EnemyState::Patrol;
        i32 windups = 0;  // as its script last counted them
        i32 attacks = 0;
        i32 health = 0;
        Vec3 position = Vec3(0.0f, 0.0f, 0.0f);  // the feet
        Vector<Vec3> route;                      // what `GiveMind` was told, to tell a loaded one the same
        bool alerted = false;
        bool hunts = false;
    };
    struct Door
    {
        ecs::Entity leaf;   // drawn: it sinks into the floor
        ecs::Entity block;  // what stops a body, while shut
        Vec3 at = Vec3(0.0f, 0.0f, 0.0f);
        Vec3 half = Vec3(0.0f, 0.0f, 0.0f);  // of the block
        f32 open = 0.0f;                     // 0 shut to 1 open
        bool wanted = false;                 // someone is near
        bool solid = true;
        bool locked = false;
    };
    struct Crate
    {
        ecs::Entity body;                      // the pushed box
        ecs::Entity drawn;                     // the model
        ecs::Entity obstacle;                  // what the navigation mesh is cut by: it follows in steps
        Vec3 offset = Vec3(0.0f, 0.0f, 0.0f);  // of the model from the box, unturned
        Quaternion body_rest = Quaternion::Identity();
        Quaternion drawn_rest = Quaternion::Identity();
    };
    struct Pickup
    {
        UniquePtr<Prop> prop;
        PickupKind kind = PickupKind::Health;
        Vec3 position = Vec3(0.0f, 0.0f, 0.0f);
        bool taken = false;
    };
    struct Projectile
    {
        UniquePtr<Prop> prop;
        bool live = false;
        ecs::Entity from;  // whose it is
        Vec3 position = Vec3(0.0f, 0.0f, 0.0f);
        Vec3 velocity = Vec3(0.0f, 0.0f, 0.0f);
        f32 reach = 0.0f;  // metres left
        i32 damage = 0;
        // Drawn leaving the barrel and coming onto its line as it flies: where the barrel is from the line's start.
        Vec3 drawn_off = Vec3(0.0f, 0.0f, 0.0f);
        f32 flown = 0.0f;
    };

    bool Fail(const char* what);
    bool SpawnColliders();
    UniquePtr<Prop> Spawn(const char* prefab);
    bool SpawnActor(Actor* actor, const char* prefab, const Vec3& feet, i32 health);
    bool SpawnThings();
    bool LoadClips();
    bool LoadNavigation();
    bool RestartNavigation();
    bool AddNavigationBox(const ecs::LocalTransform& at, const Vec3& half);
    bool BuildNavigationCache();
    bool SpawnDoorsAndCrates();
    bool SpawnRules();
    void UpdateDoors(f32 seconds);
    void UpdateCrates();
    void FollowRules();
    bool Occupied(const Vec3& floor) const;
    bool SpawnEnemyActor(Actor* enemy);  // a body of its kind, somewhere: a load puts it where it was
    bool SpawnEnemy(EnemyKind kind, const Vec3& floor, const Vector<Vec3>& route, bool alerted, bool hunts);
    bool LoadEnemyScripts();
    // Puts its navigation agent, its mind and its script on an enemy's body; `route` is what it walks, in turn.
    bool GiveMind(u32 number, const Vector<Vec3>& route, bool alerted = false, bool hunts = false);
    void DriveEnemies();              // after the scripts: each body walks as its agent wants
    void FollowEnemies(f32 seconds);  // after the step: where each is, faces and how it moves
    void Show(Prop* prop, bool shown);
    void Place(Prop* prop, const Vec3& at, const Quaternion& rotation);
    void Animate(Actor* actor, Gait gait);
    void Shoot(const PlayerControls& controls);
    // What a ray from `from_body` strikes first; `actor` is the enemy or the player it struck, or null.
    bool Cast(ecs::Entity from_body, const Vec3& from, const Vec3& direction, f32 reach, Actor** actor, f32* distance,
              Vec3* normal);
    void Attack(Actor* enemy, const EnemyMind& mind);
    void Wound(i32 damage);  // the player, by an enemy
    void AddCue(Cue::Kind kind, const Vec3& position, const Vec3& normal, bool own);
    // The cue of a shot that struck: a body or a wall.
    void Struck(const Actor* actor, const Vec3& at, const Vec3& normal);
    void Hit(Actor* enemy, i32 damage, Weapon weapon);
    void StepProjectiles(f32 seconds);
    void TakePickups();
    void UseTerminal();
    void Hold(const renderer::Camera* held);
    void PrepareMeshes();
    void HoldOut(const Actor& actor, bool holding);  // the gun arm, over whatever the clips do
    // A point `ahead` metres before the hand that holds a gun: the end of its barrel.
    static Vec3 GunPoint(const Vec3& feet, f32 yaw, f32 ahead);
    void PlaceGuns();  // after a load: every gun with its body, drawn there at once
    void PlaceGun(Prop* gun, const Vec3& feet, f32 yaw, f32 reach);
    void PoseNewActors();  // one that spawned after the animation step has no pose to be drawn with
    bool unposed_ = false;

    bool ticked_ = false;
    bool unharmed_ = false;
    rhi::Device* device_ = nullptr;
    String<HeapAllocator> error_{HeapAllocator::Default()};
    asset::TypeRegistry types_;
    asset::ResourceTable names_;
    UniquePtr<asset::PakBackend> backend_;
    UniquePtr<asset::ResourceManager> manager_;
    asset::GpuAssetContext context_;
    storage::ComponentRegistry registry_;
    storage::KeyIndex index_;
    u64 spawned_ = 0;  // entities given a key of the game's own
    UniquePtr<renderer::RenderScene> scene_;
    UniquePtr<ecs::World> world_;
    UniquePtr<ecs::Schedule> schedule_;
    UniquePtr<ecs::Schedule> transforms_;
    UniquePtr<physics::CharacterSet> characters_;
    UniquePtr<animation::ManagerResolver> resolver_;
    UniquePtr<animation::AnimationSystem> animation_;
    script::BindingRegistry bindings_;
    UniquePtr<script::ComponentCatalog> catalog_;
    UniquePtr<script::Backend> script_backend_;
    UniquePtr<script::ScriptRuntime> runtime_;
    UniquePtr<script::ScriptAssets> scripts_;
    struct Watched  // a script's source, read for changes
    {
        io::Path path;
        asset::ResourceId id;
        u64 seen = 0;     // of the text last read
        u64 applied = 0;  // of the text the scripts run
    };
    Vector<Watched> watched_;
    UniquePtr<script::ScriptReloader> reloader_;
    u64 reloads_ = 0;
    String<HeapAllocator> script_problem_{HeapAllocator::Default()};
    nav::NavMesh nav_mesh_;
    // What the mesh is rebuilt from where an obstacle moves: the level's still boxes.
    nav::TileGrid nav_grid_;
    nav::AgentType nav_agent_;
    nav::TriangleSet nav_triangles_;
    u32 nav_boxes_ = 0;
    nav::TileBins nav_bins_;
    UniquePtr<nav::TileCache> nav_cache_;
    Vector<Door> doors_;
    Vector<Crate> crates_;
    ecs::Entity rules_;
    LevelPhase phase_ = LevelPhase::Explore;
    f32 left_ = 0.0f;
    i32 wave_ = 0;
    Vector<Vec3> wave_places_;  // `enemy_wave_<n>`
    Vector<Vec3> hub_places_;   // `enemy_hub_<n>`
    Vec3 terminal_ = Vec3(0.0f, 0.0f, 0.0f);
    UniquePtr<nav::NavSystem> navigation_;
    script_physics::PhysicsLayers layers_;
    script_physics::PhysicsScriptServices physics_services_;
    script_navigation::NavScriptServices nav_services_;
    scene::TransformHistory history_;
    scene::SpawnedLevel station_;
    Vector<asset::Handle<asset::ClipView>> clips_;
    u64 clip_ids_[4][4][2] = {};  // by model, gait, then skin
    Actor player_;
    Vector<UniquePtr<Actor>> enemies_;
    Vector<Pickup> pickups_;
    Vector<Projectile> projectiles_;
    Array<UniquePtr<Prop>, kWeapons> held_;
    Array<UniquePtr<Prop>, kWeapons> carried_;  // as seen from above, in the body's hand
    Arsenal arsenal_;
    Deque<Cue> cues_;
    f32 stride_ = 0.0f;  // metres walked since the last footstep
    Vec3 muzzle_ = Vec3(0.0f, 0.0f, 0.0f);
    Vec3 position_ = Vec3(0.0f, 0.0f, 0.0f);
    Vec3 previous_ = Vec3(0.0f, 0.0f, 0.0f);
    f32 yaw_ = 3.14159265f;  // north, into the station
    f32 spin_ = 0.0f;        // the pickups'
};

}  // namespace game
