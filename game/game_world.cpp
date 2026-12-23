// The game's world. See game_world.h.
#include "game_world.h"

#include "asset/cpu_loaders.h"
#include "asset/level.h"
#include "asset/pak.h"
#include "asset/resource_table.h"
#include "cstr/format.h"
#include "containers/array.h"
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

constexpr f32 kHalfHeight = 0.9f;  // the character's capsule is 1.8 m
constexpr f32 kWalkSpeed = 3.2f;
constexpr f32 kSprintSpeed = 5.5f;
constexpr f32 kFadeSeconds = 0.2f;
// Where the held weapon's muzzle (the model's origin) is from the eye: right, down and ahead. That is inside the body's
// radius, so it never pokes through a wall.
constexpr f32 kHoldRight = 0.11f;
constexpr f32 kHoldDown = 0.11f;
constexpr f32 kHoldAhead = 0.36f;
constexpr const char* kGaitClips[3] = {"idle", "walk", "sprint"};

u64 Mix(u64 hash, f64 value)
{
    u64 bits = 0;
    MemCopy(&bits, &value, sizeof(bits));
    return (hash ^ bits) * 1099511628211ull;
}

}  // namespace

GameWorld::~GameWorld()
{
    if (world_.Get() != nullptr)
    {
        characters_.Reset();
        scene::DestroyLevel(&weapon_prefab_, *world_, index_);
        scene::DestroyLevel(&player_prefab_, *world_, index_);
        scene::DestroyLevel(&station_, *world_, index_);
    }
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
    asset::ResourceTable names;
    if (!io::Path::Parse(pak, io::NativePathStyle(), &path) ||
        io::File::Open(path, io::OpenMode::Read, io::kOpenNone, &file).Failed() ||
        asset::PakReader::Open(Move(file), types_, 0, &reader).Failed() || reader.ReadNames(types_, &names).Failed() ||
        asset::PakBackend::Open(path, types_, 0, &backend_).Failed())
    {
        return Fail("the game's pak could not be opened");
    }
    if (storage::RegisterBuiltinComponents(&registry_).Failed() ||
        asset::RegisterLevelComponents(&registry_).Failed() ||
        animation::RegisterAnimationComponents(&registry_).Failed() ||
        scene::RegisterSceneComponents(&registry_).Failed() || !nav::RegisterNavComponents(&registry_))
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

    const struct
    {
        const char* level;
        scene::SpawnedLevel* into;
    } levels[] = {
        {"/levels/station", &station_}, {"/prefabs/player", &player_prefab_}, {"/prefabs/viewmodel", &weapon_prefab_}};
    for (const auto& level : levels)
    {
        asset::ResourceId id;
        if (!names.Resolve(StringView(level.level), &id) ||
            scene::SpawnLevel(*manager_, id, registry_, *world_, index_, level.into).Failed())
        {
            return Fail("a level or prefab of the game could not be loaded");
        }
    }
    scene::LightSource ambient;
    ambient.type = renderer::LightType::Ambient;
    ambient.color = Vec3(0.55f, 0.6f, 0.7f);
    ambient.intensity = 0.35f;
    world_->Create(ecs::LocalTransform{}, ecs::WorldTransform{}, ambient);

    // The clips the player plays; the resolver finds them only while something holds them.
    for (u32 gait = 0; gait < 3; ++gait)
    {
        for (u32 skin = 0; skin < 2; ++skin)
        {
            Array<char, 96> clip_path;
            FormatTo(clip_path.Data(), clip_path.Size(), "/models/character-male-a/clips/%s_skin%u", kGaitClips[gait],
                     skin);
            asset::ResourceId id;
            asset::Handle<asset::ClipView> handle;
            if (!names.Resolve(StringView(clip_path.Data()), &id) ||
                manager_->Load<asset::ClipView>(id, &handle).Failed())
            {
                return Fail("a clip of the player could not be loaded");
            }
            clip_ids_[gait][skin] = id.Value();
            clips_.Push(Move(handle));
        }
    }
    resolver_ = MakeUnique<animation::ManagerResolver>(manager_.Get());
    animation_ = MakeUnique<animation::AnimationSystem>(resolver_.Get());
    if (!SpawnColliders() || !SetUpPlayer())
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
    Vector<ecs::Entity> doors;
    world_->Query<ecs::Read<asset::EntityName>>().ForEach(
        [&](ecs::Entity entity, const asset::EntityName& name)
        {
            const StringView text = name.name.View();
            if (text.StartsWith(StringView("door_")) &&
                (text.EndsWith(StringView("_leaf")) || text.EndsWith(StringView("_block"))))
            {
                doors.Push(entity);
            }
            else if (world_->Peek<asset::StaticCollider>(entity) != nullptr)
            {
                entities.Push(entity);
            }
        });
    // The doors have no behaviour yet: their leaves are not drawn and do not block.
    for (const ecs::Entity entity : doors)
    {
        if (world_->Add(entity, scene::Hidden{}) != ecs::Status::Ok)
        {
            return Fail("a door could not be hidden");
        }
    }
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
        collider.shape = physics::Shape::MakeBox(source.half_extents);
        collider.material.friction = source.friction;
        collider.material.restitution = source.restitution;
        if (world_->Add(entity, body) != ecs::Status::Ok || world_->Add(entity, collider) != ecs::Status::Ok)
        {
            return Fail("a collider could not be added");
        }
    }
    return true;
}

