// The level's side of the game's world: its doors, its crates, what its rules script says and the enemies that sends.
#include "game_world.h"

#include "navigation/nav_query.h"

#include "actor_components.h"
#include "algorithm.h"
#include "enemy_types.h"
#include "math/geometry.h"
#include "math/quaternion.h"
#include "navigation/nav_components.h"
#include "physics/sync.h"

namespace game
{

namespace
{

constexpr f32 kStartReach = 2.5f;   // of the reactor's console, as `level.lua` has it
constexpr f32 kRoom = 0.9f;         // metres an arriving enemy needs from another body
constexpr f32 kBeside = 1.3f;       // and how far aside it arrives where there is none
constexpr f32 kDoorReach = 3.0f;    // metres a body is noticed by a door from
constexpr f32 kDoorSlack = 0.5f;    // and lost by, further
constexpr f32 kDoorSpeed = 2.5f;    // of its opening, per second
constexpr f32 kDoorDrop = 3.1f;     // metres the leaf sinks
constexpr f32 kCrateMass = 30.0f;   // kilograms
constexpr f32 kCrateStep = 0.2f;    // metres a crate moves before the navigation mesh is cut again
constexpr f32 kCrateTurn = 0.997f;  // and the dot of the turns, under which it is

// What comes, when and where, while the reactor starts: `enemy_wave_<place>`.
constexpr struct
{
    i32 wave;
    EnemyKind kind;
    u32 place;
} kWaveEnemies[] = {{1, EnemyKind::Skitterer, 0}, {1, EnemyKind::Skitterer, 1}, {2, EnemyKind::Trooper, 0},
                    {2, EnemyKind::Drone, 1},     {3, EnemyKind::Trooper, 2},   {3, EnemyKind::Skitterer, 0},
                    {3, EnemyKind::Skitterer, 1}};

Vec3 Narrow(const Vec3d& at)
{
    return Vec3(static_cast<f32>(at.x), static_cast<f32>(at.y), static_cast<f32>(at.z));
}

bool Near(const Vec3& a, const Vec3& b, f32 reach)
{
    const f32 x = a.x - b.x;
    const f32 z = a.z - b.z;
    return x * x + z * z < reach * reach;
}

}  // namespace

bool GameWorld::BuildNavigationCache()
{
    if (nav::BinTriangles(nav_grid_, nav_triangles_, nullptr, &nav_bins_) != nav::Status::Ok)
    {
        return Fail("the level's boxes could not be sorted into the navigation tiles");
    }
    nav::TileCacheConfig config;
    // One tile a tick: all of them are looked at again after a save or a load, and more in one tick would be seen.
    config.rebuilds_per_frame = 1;
    nav_cache_ = MakeUnique<nav::TileCache>(&nav_mesh_, &nav_grid_, &nav_triangles_, &nav_bins_, nav_agent_,
                                            Span<const nav::AreaVolume>(), config, nullptr);
    navigation_->SetTileCache(nav_cache_.Get());
    return true;
}

bool GameWorld::SpawnDoorsAndCrates()
{
    struct Named
    {
        String<HeapAllocator> name{HeapAllocator::Default()};
        ecs::Entity entity;
    };
    Vector<Named> named;
    world_->Query<ecs::Read<asset::EntityName>>().ForEach(
        [&](ecs::Entity entity, const asset::EntityName& name)
        {
            const StringView text = name.name.View();
            if (text.StartsWith(StringView("door_")) || text.StartsWith(StringView("crate")))
            {
                Named found;
                found.name = String<HeapAllocator>(HeapAllocator::Default(), text);
                found.entity = entity;
                named.Push(Move(found));
            }
        });
    // By name, so that the order does not rest on how the world keeps them.
    Sort(named, [](const Named& a, const Named& b) { return a.name.View().Compare(b.name.View()) < 0; });
    const auto find = [&named](StringView name)
    {
        for (const Named& one : named)
        {
            if (one.name.View() == name)
            {
                return one.entity;
            }
        }
        return ecs::Entity();
    };
    for (const Named& one : named)
    {
        const StringView name = one.name.View();
        if (!name.EndsWith(StringView("_block")))
        {
            continue;
        }
        const StringView stem = name.Substring(0, name.Length() - 6);
        const ecs::Entity block = one.entity;
        const asset::StaticCollider* source = world_->Peek<asset::StaticCollider>(block);
        const ecs::LocalTransform* at = world_->Peek<ecs::LocalTransform>(block);
        if (source == nullptr || at == nullptr)
        {
            return Fail("a door or a crate has no collider");
        }
        const Vec3 half = source->half_extents;
        physics::Collider collider;
        collider.layer = kWallLayer;
        collider.shape = physics::Shape::MakeBox(half);
        collider.material.friction = source->friction;
        collider.material.restitution = source->restitution;
        if (name.StartsWith(StringView("door_")))
        {
            String<HeapAllocator> leaf(HeapAllocator::Default(), stem);
            leaf.Append(StringView("_leaf"));
            Door door;
            door.block = block;
            door.leaf = find(leaf.View());
            door.at = Narrow(at->position);
            door.half = half;
            door.locked = stem == StringView("door_reactor");
            physics::RigidBody body;
            body.type = physics::BodyType::Static;
            if (!door.leaf.IsValid() || world_->Add(block, body) != ecs::Status::Ok ||
                world_->Add(block, collider) != ecs::Status::Ok)
            {
                return Fail("a door could not be made");
            }
            // Only a locked one is in the way of a route: the others open to whoever comes.
            if (!door.locked)
            {
                world_->Remove<nav::NavObstacle>(block);
            }
            doors_.Push(door);
            continue;
        }
        Crate crate;
        crate.body = block;
        crate.drawn = find(stem);
        const ecs::LocalTransform* drawn = crate.drawn.IsValid() ? world_->Peek<ecs::LocalTransform>(crate.drawn)
                                                                 : nullptr;
        const nav::NavObstacle* cut = world_->Peek<nav::NavObstacle>(block);
        if (drawn == nullptr || cut == nullptr)
        {
            return Fail("a crate has no model or no obstacle");
        }
        crate.offset = Narrow(drawn->position) - Narrow(at->position);
        crate.body_rest = at->rotation;
        crate.drawn_rest = drawn->rotation;
        const nav::NavObstacle obstacle = *cut;
        ecs::LocalTransform placed = *at;
        world_->Remove<nav::NavObstacle>(block);
        crate.obstacle = world_->Create(placed, ecs::WorldTransform{}, obstacle);
        physics::RigidBody body;
        body.type = physics::BodyType::Dynamic;
        body.mass = kCrateMass;
        body.linear_damping = 2.0f;  // it stops soon after the shove
        body.angular_damping = 2.0f;
        if (world_->Add(block, body) != ecs::Status::Ok || world_->Add(block, collider) != ecs::Status::Ok)
        {
            return Fail("a crate could not be made");
        }
        crates_.Push(crate);
    }
    return true;
}

bool GameWorld::SpawnRules()
{
    script::Value params = script::Value::MakeMap();
    params.Set("player", script::Value::FromEntity(player_.body));
    params.Set("terminal", script::Value::FromVec3(terminal_));
    script::ScriptComponent rules(StringView("level"));
    rules.params = Move(params);
    rules_ = world_->Create(ecs::LocalTransform{}, ecs::WorldTransform{}, GameRules{});
    if (world_->Add(rules_, Move(rules)) != ecs::Status::Ok)
    {
        return Fail("the level's rules could not be set up");
    }
    return true;
}

void GameWorld::UpdateDoors(f32 seconds)
{
    for (Door& door : doors_)
    {
        // An open door waits until they are a little further off, so it does not flap at the edge.
        const f32 reach = door.wanted ? kDoorReach + kDoorSlack : kDoorReach;
        bool near = player_.health != 0 && Near(position_, door.at, reach);
        for (const UniquePtr<Actor>& enemy : enemies_)
        {
            near = near || (enemy->health != 0 && Near(enemy->position, door.at, reach));
        }
        // One left in the doorway holds it open.
        for (const Crate& crate : crates_)
        {
            near = near || Near(Narrow(world_->Peek<ecs::LocalTransform>(crate.body)->position), door.at, 1.8f);
        }
        const bool wanted = near && !door.locked;
        if (wanted != door.wanted)
        {
            door.wanted = wanted;
            AddCue(wanted ? Cue::Kind::DoorOpen : Cue::Kind::DoorClose, door.at, Vec3(0.0f, 1.0f, 0.0f), false);
        }
        const f32 to = door.open + (wanted ? kDoorSpeed : -kDoorSpeed) * seconds;
        const f32 open = to > 1.0f ? 1.0f : to < 0.0f ? 0.0f : to;
        if (open == door.open)
        {
            continue;
        }
        ecs::LocalTransform* leaf = world_->Get<ecs::LocalTransform>(door.leaf);
        leaf->position.y -= static_cast<f64>((open - door.open) * kDoorDrop);
        door.open = open;
        const bool solid = open < 0.5f;
        if (solid == door.solid)
        {
            continue;
        }
        door.solid = solid;
        if (solid)
        {
            physics::RigidBody body;
            body.type = physics::BodyType::Static;
            physics::Collider collider;
            collider.layer = kWallLayer;
            collider.shape = physics::Shape::MakeBox(door.half);
            world_->Add(door.block, body);
            world_->Add(door.block, collider);
        }
        else
        {
            world_->Remove<physics::Collider>(door.block);
            world_->Remove<physics::RigidBody>(door.block);
        }
    }
}

void GameWorld::UpdateCrates()
{
    for (const Crate& crate : crates_)
    {
        const ecs::LocalTransform body = *world_->Peek<ecs::LocalTransform>(crate.body);
        const Quaternion turned = body.rotation * crate.body_rest.Conjugate();
        ecs::LocalTransform* drawn = world_->Get<ecs::LocalTransform>(crate.drawn);
        const Vec3 at = Narrow(body.position) + turned.RotateVector(crate.offset);
        drawn->position = Vec3d(at.x, at.y, at.z);
        drawn->rotation = turned * crate.drawn_rest;
        ecs::LocalTransform* cut = world_->Get<ecs::LocalTransform>(crate.obstacle);
        const Vec3 moved = Narrow(body.position) - Narrow(cut->position);
        const Quaternion& a = body.rotation;
        const Quaternion& b = cut->rotation;
        const f32 alike = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
        if (moved.Length() > kCrateStep || Abs(alike) < kCrateTurn)
        {
            cut->position = body.position;
            cut->rotation = body.rotation;
        }
    }
}

StringView GameWorld::UsePrompt() const
{
    if (player_.health == 0)
    {
        return StringView();
    }
    if (phase_ == LevelPhase::Explore)
    {
        for (const Pickup& pickup : pickups_)
        {
            if (pickup.kind == PickupKind::Keycard && !pickup.taken && Near(position_, pickup.position, kUseReach))
            {
                return StringView("E  take the access code");
            }
        }
    }
    else if (phase_ == LevelPhase::Alarm && Near(position_, terminal_, kStartReach))
    {
        return StringView("E  start the reactor");
    }
    return StringView();
}

u32 GameWorld::TerminalsShown() const
{
    u32 shown = 0;
    for (const Pickup& pickup : pickups_)
    {
        shown += pickup.kind == PickupKind::Keycard && pickup.prop->shown ? 1 : 0;
    }
    return shown;
}

Vec3 GameWorld::CratePosition(u32 crate) const
{
    return Narrow(world_->Peek<ecs::LocalTransform>(crates_[crate].body)->position);
}

void GameWorld::PushCrate(u32 crate, const Vec3& velocity)
{
    physics::PhysicsWorld& physics = world_->Resource<physics::PhysicsWorld>();
    const physics::BodyLink* link = world_->Peek<physics::BodyLink>(crates_[crate].body);
    ENGINE_ASSERT(link != nullptr, "a crate has no body");
    physics::Velocity moving;
    moving.linear = velocity;
    static_cast<void>(physics.SetVelocity(link->id, moving));
}

bool GameWorld::SpawnEnemy(EnemyKind kind, const Vec3& floor, const Vector<Vec3>& route, bool alerted, bool hunts)
{
    const u32 type = static_cast<u32>(kind);
    UniquePtr<Actor> enemy = MakeUnique<Actor>();
    enemy->kind = kind;
    enemy->model = type + 1;
    // Not inside whoever stands there: the nearest free place beside it.
    Vec3 place = floor;
    constexpr f32 kSteps[][2] = {{0, 0}, {1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {-1, -1}, {1, -1}, {-1, 1}};
    for (const auto& step : kSteps)
    {
        place = floor + Vec3(step[0] * kBeside, 0.0f, step[1] * kBeside);
        if (!Occupied(place))
        {
            break;
        }
    }
    if (!SpawnActor(enemy.Get(), kEnemyTypes[type].prefab, place, kEnemyTypes[type].health))
    {
        return false;
    }
    enemies_.Push(Move(enemy));
    return GiveMind(static_cast<u32>(enemies_.Size() - 1), route, alerted, hunts);
}

bool GameWorld::SpawnEnemyActor(Actor* enemy)
{
    const EnemyType& type = kEnemyTypes[static_cast<u32>(enemy->kind)];
    return SpawnActor(enemy, type.prefab, Vec3(0.0f, 0.0f, 0.0f), type.health);
}

u32 GameWorld::AddCrowd(u32 count)
{
    constexpr f32 kApart = 0.75f;                                                  // metres between two places
    constexpr f32 kAway = 8.0f;                                                    // and from the player
    constexpr f32 kWest = -40.0f, kEast = 40.0f, kNorth = -40.0f, kSouth = 30.0f;  // all of the station
    nav::NavMeshQuery query(&nav_mesh_, 256);
    const nav::Filter filter;
    const Vec3 around(0.2f, 1.0f, 0.2f);
    Vector<Vec3> places;
    for (f32 z = kNorth; z <= kSouth; z += kApart)
    {
        for (f32 x = kWest; x <= kEast; x += kApart)
        {
            const Vec3 wanted(x, 0.0f, z);
            nav::PolyRef poly;
            Vec3 on;
            if (query.FindNearestPoly(wanted, around, filter, &poly, &on) == nav::Status::Ok &&
                !Near(position_, wanted, kAway))
            {
                places.Push(wanted);
            }
        }
    }
    unharmed_ = true;
    u32 added = 0;
    const Vector<Vec3> no_route;
    for (u32 i = 0; i < count && i < places.Size(); ++i)
    {
        // Every so many of the places, so that fewer than all of them are still spread over the floor.
        const usize at = static_cast<usize>(i) * places.Size() / (count < places.Size() ? count : places.Size());
        if (Occupied(places[at]) || !SpawnEnemy(static_cast<EnemyKind>(i % 3), places[at], no_route, true, true))
        {
            continue;
        }
        ++added;
    }
    PrepareMeshes();
    return added;
}

bool GameWorld::Occupied(const Vec3& floor) const
{
    bool taken = player_.health != 0 && Near(position_, floor, kRoom);
    for (const UniquePtr<Actor>& enemy : enemies_)
    {
        taken = taken || (enemy->health != 0 && Near(enemy->position, floor, kRoom));
    }
    return taken;
}

void GameWorld::FollowRules()
{
    const GameRules rules = *world_->Peek<GameRules>(rules_);
    LevelPhase phase = static_cast<LevelPhase>(rules.phase);
    // The script decides before the tick's attacks land: one they fell to has not won.
    if (phase == LevelPhase::Won && player_.health == 0)
    {
        phase = LevelPhase::Lost;
    }
    left_ = rules.left;
    if (phase != phase_)
    {
        phase_ = phase;
        if (phase == LevelPhase::Alarm)
        {
            AddCue(Cue::Kind::Alarm, position_, Vec3(0.0f, 1.0f, 0.0f), true);
            for (Door& door : doors_)
            {
                if (door.locked)
                {
                    door.locked = false;
                    world_->Remove<nav::NavObstacle>(door.block);
                }
            }
            // The hub wakes.
            for (u32 i = 0; i < hub_places_.Size(); ++i)
            {
                static_cast<void>(SpawnEnemy(i % 2 == 0 ? EnemyKind::Drone : EnemyKind::Skitterer, hub_places_[i],
                                             Vector<Vec3>(), true, false));
            }
        }
        else if (phase == LevelPhase::Holdout)
        {
            AddCue(Cue::Kind::Reactor, terminal_, Vec3(0.0f, 1.0f, 0.0f), false);
        }
        else if (phase == LevelPhase::Won)
        {
            AddCue(Cue::Kind::Won, position_, Vec3(0.0f, 1.0f, 0.0f), true);
        }
    }
    while (wave_ < rules.wave)
    {
        ++wave_;
        for (const auto& comes : kWaveEnemies)
        {
            if (comes.wave == wave_ && comes.place < wave_places_.Size())
            {
                static_cast<void>(SpawnEnemy(comes.kind, wave_places_[comes.place], Vector<Vec3>(), true, true));
            }
        }
    }
}

}  // namespace game
