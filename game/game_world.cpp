// The game's world. See game_world.h.
#include "game_world.h"

#include "actor_components.h"
#include "actor_shape.h"
#include "enemy_types.h"

#include "script/value.h"
#include "script/luajit/luajit_backend.h"
#include "script/event_bus.h"
#include "script/entity_bindings.h"
#include "physics/query.h"
#include "algorithm.h"
#include "asset/cpu_loaders.h"
#include "asset/level.h"
#include "asset/pak.h"
#include "asset/resource_table.h"
#include "cstr/format.h"
#include "containers/array.h"
#include "containers/hash.h"
#include "ecs/query.h"
#include "ecs/transform.h"
#include "io/file.h"
#include "io/path.h"
#include "lang/scalar.h"
#include "math/quaternion.h"
#include "navigation/nav_components.h"
#include "physics/components.h"
#include "physics/sync.h"
#include "physics/system.h"
#include "scene/components.h"
#include "scene/render_sync.h"
#include "scene/scene_components.h"
#include "simulation/system_stages.h"
#include "simulation/tick.h"
#include "storage/builtin_components.h"

namespace game
{

namespace
{

constexpr f32 kWalkSpeed = 3.2f;
constexpr f32 kSprintSpeed = 5.5f;
constexpr f32 kFadeSeconds = 0.2f;
// Where the held weapon's muzzle (the model's origin) is from the eye: right, down and ahead. That is inside the body's
// radius, so it never pokes through a wall.
constexpr f32 kHoldRight = 0.11f;
constexpr f32 kHoldDown = 0.11f;
constexpr f32 kHoldAhead = 0.36f;
// The characters' right arm in the models' "holding-right" pose, and where its hand then is from the feet.
constexpr u32 kGunArm = 5;
constexpr f32 kArmHeld[4] = {0.0f, -0.5f, 0.0f, -0.8660254f};
constexpr f32 kHandRight = 0.72f;
constexpr f32 kHandUp = 0.69f;
constexpr f32 kHandAhead = 0.46f;
// How far ahead of the hand each model's origin goes: the rifle's is at its muzzle, the others' in their middle.
constexpr f32 kRifleReach = 0.85f;
constexpr f32 kRepeaterReach = 0.35f;
// From the hand to the end of each barrel.
constexpr f32 kRifleLength = 0.85f;
constexpr f32 kRepeaterLength = 1.05f;
// A shot drawn from the barrel has come onto its line after this far.
constexpr f32 kShotJoins = 4.0f;
constexpr const char* kGaitClips[4] = {"idle", "walk", "sprint", "die"};
// The player's model, then the enemies' in the order of `EnemyKind`.
constexpr const char* kModels[4] = {"character-male-a", "character-robot", "character-alien", "character-soldier"};
constexpr u32 kProjectilePool = 64;
constexpr usize kCuesKept = 256;
constexpr f32 kWalkStride = 1.3f;
constexpr f32 kSprintStride = 1.8f;
constexpr f32 kPickupReach = 1.0f;
constexpr i32 kHealthGained = 50;
constexpr u32 kAmmunitionGained = 30;

const Vec3 kUp(0.0f, 1.0f, 0.0f);

Vec3 Heading(f32 yaw, f32 pitch)
{
    return Vec3(Sin(yaw) * Cos(pitch), Sin(pitch), Cos(yaw) * Cos(pitch));
}

u64 Mix(u64 hash, f64 value)
{
    u64 bits = 0;
    MemCopy(&bits, &value, sizeof(bits));
    return (hash ^ bits) * kFnv1a64Prime;  // one step over the whole word, not byte by byte
}

}  // namespace

GameWorld::~GameWorld()
{
    if (world_.Get() != nullptr)
    {
        characters_.Reset();
        const auto destroy = [&](UniquePtr<Prop>& prop)
        {
            if (prop.Get() != nullptr)
            {
                scene::DestroyLevel(&prop->level, *world_, index_);
            }
        };
        destroy(player_.prop);
        for (UniquePtr<Actor>& enemy : enemies_)
        {
            destroy(enemy->prop);
            destroy(enemy->gun);
        }
        for (Pickup& pickup : pickups_)
        {
            destroy(pickup.prop);
        }
        for (Projectile& projectile : projectiles_)
        {
            destroy(projectile.prop);
        }
        for (UniquePtr<Prop>& held : held_)
        {
            destroy(held);
        }
        for (UniquePtr<Prop>& carried : carried_)
        {
            destroy(carried);
        }
        scene::DestroyLevel(&station_, *world_, index_);
    }
    scripts_.Reset();  // before what it loaded from
    runtime_.Reset();
    navigation_.Reset();
    nav_cache_.Reset();
    animation_.Reset();
    resolver_.Reset();
    clips_.Clear();
    transforms_.Reset();
    schedule_.Reset();
    world_.Reset();
    scene_.Reset();
    manager_.Reset();
}

bool GameWorld::Fail(const char* what)
{
    error_ = String<HeapAllocator>(HeapAllocator::Default(), StringView(what));
    return false;
}

bool GameWorld::Load(StringView pak, rhi::Device* device, renderer::MaterialSystem* materials,
                     const renderer::GBufferTemplates& templates, renderer::DeviceResources* resources)
{
    device_ = device;
    io::Path path;
    io::FilePtr file;
    asset::PakReader reader;
    if (!io::Path::Parse(pak, io::NativePathStyle(), &path) ||
        io::File::Open(path, io::OpenMode::Read, io::kOpenNone, &file).Failed() ||
        asset::PakReader::Open(Move(file), types_, 0, &reader).Failed() || reader.ReadNames(types_, &names_).Failed() ||
        asset::PakBackend::Open(path, types_, 0, &backend_).Failed())
    {
        return Fail("the game's pak could not be opened");
    }
    if (storage::RegisterBuiltinComponents(&registry_).Failed() ||
        asset::RegisterLevelComponents(&registry_).Failed() ||
        animation::RegisterAnimationComponents(&registry_).Failed() ||
        scene::RegisterSceneComponents(&registry_).Failed() || !nav::RegisterNavComponents(&registry_) ||
        !RegisterActorComponents(&registry_))
    {
        return Fail("the components could not be registered");
    }
    asset::ManagerConfig config;
    config.buffer_pool_bytes = u64{256} << 20;
    manager_ = MakeUnique<asset::ResourceManager>(types_, config);
    context_.device = device;
    context_.resources = resources;
    context_.materials = materials;
    context_.templates = templates;
    asset::RegisterCpuLoaders(manager_.Get());
    asset::RegisterGpuLoaders(manager_.Get(), &context_);
    if (manager_->Mount(StringView("/"), backend_.Get(), 0).Failed())
    {
        return Fail("the game's pak could not be mounted");
    }

    renderer::RenderSceneDesc desc;
    desc.max_objects = 4096;
    desc.max_lights = 64;
    scene_ = MakeUnique<renderer::RenderScene>(desc);
    world_ = MakeUnique<ecs::World>();
    world_->SetResource(ecs::TransformReport{});
    scene::SceneLink link{scene_.Get()};
    link.history = &history_;
    world_->SetResource(link);
    world_->SetResource(scene::SceneSyncReport{});
    physics::PhysicsWorld& physics = world_->SetResource(physics::PhysicsWorld());
    characters_ = MakeUnique<physics::CharacterSet>(&physics);
    schedule_ = MakeUnique<ecs::Schedule>();
    schedule_->Add(physics::MakePhysicsStepSystem(physics::StepMode::OnePerRun).InStage(ecs::kUpdate));
    schedule_->Add(scene::MakeRenderSyncSystem("render sync").InStage(ecs::kRender));
    if (!schedule_->Build().ok)
    {
        return Fail("the schedule does not build");
    }
    // The transforms have a schedule of their own: the drawn character is placed after the tick, from where the
    // physics left its body.
    transforms_ = MakeUnique<ecs::Schedule>();
    transforms_->Add(ecs::MakeTransformSystem("transforms").InStage(ecs::kPostUpdate));
    if (!transforms_->Build().ok)
    {
        return Fail("the schedule does not build");
    }

    asset::ResourceId station;
    if (!names_.Resolve(StringView("/levels/station"), &station) ||
        scene::SpawnLevel(*manager_, station, registry_, *world_, index_, &station_).Failed())
    {
        return Fail("the station could not be loaded");
    }
    scene::LightSource ambient;
    ambient.type = renderer::LightType::Ambient;
    ambient.color = Vec3(0.55f, 0.6f, 0.7f);
    ambient.intensity = 0.35f;
    world_->Create(ecs::LocalTransform{}, ecs::WorldTransform{}, ambient);

    resolver_ = MakeUnique<animation::ManagerResolver>(manager_.Get());
    animation_ = MakeUnique<animation::AnimationSystem>(resolver_.Get());
    catalog_ = MakeUnique<script::ComponentCatalog>(&registry_);
    script_backend_ = script::luajit::CreateLuaJitBackend();
    script_navigation::RegisterNavValidators(catalog_.Get());
    if (!script::RegisterStandardBindings(&bindings_) || !script_physics::RegisterPhysicsBindings(&bindings_) ||
        !script_navigation::RegisterNavBindings(&bindings_))
    {
        return Fail("the script bindings could not be registered");
    }
    script::ScriptRuntimeConfig scripts;
    scripts.backend = script_backend_.Get();
    scripts.bindings = &bindings_;
    scripts.components = catalog_.Get();
    runtime_ = MakeUnique<script::ScriptRuntime>(scripts);
    if (!script_physics::RegisterPhysicsCommandKinds(&runtime_->Kinds()) ||
        !script_navigation::RegisterNavCommandKinds(&runtime_->Kinds()))
    {
        return Fail("the script commands could not be registered");
    }
    String<HeapAllocator> why(HeapAllocator::Default());
    if (!layers_.Parse(StringView("default,wall"), &why))  // "wall" is `kWallLayer`
    {
        return Fail("the physics layers could not be named");
    }
    physics_services_ = script_physics::PhysicsScriptServices{&physics, &layers_, characters_.Get()};
    runtime_->Services().extensions[script::kServicePhysics] = &physics_services_;
    if (!LoadNavigation() || !LoadEnemyScripts() || !LoadClips() || !SpawnColliders() || !BuildNavigationCache() ||
        !SpawnDoorsAndCrates() || !SpawnThings() || !SpawnRules())
    {
        return false;
    }
    animation_->Update(world_.Get(), nullptr, 0.0f);  // a pose to draw before the first tick
    // The bodies before the first step: a character that steps with no floor yet sinks into it and stays stuck.
    physics::SyncBodies(*world_, physics);
    schedule_->RunSimulation(*world_, 0.0f);
    transforms_->RunSimulation(*world_, 0.0f);
    PrepareMeshes();
    return true;
}

bool GameWorld::SpawnColliders()
{
    Vector<ecs::Entity> entities;
    world_->Query<ecs::Read<asset::EntityName>>().ForEach(
        [&](ecs::Entity entity, const asset::EntityName& name)
        {
            // A `_block` is a door's or a crate's, made by `SpawnDoorsAndCrates`.
            if (!name.name.View().EndsWith(StringView("_block")) &&
                world_->Peek<asset::StaticCollider>(entity) != nullptr)
            {
                entities.Push(entity);
            }
        });
    for (const ecs::Entity entity : entities)
    {
        const asset::StaticCollider source = *world_->Peek<asset::StaticCollider>(entity);
        if (source.shape != asset::StaticColliderShape::Box)
        {
            return Fail("the level has a collider that is not a box");
        }
        physics::RigidBody body;
        body.type = physics::BodyType::Static;
        physics::Collider collider;
        collider.layer = kWallLayer;
        collider.shape = physics::Shape::MakeBox(source.half_extents);
        collider.material.friction = source.friction;
        collider.material.restitution = source.restitution;
        // The navigation mesh is rebuilt from the same boxes its source has.
        const ecs::LocalTransform* at = world_->Peek<ecs::LocalTransform>(entity);
        if (at == nullptr || !AddNavigationBox(*at, source.half_extents))
        {
            return Fail("a collider could not be added to the navigation geometry");
        }
        if (world_->Add(entity, body) != ecs::Status::Ok || world_->Add(entity, collider) != ecs::Status::Ok)
        {
            return Fail("a collider could not be added");
        }
    }
    return true;
}

bool GameWorld::AddNavigationBox(const ecs::LocalTransform& at, const Vec3& half)
{
    // The box itself, turned: not its bounds, which for a slanted wall would take in the floor beside it.
    const Vec3 centre(static_cast<f32>(at.position.x), static_cast<f32>(at.position.y),
                      static_cast<f32>(at.position.z));
    const auto corner = [&](f32 x, f32 y, f32 z)
    { return centre + at.rotation.RotateVector(Vec3(x * half.x, y * half.y, z * half.z)); };
    const Vec3 corners[8] = {corner(-1, -1, -1), corner(1, -1, -1), corner(1, -1, 1), corner(-1, -1, 1),
                             corner(-1, 1, -1),  corner(1, 1, -1),  corner(1, 1, 1),  corner(-1, 1, 1)};
    // Each face counter-clockwise from outside: top, bottom, -X, +X, -Z, +Z.
    static constexpr u32 kFaces[6][4] = {{4, 7, 6, 5}, {0, 1, 2, 3}, {0, 3, 7, 4},
                                         {1, 5, 6, 2}, {0, 4, 5, 1}, {3, 2, 6, 7}};
    u32 index = 0;
    for (const auto& face : kFaces)
    {
        for (u32 t = 0; t < 2; ++t)
        {
            if (nav_triangles_.Add(corners[face[0]], corners[face[t == 0 ? 1 : 2]], corners[face[t == 0 ? 2 : 3]],
                                   nav::kAreaGround, nav_boxes_, index++) != nav::Status::Ok)
            {
                return false;
            }
        }
    }
    ++nav_boxes_;
    return true;
}

bool GameWorld::LoadClips()
{
    // The resolver finds a clip only while something holds it.
    for (u32 model = 0; model < 4; ++model)
    {
        for (u32 gait = 0; gait < 4; ++gait)
        {
            for (u32 skin = 0; skin < 2; ++skin)
            {
                Array<char, 96> clip_path;
                FormatTo(clip_path.Data(), clip_path.Size(), "/models/%s/clips/%s_skin%u", kModels[model],
                         kGaitClips[gait], skin);
                asset::ResourceId id;
                asset::Handle<asset::ClipView> handle;
                if (!names_.Resolve(StringView(clip_path.Data()), &id) ||
                    manager_->Load<asset::ClipView>(id, &handle).Failed())
                {
                    return Fail("a clip of a character could not be loaded");
                }
                clip_ids_[model][gait][skin] = id.Value();
                clips_.Push(Move(handle));
            }
        }
    }
    return true;
}

UniquePtr<GameWorld::Prop> GameWorld::Spawn(const char* prefab)
{
    UniquePtr<Prop> prop = MakeUnique<Prop>();
    asset::ResourceId id;
    const bool known = names_.Resolve(StringView(prefab), &id);
    const asset::Status status = known ? scene::SpawnLevel(*manager_, id, registry_, *world_, index_, &prop->level)
                                       : asset::Status();
    if (!known || status.Failed())
    {
        Array<char, 256> what;
        FormatTo(what.Data(), what.Size(), "the prefab %s could not be loaded: %s", prefab,
                 known ? status.Message() : "it is not in the pak");
        static_cast<void>(Fail(what.Data()));
        return nullptr;
    }
    // A prefab is a root and, under it, what is drawn.
    // A level's entities have the keys the level gives them, so each instance takes keys of its own: the next one can
    // then be spawned.
    for (storage::EntityKey& key : prop->level.entities)
    {
        const ecs::Entity entity = index_.Find(key);
        storage::EntityKey own;
        own.high = 0x67616d65;  // "game"
        own.low = ++spawned_;
        if (!index_.Assign(*world_, entity, own).Ok())
        {
            static_cast<void>(Fail("a prefab's entity could not be given a key"));
            return nullptr;
        }
        key = own;
        if (world_->Has<scene::MeshRenderer>(entity))
        {
            prop->parts.Push(entity);
        }
        else
        {
            prop->root = entity;
        }
    }
    return prop;
}

bool GameWorld::SpawnActor(Actor* actor, const char* prefab, const Vec3& feet, i32 health)
{
    actor->prop = Spawn(prefab);
    unposed_ = true;
    if (actor->prop.Get() == nullptr)
    {
        return false;
    }
    // A skin's width above the floor: a capsule that starts touching it cannot move along it.
    physics::CharacterConfig config;
    ecs::LocalTransform at;
    at.position = Vec3d(feet.x, feet.y + kHalfHeight + config.skin_width, feet.z);
    actor->body = world_->Create(at, ecs::WorldTransform{});
    if (!characters_->Add(actor->body, config, at.position))
    {
        return Fail("a character's body could not be made");
    }
    actor->health = health;
    actor->position = feet;
    if (world_->Add(actor->body, ActorBody{0.0f, health}) != ecs::Status::Ok)
    {
        return Fail("a character could not be described");
    }
    Place(actor->prop.Get(), feet, Quaternion::Identity());
    if (actor != &player_ && kEnemyTypes[static_cast<u32>(actor->kind)].attack != EnemyAttack::Melee)
    {
        actor->gun = Spawn(actor->kind == EnemyKind::Drone ? "/prefabs/weapon_drone" : "/prefabs/weapon_trooper");
        if (actor->gun.Get() == nullptr)
        {
            return false;
        }
        PlaceGun(actor->gun.Get(), feet, 0.0f, 0.0f);
        HoldOut(*actor, true);
    }
    return true;
}

bool GameWorld::SpawnThings()
{
    // The named places of the level.
    struct Named
    {
        String<HeapAllocator> name;
        Vec3 at;
    };
    Vector<Named> places;
    world_->Query<ecs::Read<asset::EntityName>, ecs::Read<ecs::LocalTransform>>().ForEach(
        [&](const asset::EntityName& name, const ecs::LocalTransform& t)
        {
            places.Push(Named{
                String<HeapAllocator>(HeapAllocator::Default(), name.name.View()),
                Vec3(static_cast<f32>(t.position.x), static_cast<f32>(t.position.y), static_cast<f32>(t.position.z))});
        });
    // By name, so that the order does not rest on how the world keeps them.
    Sort(places, [](const Named& a, const Named& b) { return a.name.View().Compare(b.name.View()) < 0; });

    // Who stands where at the start; the waves come later.
    const struct
    {
        const char* place;
        EnemyKind kind;
    } standing[] = {{"enemy_hub_1", EnemyKind::Drone},         {"enemy_hub_2", EnemyKind::Drone},
                    {"enemy_storage_1", EnemyKind::Skitterer}, {"enemy_control_1", EnemyKind::Trooper},
                    {"enemy_reactor_1", EnemyKind::Trooper},   {"enemy_reactor_2", EnemyKind::Skitterer}};
    bool started = false;
    Vector<Vector<Vec3>> routes;  // of each enemy
    for (const Named& place : places)
    {
        const StringView name = place.name.View();
        const Vec3 on_floor(place.at.x, 0.0f, place.at.z);
        if (name.StartsWith(StringView("enemy_wave_")))
        {
            wave_places_.Push(on_floor);
        }
        if (name.StartsWith(StringView("enemy_hub_")))
        {
            hub_places_.Push(on_floor);
        }
        if (name == StringView("use_reactor"))
        {
            terminal_ = on_floor;
        }
        if (name == StringView("player_start"))
        {
            if (!SpawnActor(&player_, "/prefabs/player", place.at, kPlayerHealth))
            {
                return false;
            }
            position_ = previous_ = place.at;
            Place(player_.prop.Get(), place.at, Quaternion::FromAxisAngle(kUp, yaw_));
            started = true;
        }
        for (const auto& stand : standing)
        {
            if (name == StringView(stand.place))
            {
                const u32 kind = static_cast<u32>(stand.kind);
                UniquePtr<Actor> enemy = MakeUnique<Actor>();
                enemy->kind = stand.kind;
                enemy->model = kind + 1;
                // `enemy_<route>_<n>` walks the points `patrol_<route>_<n>`; one with no points stands.
                const StringView place_name = name.Substring(6, name.Length() - 6);
                String<HeapAllocator> prefix(HeapAllocator::Default(), StringView("patrol_"));
                prefix.Append(place_name.Substring(0, place_name.LastIndexOf('_') + 1));
                Vector<Vec3> route;
                Vector<const Named*> points;
                for (const Named& point : places)
                {
                    if (point.name.View().StartsWith(prefix.View()))
                    {
                        points.Push(&point);
                    }
                }
                // In the order of their numbers: of two numbers, the shorter is the smaller.
                Sort(points,
                     [](const Named* a, const Named* b)
                     {
                         const usize first = a->name.View().Length();
                         const usize second = b->name.View().Length();
                         return first != second ? first < second : a->name.View().Compare(b->name.View()) < 0;
                     });
                for (const Named* point : points)
                {
                    route.Push(point->at);
                }
                if (!SpawnActor(enemy.Get(), kEnemyTypes[kind].prefab, on_floor, kEnemyTypes[kind].health))
                {
                    return false;
                }
                enemies_.Push(Move(enemy));
                routes.Push(Move(route));
            }
        }
        const bool health = name.StartsWith(StringView("pickup_health"));
        const bool ammunition = name.StartsWith(StringView("pickup_ammo"));
        const bool keycard = name == StringView("pickup_keycard");
        if (health || ammunition || keycard || name == StringView("pickup_repeater"))
        {
            Pickup pickup;
            pickup.kind = health       ? PickupKind::Health
                          : ammunition ? PickupKind::Ammunition
                          : keycard    ? PickupKind::Keycard
                                       : PickupKind::Repeater;
            pickup.position = on_floor;
            pickup.prop = Spawn(health       ? "/prefabs/pickup_health"
                                : ammunition ? "/prefabs/pickup_ammo"
                                : keycard    ? "/prefabs/pickup_keycard"
                                             : "/prefabs/pickup_repeater");
            if (pickup.prop.Get() == nullptr)
            {
                return false;
            }
            // The terminal stands on the on_floor; the rest float.
            Place(pickup.prop.Get(), on_floor + Vec3(0.0f, keycard ? 0.0f : 0.5f, 0.0f), Quaternion::Identity());
            pickups_.Push(Move(pickup));
        }
    }
    if (!started)
    {
        return Fail("the level has no place for the player to start");
    }
    // Once the player is there to be looked for.
    for (u32 i = 0; i < enemies_.Size(); ++i)
    {
        if (!GiveMind(i, routes[i]))
        {
            return false;
        }
    }
    for (u32 i = 0; i < kProjectilePool; ++i)
    {
        Projectile projectile;
        projectile.prop = Spawn("/prefabs/projectile");
        if (projectile.prop.Get() == nullptr)
        {
            return false;
        }
        Show(projectile.prop.Get(), false);
        projectiles_.Push(Move(projectile));
    }
    const char* const held[kWeapons] = {"/prefabs/viewmodel", "/prefabs/viewmodel_repeater"};
    for (u32 weapon = 0; weapon < kWeapons; ++weapon)
    {
        held_[weapon] = Spawn(held[weapon]);
        if (held_[weapon].Get() == nullptr)
        {
            return false;
        }
        // It goes with the camera of each frame, never between two ticks.
        history_.Unblend(held_[weapon]->root);
        for (const ecs::Entity part : held_[weapon]->parts)
        {
            history_.Unblend(part);
        }
        Show(held_[weapon].Get(), false);
    }
    const char* const carried[kWeapons] = {"/prefabs/weapon_rifle", "/prefabs/weapon_repeater"};
    for (u32 weapon = 0; weapon < kWeapons; ++weapon)
    {
        carried_[weapon] = Spawn(carried[weapon]);
        if (carried_[weapon].Get() == nullptr)
        {
            return false;
        }
        PlaceGun(carried_[weapon].Get(), position_, yaw_, weapon == 0 ? kRifleReach : kRepeaterReach);
        Show(carried_[weapon].Get(), static_cast<u32>(arsenal_.Current()) == weapon);
    }
    HoldOut(player_, true);
    return true;
}

void GameWorld::HoldOut(const Actor& actor, bool holding)
{
    for (const ecs::Entity part : actor.prop->parts)
    {
        if (!holding)
        {
            static_cast<void>(world_->Remove<animation::JointRotations>(part));
            continue;
        }
        if (world_->Has<animation::JointRotations>(part))
        {
            continue;
        }
        animation::JointRotations arm;
        arm.list.Push(animation::JointRotation{kGunArm, {{kArmHeld[0], kArmHeld[1], kArmHeld[2], kArmHeld[3]}}, true});
        const ecs::Status status = world_->Add(part, Move(arm));
        ENGINE_ASSERT(status == ecs::Status::Ok, "a character's arm could not be held out");
    }
}

Vec3 GameWorld::GunPoint(const Vec3& feet, f32 yaw, f32 ahead)
{
    const Vec3 forward(Sin(yaw), 0.0f, Cos(yaw));
    const Vec3 right(-forward.z, 0.0f, forward.x);
    return feet + right * kHandRight + Vec3(0.0f, kHandUp, 0.0f) + forward * (kHandAhead + ahead);
}

void GameWorld::PlaceGuns()
{
    const auto snap = [&](Prop* prop)
    {
        history_.Snap(prop->root);
        for (const ecs::Entity part : prop->parts)
        {
            history_.Snap(part);
        }
    };
    for (u32 weapon = 0; weapon < kWeapons; ++weapon)
    {
        PlaceGun(carried_[weapon].Get(), position_, yaw_, weapon == 0 ? kRifleReach : kRepeaterReach);
        Show(carried_[weapon].Get(), player_.health != 0 && static_cast<u32>(arsenal_.Current()) == weapon);
    }
    HoldOut(player_, player_.health != 0);
    for (const UniquePtr<Actor>& enemy : enemies_)
    {
        if (enemy->gun.Get() != nullptr)
        {
            PlaceGun(enemy->gun.Get(), enemy->position, enemy->yaw, 0.0f);
            Show(enemy->gun.Get(), enemy->health != 0);
            HoldOut(*enemy, enemy->health != 0);
        }
    }
    transforms_->RunSimulation(*world_, 0.0f);
    for (const UniquePtr<Prop>& carried : carried_)
    {
        snap(carried.Get());
    }
    for (const UniquePtr<Actor>& enemy : enemies_)
    {
        if (enemy->gun.Get() != nullptr)
        {
            snap(enemy->gun.Get());
        }
    }
}

void GameWorld::PlaceGun(Prop* gun, const Vec3& feet, f32 yaw, f32 reach)
{
    // The models point along -Z.
    Place(gun, GunPoint(feet, yaw, reach), Quaternion::FromAxisAngle(kUp, yaw + 3.14159265f));
}

void GameWorld::Show(Prop* prop, bool shown)
{
    if (prop->shown == shown)
    {
        return;
    }
    prop->shown = shown;
    for (const ecs::Entity part : prop->parts)
    {
        const ecs::Status status = shown ? world_->Remove<scene::Hidden>(part) : world_->Add(part, scene::Hidden{});
        ENGINE_ASSERT(status == ecs::Status::Ok, "a prefab's part could not be shown or hidden");
    }
}

void GameWorld::Place(Prop* prop, const Vec3& at, const Quaternion& rotation)
{
    ecs::LocalTransform* root = world_->Get<ecs::LocalTransform>(prop->root);
    root->position = Vec3d(at.x, at.y, at.z);
    root->rotation = rotation;
}

void GameWorld::Animate(Actor* actor, Gait gait)
{
    if (gait == actor->gait)
    {
        return;
    }
    actor->gait = gait;
    for (const ecs::Entity part : actor->prop->parts)
    {
        animation::AnimationPlayer* player = world_->Get<animation::AnimationPlayer>(part);
        if (player == nullptr)
        {
            continue;
        }
        const u32 skin = world_->Peek<asset::EntityName>(part)->name.View().EndsWith(StringView("_head")) ? 1 : 0;
        player->fade_clip = player->clip;
        player->fade_time = player->time;
        player->fade_sampler = Move(player->sampler);
        player->fade_total = kFadeSeconds;
        player->fade_elapsed = 0.0f;
        player->clip = clip_ids_[actor->model][static_cast<u32>(gait)][skin];
        player->time = 0.0f;
        player->looping = gait != Gait::Dead;
        player->sampler = animation::SamplerState();
        player->started = false;
    }
}

void GameWorld::PlacePlayer(const Vec3& feet)
{
    const physics::CharacterConfig config;
    const Vec3d centre(feet.x, feet.y + kHalfHeight + config.skin_width, feet.z);
    characters_->Remove(player_.body);
    ENGINE_ASSERT(characters_->Add(player_.body, config, centre), "the player's body could not be made again");
    world_->Get<ecs::LocalTransform>(player_.body)->position = centre;
    position_ = previous_ = player_.position = feet;
    Place(player_.prop.Get(), feet, Quaternion::FromAxisAngle(kUp, yaw_));
    transforms_->RunSimulation(*world_, 0.0f);
    history_.Snap(player_.prop->root);
    for (const ecs::Entity part : player_.prop->parts)
    {
        history_.Snap(part);
    }
    for (u32 weapon = 0; weapon < kWeapons; ++weapon)
    {
        PlaceGun(carried_[weapon].Get(), feet, yaw_, weapon == 0 ? kRifleReach : kRepeaterReach);
        history_.Snap(carried_[weapon]->root);
        for (const ecs::Entity part : carried_[weapon]->parts)
        {
            history_.Snap(part);
        }
    }
}

void GameWorld::DamagePlayer(i32 amount)
{
    if (amount <= 0 || player_.health == 0 || unharmed_)
    {
        return;
    }
    player_.health = amount >= player_.health ? 0 : player_.health - amount;
    if (player_.health == 0)
    {
        Animate(&player_, Gait::Dead);
    }
}

u32 GameWorld::Projectiles() const
{
    u32 live = 0;
    for (const Projectile& projectile : projectiles_)
    {
        live += projectile.live ? 1 : 0;
    }
    return live;
}

const physics::PhysicsWorld& GameWorld::Physics() const
{
    return world_->Resource<physics::PhysicsWorld>();
}

void GameWorld::AddCue(Cue::Kind kind, const Vec3& position, const Vec3& normal, bool own)
{
    if (cues_.Size() == kCuesKept)
    {
        static_cast<void>(cues_.PopFront());
    }
    cues_.PushBack(Cue{kind, position, normal, own});
}

void GameWorld::TakeCues(Vector<Cue>* out)
{
    for (const Cue& cue : cues_)
    {
        out->Push(cue);
    }
    cues_.Clear();
}

void GameWorld::Struck(const Actor* actor, const Vec3& at, const Vec3& normal)
{
    AddCue(actor != nullptr ? Cue::Kind::BodyHit : Cue::Kind::WallHit, at, normal, false);
}

bool GameWorld::Cast(ecs::Entity from_body, const Vec3& from, const Vec3& direction, f32 reach, Actor** actor,
                     f32* distance, Vec3* normal)
{
    physics::PhysicsQueryFilter filter;
    physics::BodyId own;
    if (const physics::CharacterController* body = characters_->Find(from_body))  // one that fell has none
    {
        own = body->BodyHandle();
        filter.ignore = Span<const physics::BodyId>(&own, 1);
    }
    physics::PhysicsHit hit;
    if (!physics::RayCast(world_->Resource<physics::PhysicsWorld>(), Vec3d(from.x, from.y, from.z), direction, reach,
                          filter, &hit))
    {
        return false;
    }
    *distance = hit.distance;
    *normal = hit.normal;
    *actor = nullptr;
    const ecs::Entity struck = characters_->EntityOfBody(hit.body);
    if (struck == player_.body)
    {
        *actor = &player_;
    }
    for (UniquePtr<Actor>& enemy : enemies_)
    {
        if (enemy->body == struck)
        {
            *actor = enemy.Get();
        }
    }
    return true;
}

void GameWorld::Wound(i32 damage)
{
    if (phase_ == LevelPhase::Won)
    {
        return;
    }
    if (player_.health != 0)
    {
        AddCue(Cue::Kind::Hurt, position_ + Vec3(0.0f, 1.2f, 0.0f), kUp, true);
    }
    DamagePlayer(damage);
}

void GameWorld::DamageEnemy(u32 enemy, i32 damage)
{
    if (damage > 0 && enemies_[enemy]->health != 0)
    {
        Hit(enemies_[enemy].Get(), damage, Weapon::Rifle);
    }
}

void GameWorld::Hit(Actor* enemy, i32 damage, Weapon weapon)
{
    enemy->health = damage >= enemy->health ? 0 : enemy->health - damage;
    script::Value payload = script::Value::MakeMap();
    payload.Set("target", script::Value::FromEntity(enemy->body));
    payload.Set("damage", script::Value::FromInt(damage));
    payload.Set("health", script::Value::FromInt(enemy->health));
    payload.Set("weapon", script::Value::FromInt(static_cast<i64>(weapon) + 1));
    runtime_->Events().Emit(StringView("hit"), Move(payload), 0);
    if (enemy->health != 0)
    {
        return;
    }
    // The dead fall where they stand, stop nothing, and think no more.
    characters_->Remove(enemy->body);
    world_->Remove<script::ScriptComponent>(enemy->body);
    world_->Remove<nav::NavAgent>(enemy->body);
    world_->Remove<nav::NavGoal>(enemy->body);
    world_->Remove<nav::NavAgentState>(enemy->body);
    Animate(enemy, Gait::Dead);
    enemy->aware = false;
    enemy->state = EnemyState::Patrol;
    if (ActorBody* self = world_->Get<ActorBody>(enemy->body))
    {
        self->health = 0;
    }
    world_->Remove<EnemyMind>(enemy->body);
    AddCue(Cue::Kind::Death, enemy->position + Vec3(0.0f, 0.8f, 0.0f), kUp, false);
    script::Value dead = script::Value::MakeMap();
    dead.Set("target", script::Value::FromEntity(enemy->body));
    runtime_->Events().Emit(StringView("killed"), Move(dead), 0);
}

void GameWorld::Shoot(const PlayerControls& controls)
{
    const Weapon weapon = arsenal_.Current();
    const WeaponSpec& spec = SpecOf(weapon);
    const Vec3 from = position_ + Vec3(0.0f, controls.shot_height, 0.0f);
    const Vec3 direction = Heading(yaw_, controls.pitch);
    // Heard by whoever listens, at the next tick.
    script::Value heard = script::Value::MakeMap();
    heard.Set("position", script::Value::FromVec3(position_));
    heard.Set("weapon", script::Value::FromInt(static_cast<i64>(weapon) + 1));
    runtime_->Events().Emit(StringView("shot"), Move(heard), 0);
    // From above the gun in the hand is seen, and the shot is drawn leaving it; through the eyes it has its own place.
    const bool above = controls.shot_height < kHandUp + 0.5f;
    const Vec3 muzzle = GunPoint(position_, yaw_, weapon == Weapon::Rifle ? kRifleLength : kRepeaterLength);
    AddCue(weapon == Weapon::Rifle ? Cue::Kind::RifleShot : Cue::Kind::RepeaterShot,
           above ? muzzle : from + direction * 0.8f, direction, true);
    if (spec.speed == 0.0f)
    {
        Actor* enemy = nullptr;
        f32 distance = 0.0f;
        Vec3 normal = kUp;
        if (Cast(player_.body, from, direction, spec.range, &enemy, &distance, &normal))
        {
            Struck(enemy, from + direction * distance, normal);
            if (enemy != nullptr)
            {
                Hit(enemy, spec.damage, weapon);
            }
        }
        return;
    }
    for (Projectile& projectile : projectiles_)
    {
        if (projectile.live)
        {
            continue;
        }
        projectile.live = true;
        projectile.from = player_.body;
        projectile.position = from;
        projectile.velocity = direction * spec.speed;
        projectile.reach = spec.range;
        projectile.damage = spec.damage;
        projectile.drawn_off = above ? muzzle - (from + direction * (kHandAhead + kRepeaterLength))
                                     : Vec3(0.0f, 0.0f, 0.0f);
        projectile.flown = 0.0f;
        Show(projectile.prop.Get(), true);
        history_.Snap(projectile.prop->root);
        for (const ecs::Entity part : projectile.prop->parts)
        {
            history_.Snap(part);
        }
        return;
    }
}

void GameWorld::StepProjectiles(f32 seconds)
{
    for (Projectile& projectile : projectiles_)
    {
        if (!projectile.live)
        {
            continue;
        }
        const f32 speed = projectile.velocity.Length();
        const Vec3 direction = projectile.velocity * (1.0f / speed);
        const f32 step = speed * seconds < projectile.reach ? speed * seconds : projectile.reach;
        Actor* enemy = nullptr;
        f32 distance = 0.0f;
        // The whole step is swept, so that nothing is passed through.
        Vec3 normal = kUp;
        const bool struck = Cast(projectile.from, projectile.position, direction, step, &enemy, &distance, &normal);
        const bool players = projectile.from == player_.body;
        if (struck && enemy == &player_)
        {
            Wound(projectile.damage);
        }
        else if (struck)
        {
            Struck(enemy, projectile.position + direction * distance, normal);
            // The enemies' own shots do not hurt one another.
            if (enemy != nullptr && players)
            {
                Hit(enemy, projectile.damage, Weapon::Repeater);
            }
        }
        projectile.position = projectile.position + direction * step;
        projectile.reach -= step;
        projectile.flown += step;
        if (struck || !(projectile.reach > 0.0f))
        {
            projectile.live = false;
            Show(projectile.prop.Get(), false);
            continue;
        }
        // The model stands along +Y: tipped onto the way it flies.
        const Quaternion turn = Quaternion::FromAxisAngle(kUp, Atan2(direction.x, direction.z)) *
                                Quaternion::FromAxisAngle(Vec3(1.0f, 0.0f, 0.0f), 1.57079633f - Asin(direction.y));
        const f32 off = projectile.flown < kShotJoins ? 1.0f - projectile.flown / kShotJoins : 0.0f;
        Place(projectile.prop.Get(), projectile.position + projectile.drawn_off * off, turn);
    }
}

void GameWorld::UseTerminal()
{
    for (Pickup& pickup : pickups_)
    {
        const f32 dx = pickup.position.x - position_.x;
        const f32 dz = pickup.position.z - position_.z;
        if (pickup.kind != PickupKind::Keycard || pickup.taken || player_.health == 0 ||
            dx * dx + dz * dz > kUseReach * kUseReach)
        {
            continue;
        }
        pickup.taken = true;  // its code, not the terminal: that stays
        AddCue(Cue::Kind::Pickup, pickup.position, kUp, true);
        script::Value payload = script::Value::MakeMap();
        payload.Set("kind", script::Value::FromText(StringView("keycard")));
        runtime_->Events().Emit(StringView("pickup"), Move(payload), 0);
    }
}

void GameWorld::TakePickups()
{
    for (Pickup& pickup : pickups_)
    {
        const f32 dx = pickup.position.x - position_.x;
        const f32 dz = pickup.position.z - position_.z;
        // The terminal is not walked over: it is used.
        if (pickup.kind == PickupKind::Keycard || pickup.taken || player_.health == 0 ||
            dx * dx + dz * dz > kPickupReach * kPickupReach)
        {
            continue;
        }
        const char* kind = "repeater";
        if (pickup.kind == PickupKind::Health)
        {
            if (player_.health == kPlayerHealth)
            {
                continue;  // left for later
            }
            player_.health = player_.health + kHealthGained < kPlayerHealth ? player_.health + kHealthGained
                                                                            : kPlayerHealth;
            kind = "health";
        }
        else if (pickup.kind == PickupKind::Ammunition)
        {
            if (!arsenal_.AddAmmunition(Weapon::Repeater, kAmmunitionGained))
            {
                continue;
            }
            kind = "ammunition";
        }
        else
        {
            arsenal_.Give(Weapon::Repeater, kAmmunitionGained);
        }
        pickup.taken = true;
        AddCue(Cue::Kind::Pickup, pickup.position, kUp, true);
        Show(pickup.prop.Get(), false);
        script::Value payload = script::Value::MakeMap();
        payload.Set("kind", script::Value::FromText(StringView(kind)));
        runtime_->Events().Emit(StringView("pickup"), Move(payload), 0);
    }
}

void GameWorld::Tick(const PlayerControls& asked, f64 seconds, u64 nanos, jobs::Scheduler* scheduler)
{
    ticked_ = true;
    history_.Record(*world_);
    // The dead do nothing.
    const PlayerControls controls = player_.health != 0 ? asked : PlayerControls();
    Vec3 wish(controls.move_x, 0.0f, controls.move_z);
    const f32 length = Sqrt(wish.x * wish.x + wish.z * wish.z);
    if (length > 1.0f)
    {
        wish = wish * (1.0f / length);
    }
    characters_->SetMove(player_.body, wish * (controls.sprint ? kSprintSpeed : kWalkSpeed));

    UpdateDoors(static_cast<f32>(seconds));
    if (controls.use)
    {
        UseTerminal();
        runtime_->Events().Emit(StringView("use"), script::Value::MakeMap(), 0);
    }
    world_->Resource<physics::PhysicsWorld>().SetScheduler(scheduler);
    sim::TickWorld systems;
    systems.navigation = navigation_.Get();
    systems.world = world_.Get();
    systems.schedule = schedule_.Get();
    systems.animation = animation_.Get();
    systems.scripts = runtime_.Get();
    systems.characters = characters_.Get();
    systems.scheduler = scheduler;
    // After the scripts, so that what they asked the crowd for last tick is what the bodies do now.
    struct Stages : sim::SystemStages
    {
        Stages(const sim::TickWorld& world, GameWorld& game) : sim::SystemStages(world), game_(game) {}
        void PhysicsFollow(const sim::TickTime& time) override
        {
            sim::SystemStages::PhysicsFollow(time);
            game_.DriveEnemies();
        }
        GameWorld& game_;
    };
    Stages stages(systems, *this);
    sim::Tick(stages, sim::TickTime{seconds, nanos, true});

    previous_ = position_;
    const ecs::LocalTransform* body = world_->Peek<ecs::LocalTransform>(player_.body);
    const physics::CharacterConfig config;
    position_ = Vec3(static_cast<f32>(body->position.x),
                     static_cast<f32>(body->position.y) - kHalfHeight - config.skin_width,
                     static_cast<f32>(body->position.z));
    player_.position = position_;
    // The gait follows what the body did, not what was asked: a player walking into a wall stands.
    if (player_.health != 0)
    {
        const Vec3 moved = position_ - previous_;
        const f32 speed = seconds > 0.0 ? Sqrt(moved.x * moved.x + moved.z * moved.z) / static_cast<f32>(seconds)
                                        : 0.0f;
        Animate(&player_, speed < 0.4f                                 ? Gait::Idle
                          : speed < (kWalkSpeed + kSprintSpeed) * 0.5f ? Gait::Walk
                                                                       : Gait::Sprint);
        // A step for every stride walked; standing starts the stride over.
        stride_ = player_.gait == Gait::Idle ? 0.0f : stride_ + Sqrt(moved.x * moved.x + moved.z * moved.z);
        const f32 stride = player_.gait == Gait::Sprint ? kSprintStride : kWalkStride;
        if (stride_ >= stride)
        {
            stride_ -= stride;
            AddCue(Cue::Kind::Footstep, position_, kUp, true);
        }
    }

    // Faces the aim; without one, the way it moves.
    const Vec3 toward = controls.aiming ? controls.aim - position_ : wish;
    if (controls.turning)
    {
        yaw_ = controls.yaw;
    }
    else if (toward.x * toward.x + toward.z * toward.z > 0.01f)
    {
        yaw_ = Atan2(toward.x, toward.z);
    }

    FollowEnemies(static_cast<f32>(seconds));
    if (player_.health != 0 && arsenal_.Tick(controls.select, controls.fire, controls.reload))
    {
        Shoot(controls);
    }
    StepProjectiles(static_cast<f32>(seconds));
    TakePickups();

    Place(player_.prop.Get(), position_, Quaternion::FromAxisAngle(kUp, yaw_));
    for (u32 weapon = 0; weapon < kWeapons; ++weapon)
    {
        PlaceGun(carried_[weapon].Get(), position_, yaw_, weapon == 0 ? kRifleReach : kRepeaterReach);
    }
    HoldOut(player_, player_.health != 0);
    spin_ += static_cast<f32>(seconds) * 1.5f;
    spin_ = spin_ > 6.2831853f ? spin_ - 6.2831853f : spin_;
    for (Pickup& pickup : pickups_)
    {
        if (!pickup.taken && pickup.kind != PickupKind::Keycard)
        {
            Place(pickup.prop.Get(), pickup.position + Vec3(0.0f, 0.5f, 0.0f), Quaternion::FromAxisAngle(kUp, spin_));
        }
    }
    UpdateCrates();
    FollowRules();
    if (ActorBody* self = world_->Get<ActorBody>(player_.body))
    {
        *self = ActorBody{yaw_, player_.health};
    }
    PoseNewActors();
    transforms_->RunSimulation(*world_, static_cast<f32>(seconds));
}

void GameWorld::PoseNewActors()
{
    if (!unposed_ || animation_.Get() == nullptr)
    {
        return;
    }
    unposed_ = false;
    animation_->Update(world_.Get(), nullptr, 0.0f);  // no time passes: those already posed stay as they were
}

void GameWorld::Hold(const renderer::Camera* held)
{
    Show(player_.prop.Get(), held == nullptr);
    for (u32 weapon = 0; weapon < kWeapons; ++weapon)
    {
        Show(carried_[weapon].Get(),
             held == nullptr && player_.health != 0 && static_cast<u32>(arsenal_.Current()) == weapon);
    }
    for (u32 weapon = 0; weapon < kWeapons; ++weapon)
    {
        Show(held_[weapon].Get(), held != nullptr && static_cast<u32>(arsenal_.Current()) == weapon);
    }
    if (held == nullptr)
    {
        return;
    }
    const u32 weapon = static_cast<u32>(arsenal_.Current());
    const Vec3 ahead = held->Forward();
    // The repeater's model is centred on its origin, the rifle's starts at its muzzle.
    const f32 reach = weapon == 0 ? kHoldAhead : kHoldAhead * 0.7f;
    const Vec3 at = held->position + held->Right() * kHoldRight - held->Up() * kHoldDown + ahead * reach;
    muzzle_ = at + ahead * (weapon == 0 ? 0.05f : 0.12f);
    // The models point along -Z: turned to the camera's heading, then tipped to its pitch.
    Place(held_[weapon].Get(), at,
          Quaternion::FromAxisAngle(kUp, Atan2(ahead.x, ahead.z) + 3.14159265f) *
              Quaternion::FromAxisAngle(Vec3(1.0f, 0.0f, 0.0f), Asin(ahead.y)));
    transforms_->RunSimulation(*world_, 0.0f);
}

bool GameWorld::WeaponDrawn() const
{
    bool drawn = false;
    for (const UniquePtr<Prop>& held : held_)
    {
        drawn = drawn || !world_->Has<scene::Hidden>(held->parts[0]);
    }
    return drawn;
}

bool GameWorld::BodyDrawn() const
{
    return !world_->Has<scene::Hidden>(player_.prop->parts[0]);
}

void GameWorld::Sync(f32 alpha, const renderer::Camera* held)
{
    Hold(held);
    PrepareMeshes();
    world_->Resource<scene::SceneLink>().alpha = alpha;
    schedule_->RunRender(*world_, 0.0f);
}

void GameWorld::Rebind(rhi::Device* device)
{
    device_ = device;
    context_.device = device;
}

void GameWorld::PrepareMeshes()
{
    PoseNewActors();
    Vector<renderer::GpuMesh*> pending;
    world_->Query<ecs::Read<scene::MeshRenderer>>().ForEach(
        [&](const scene::MeshRenderer& mr)
        {
            renderer::GpuMesh* mesh = mr.mesh.Get();
            if (mesh == nullptr || mesh->Ready())
            {
                return;
            }
            for (const renderer::GpuMesh* known : pending)
            {
                if (known == mesh)
                {
                    return;  // several entities share a mesh
                }
            }
            pending.Push(mesh);
        });
    if (pending.Empty() || device_ == nullptr)
    {
        return;
    }
    device_->BeginFrame();
    rhi::CommandList* list = device_->CreateCommandList();
    if (list == nullptr)
    {
        device_->EndFrame();
        return;
    }
    list->Begin();
    for (renderer::GpuMesh* mesh : pending)
    {
        mesh->RecordPrepare(list);
    }
    list->End();
    const Array<rhi::CommandList*, 1> lists = {list};
    const bool submitted = device_->Submit(lists.Data(), 1) != 0;
    device_->EndFrame();
    device_->WaitIdle();
    if (submitted)
    {
        for (renderer::GpuMesh* mesh : pending)
        {
            mesh->MarkReady();
        }
    }
}

Vec3 GameWorld::DrawnPosition() const
{
    const ecs::WorldTransform* transform = world_->Peek<ecs::WorldTransform>(player_.prop->parts[0]);
    return Vec3(transform->matrix.col[3].x, transform->matrix.col[3].y, transform->matrix.col[3].z);
}

f32 GameWorld::DrawnYaw() const
{
    const ecs::WorldTransform* transform = world_->Peek<ecs::WorldTransform>(player_.prop->parts[0]);
    return Atan2(transform->matrix.col[2].x, transform->matrix.col[2].z);
}

u64 GameWorld::StateHash() const
{
    u64 hash = world_->Resource<physics::PhysicsWorld>().StateHash();
    const auto actor = [&](const Actor& a)
    {
        hash = Mix(Mix(Mix(Mix(hash, a.position.x), a.position.y), a.position.z), static_cast<f64>(a.health));
        for (const ecs::Entity part : a.prop->parts)
        {
            const animation::AnimationPlayer* player = world_->Peek<animation::AnimationPlayer>(part);
            hash = Mix(Mix(hash, static_cast<f64>(player->clip)), player->time);
        }
    };
    actor(player_);
    hash = Mix(hash, yaw_);
    for (const UniquePtr<Actor>& enemy : enemies_)
    {
        actor(*enemy);
        hash = Mix(Mix(hash, enemy->yaw), enemy->aware ? 1.0 : 0.0);
    }
    hash = Mix(Mix(Mix(hash, static_cast<f64>(phase_)), left_), static_cast<f64>(wave_));
    for (const Door& door : doors_)
    {
        hash = Mix(Mix(hash, door.open), door.locked ? 1.0 : 0.0);
    }
    const u64 crowd = navigation_->StateHash();
    hash = Mix(Mix(hash, static_cast<f64>(crowd >> 32)), static_cast<f64>(crowd & 0xFFFFFFFFu));
    for (u32 weapon = 0; weapon < kWeapons; ++weapon)
    {
        const Weapon w = static_cast<Weapon>(weapon);
        hash = Mix(Mix(hash, arsenal_.Magazine(w)), arsenal_.Reserve(w));
    }
    hash = Mix(Mix(Mix(hash, static_cast<f64>(arsenal_.Current())), arsenal_.Cooldown()), arsenal_.ReloadLeft());
    for (const Projectile& projectile : projectiles_)
    {
        if (projectile.live)
        {
            hash = Mix(Mix(Mix(hash, projectile.position.x), projectile.position.y), projectile.position.z);
            hash = Mix(Mix(Mix(hash, projectile.velocity.x), projectile.velocity.y), projectile.velocity.z);
            hash = Mix(Mix(hash, projectile.reach), static_cast<f64>(projectile.damage));
        }
    }
    for (const Pickup& pickup : pickups_)
    {
        hash = Mix(hash, pickup.taken ? 1.0 : 0.0);
    }
    return hash;
}

}  // namespace game