bool GameWorld::SetUpPlayer()
{
    Vec3 start(0.0f, 0.0f, 0.0f);
    bool found = false;
    u32 skins = 0;
    world_->Query<ecs::Read<asset::EntityName>, ecs::Read<ecs::LocalTransform>>().ForEach(
        [&](ecs::Entity entity, const asset::EntityName& name, const ecs::LocalTransform& t)
        {
            const StringView text = name.name.View();
            if (text == StringView("player_start"))
            {
                start = Vec3(static_cast<f32>(t.position.x), static_cast<f32>(t.position.y),
                             static_cast<f32>(t.position.z));
                found = true;
            }
            else if (text == StringView("player_visual"))
            {
                visual_ = entity;
            }
            else if (text == StringView("player_body") || text == StringView("player_head"))
            {
                skins_[text == StringView("player_head") ? 1 : 0] = entity;
                ++skins;
            }
        });
    u32 parts = 0;
    world_->Query<ecs::Read<asset::EntityName>>().ForEach(
        [&](ecs::Entity entity, const asset::EntityName& name)
        {
            const StringView text = name.name.View();
            if (text == StringView("viewmodel"))
            {
                weapon_ = entity;
            }
            else if (text.StartsWith(StringView("viewmodel_")) && parts < 3)
            {
                weapon_parts_[parts++] = entity;
            }
        });
    if (parts != 3 || world_->Get<ecs::LocalTransform>(weapon_) == nullptr)
    {
        return Fail("the weapon's prefab does not have its parts");
    }
    // It goes with the camera of each frame, never between two ticks.
    history_.Unblend(weapon_);
    for (const ecs::Entity part : weapon_parts_)
    {
        history_.Unblend(part);
        if (world_->Add(part, scene::Hidden{}) != ecs::Status::Ok)
        {
            return Fail("the weapon could not be put away");
        }
    }
    if (!found || skins != 2 || world_->Get<ecs::LocalTransform>(visual_) == nullptr)
    {
        return Fail("the level and the prefab do not have the player's parts");
    }
    // A skin's width above the floor: a capsule that starts touching it cannot move along it.
    physics::CharacterConfig config;
    ecs::LocalTransform at;
    at.position = Vec3d(start.x, start.y + kHalfHeight + config.skin_width, start.z);
    player_ = world_->Create(at, ecs::WorldTransform{});
    if (!characters_->Add(player_, config, at.position))
    {
        return Fail("the player's body could not be made");
    }
    position_ = previous_ = start;
    ecs::LocalTransform* visual = world_->Get<ecs::LocalTransform>(visual_);
    visual->position = Vec3d(start.x, start.y, start.z);
    visual->rotation = Quaternion::FromAxisAngle(Vec3(0.0f, 1.0f, 0.0f), yaw_);
    return true;
}

void GameWorld::Animate(Gait gait)
{
    if (gait == gait_)
    {
        return;
    }
    gait_ = gait;
    for (u32 skin = 0; skin < 2; ++skin)
    {
        animation::AnimationPlayer* player = world_->Get<animation::AnimationPlayer>(skins_[skin]);
        if (player == nullptr)
        {
            continue;
        }
        player->fade_clip = player->clip;
        player->fade_time = player->time;
        player->fade_sampler = Move(player->sampler);
        player->fade_total = kFadeSeconds;
        player->fade_elapsed = 0.0f;
        player->clip = clip_ids_[static_cast<u32>(gait)][skin];
        player->time = 0.0f;
        player->sampler = animation::SamplerState();
        player->started = false;
    }
}

void GameWorld::Tick(const PlayerControls& controls, f64 seconds, u64 nanos, jobs::Scheduler* scheduler)
{
    history_.Record(*world_);
    Vec3 wish(controls.move_x, 0.0f, controls.move_z);
    const f32 length = Sqrt(wish.x * wish.x + wish.z * wish.z);
    if (length > 1.0f)
    {
        wish = wish * (1.0f / length);
    }
    characters_->SetMove(player_, wish * (controls.sprint ? kSprintSpeed : kWalkSpeed));

    world_->Resource<physics::PhysicsWorld>().SetScheduler(scheduler);
    sim::TickWorld systems;
    systems.world = world_.Get();
    systems.schedule = schedule_.Get();
    systems.animation = animation_.Get();
    systems.characters = characters_.Get();
    systems.scheduler = scheduler;
    sim::SystemStages stages(systems);
    sim::Tick(stages, sim::TickTime{seconds, nanos, true});

    previous_ = position_;
    const ecs::LocalTransform* body = world_->Peek<ecs::LocalTransform>(player_);
    position_ = Vec3(static_cast<f32>(body->position.x), static_cast<f32>(body->position.y) - kHalfHeight,
                     static_cast<f32>(body->position.z));
    // The gait follows what the body did, not what was asked: a player walking into a wall stands.
    const Vec3 moved = position_ - previous_;
    const f32 speed = seconds > 0.0 ? Sqrt(moved.x * moved.x + moved.z * moved.z) / static_cast<f32>(seconds) : 0.0f;
    Animate(speed < 0.4f ? Gait::Idle : speed < (kWalkSpeed + kSprintSpeed) * 0.5f ? Gait::Walk : Gait::Sprint);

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
    ecs::LocalTransform* visual = world_->Get<ecs::LocalTransform>(visual_);
    visual->position = Vec3d(position_.x, position_.y, position_.z);
    visual->rotation = Quaternion::FromAxisAngle(Vec3(0.0f, 1.0f, 0.0f), yaw_);
    transforms_->RunSimulation(*world_, static_cast<f32>(seconds));
}

void GameWorld::Hold(const renderer::Camera* held)
{
    const bool holding = held != nullptr;
    if (holding != holding_)
    {
        holding_ = holding;
        for (const ecs::Entity part : weapon_parts_)
        {
            const ecs::Status status = holding ? world_->Remove<scene::Hidden>(part)
                                               : world_->Add(part, scene::Hidden{});
            ENGINE_ASSERT(status == ecs::Status::Ok, "the weapon's part could not be shown or hidden");
        }
        for (const ecs::Entity skin : skins_)
        {
            const ecs::Status status = holding ? world_->Add(skin, scene::Hidden{})
                                               : world_->Remove<scene::Hidden>(skin);
            ENGINE_ASSERT(status == ecs::Status::Ok, "the player's body could not be shown or hidden");
        }
    }
    if (!holding)
    {
        return;
    }
    const Vec3 ahead = held->Forward();
    const Vec3 at = held->position + held->Right() * kHoldRight - held->Up() * kHoldDown + ahead * kHoldAhead;
    ecs::LocalTransform* weapon = world_->Get<ecs::LocalTransform>(weapon_);
    weapon->position = Vec3d(at.x, at.y, at.z);
    // The model points along -Z (the muzzle at its origin, the stock behind): turned to the camera's heading, then
    // tipped to its pitch.
    weapon->rotation = Quaternion::FromAxisAngle(Vec3(0.0f, 1.0f, 0.0f), Atan2(ahead.x, ahead.z) + 3.14159265f) *
                       Quaternion::FromAxisAngle(Vec3(1.0f, 0.0f, 0.0f), Asin(ahead.y));
    transforms_->RunSimulation(*world_, 0.0f);
}

bool GameWorld::WeaponDrawn() const
{
    return !world_->Has<scene::Hidden>(weapon_parts_[0]);
}

bool GameWorld::BodyDrawn() const
{
    return !world_->Has<scene::Hidden>(skins_[0]);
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
    const ecs::WorldTransform* transform = world_->Peek<ecs::WorldTransform>(skins_[0]);
    return Vec3(transform->matrix.col[3].x, transform->matrix.col[3].y, transform->matrix.col[3].z);
}

f32 GameWorld::DrawnYaw() const
{
    const ecs::WorldTransform* transform = world_->Peek<ecs::WorldTransform>(skins_[0]);
    return Atan2(transform->matrix.col[2].x, transform->matrix.col[2].z);
}

u64 GameWorld::StateHash() const
{
    u64 hash = world_->Resource<physics::PhysicsWorld>().StateHash();
    hash = Mix(Mix(Mix(Mix(hash, position_.x), position_.y), position_.z), yaw_);
    for (const ecs::Entity skin : skins_)
    {
        const animation::AnimationPlayer* player = world_->Peek<animation::AnimationPlayer>(skin);
        hash = Mix(Mix(hash, static_cast<f64>(player->clip)), player->time);
    }
    return hash;
}

}  // namespace game
