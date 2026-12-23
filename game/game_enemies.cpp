// The enemies' side of the game's world: the mesh they walk, the script they think with, and how their bodies follow
// what the script and the crowd want.
#include "game_world.h"

#include "actor_components.h"
#include "actor_shape.h"
#include "asset/script_blob.h"
#include "containers/shared_bytes.h"
#include "math/quaternion.h"
#include "navigation/nav_blob.h"
#include "navigation/nav_components.h"
#include "scene/components.h"

namespace game
{

namespace
{

constexpr f32 kEnemySpeed[3] = {1.6f, 3.5f, 2.6f};  // drone, skitterer, trooper, metres per second
constexpr f32 kEnemyTurn = 6.0f;                    // radians per second
constexpr f32 kHalfCircle = 3.14159265f;

}  // namespace

bool GameWorld::LoadNavigation()
{
    asset::ResourceId id;
    UniquePtr<asset::ResourceReader> reader;
    Vector<byte> bytes;
    if (!names_.Resolve(StringView("/navigation/station"), &id) || backend_->Open(id, &reader).Failed())
    {
        return Fail("the station's navigation mesh is not in the pak");
    }
    bytes.Resize(static_cast<usize>(reader->Size()));
    nav::NavBlobView view;
    if (reader->ReadAt(0, bytes.Data(), bytes.Size()).Failed() ||
        view.Open(CopyShared(ByteSpan(bytes.Data(), bytes.Size())), types_) != nav::Status::Ok ||
        nav_mesh_.LoadBlob(view) != nav::Status::Ok)
    {
        return Fail("the station's navigation mesh could not be read");
    }
    nav::NavSystemConfig config;
    config.spatial = false;
    // A body's centre is a metre over the floor its agent is on.
    config.resync_distance = 1.6f;
    navigation_ = MakeUnique<nav::NavSystem>(&nav_mesh_, nullptr, config);
    nav_services_.mesh = &nav_mesh_;
    runtime_->Services().extensions[script::kServiceNavigation] = &nav_services_;
    return true;
}

bool GameWorld::LoadEnemyScripts()
{
    asset::ResourceId id;
    scripts_ = MakeUnique<script::ScriptAssets>(&runtime_->Scripts(), manager_.Get());
    if (!names_.Resolve(StringView("/scripts/enemy"), &id) || scripts_->Add(id).Failed())
    {
        return Fail("the enemies' script could not be loaded");
    }
    return true;
}

bool GameWorld::GiveMind(u32 number, const Vector<Vec3>& route)
{
    Actor* enemy = enemies_[number].Get();
    nav::NavAgent agent;
    agent.radius = 0.4f;
    agent.max_speed = kEnemySpeed[static_cast<u32>(enemy->kind)];
    agent.max_accel = 12.0f;
    agent.drive = nav::NavDrive::Controller;

    static constexpr const char* kKinds[3] = {"drone", "skitterer", "trooper"};
    script::Value params = script::Value::MakeMap();
    params.Set("kind", script::Value::FromText(StringView(kKinds[static_cast<u32>(enemy->kind)])));
    params.Set("player", script::Value::FromEntity(player_.body));
    script::Value points = script::Value::MakeArray();
    for (const Vec3& point : route)
    {
        points.Push(script::Value::FromVec3(Vec3(point.x, 0.0f, point.z)));
    }
    params.Set("route", Move(points));
    // Those who share a route start at different points of it.
    const i64 first = route.Empty() ? 1 : static_cast<i64>(number % route.Size()) + 1;
    params.Set("first", script::Value::FromInt(first));
    script::ScriptComponent mind(StringView("enemy"));
    mind.params = Move(params);

    if (world_->Add(enemy->body, agent) != ecs::Status::Ok ||
        world_->Add(enemy->body, EnemyMind()) != ecs::Status::Ok ||
        world_->Add(enemy->body, Move(mind)) != ecs::Status::Ok)
    {
        return Fail("an enemy could not be given a mind");
    }
    return true;
}

void GameWorld::DriveEnemies()
{
    for (const UniquePtr<Actor>& enemy : enemies_)
    {
        const nav::NavAgentState* agent = world_->Peek<nav::NavAgentState>(enemy->body);
        if (agent != nullptr)
        {
            characters_->SetMove(enemy->body, agent->desired_velocity);
        }
    }
}

void GameWorld::FollowEnemies(f32 seconds)
{
    const physics::CharacterConfig config;
    for (UniquePtr<Actor>& enemy : enemies_)
    {
        if (enemy->health == 0)
        {
            continue;
        }
        const ecs::LocalTransform* body = world_->Peek<ecs::LocalTransform>(enemy->body);
        const Vec3 at(static_cast<f32>(body->position.x),
                      static_cast<f32>(body->position.y) - kHalfHeight - config.skin_width,
                      static_cast<f32>(body->position.z));
        const Vec3 moved = at - enemy->position;
        enemy->position = at;
        const f32 speed = seconds > 0.0f ? Sqrt(moved.x * moved.x + moved.z * moved.z) / seconds : 0.0f;
        const f32 fastest = kEnemySpeed[static_cast<u32>(enemy->kind)];
        Animate(enemy.Get(), speed < 0.3f ? Gait::Idle : fastest > 3.0f ? Gait::Sprint : Gait::Walk);

        // It faces what it attends to; else the way it goes.
        const EnemyMind* mind = world_->Peek<EnemyMind>(enemy->body);
        const Vec3 toward = mind != nullptr && mind->looking ? mind->look - at : moved;
        if (toward.x * toward.x + toward.z * toward.z > 1.0e-6f)
        {
            f32 turn = Atan2(toward.x, toward.z) - enemy->yaw;
            turn = turn > kHalfCircle    ? turn - 2.0f * kHalfCircle
                   : turn < -kHalfCircle ? turn + 2.0f * kHalfCircle
                                         : turn;
            const f32 most = kEnemyTurn * seconds;
            enemy->yaw += turn > most ? most : turn < -most ? -most : turn;
            enemy->yaw = enemy->yaw > kHalfCircle    ? enemy->yaw - 2.0f * kHalfCircle
                         : enemy->yaw < -kHalfCircle ? enemy->yaw + 2.0f * kHalfCircle
                                                     : enemy->yaw;
        }
        if (mind != nullptr && mind->aware && !enemy->aware)
        {
            AddCue(Cue::Kind::Alert, at + Vec3(0.0f, 1.5f, 0.0f), Vec3(0.0f, 1.0f, 0.0f), false);
        }
        enemy->aware = mind != nullptr && mind->aware;
        Place(enemy->prop.Get(), at, Quaternion::FromAxisAngle(Vec3(0.0f, 1.0f, 0.0f), enemy->yaw));
        if (ActorBody* self = world_->Get<ActorBody>(enemy->body))
        {
            *self = ActorBody{enemy->yaw, enemy->health};
        }
    }
}

f32 GameWorld::EnemyYaw(u32 enemy) const
{
    return enemies_[enemy]->yaw;
}

bool GameWorld::EnemyAware(u32 enemy) const
{
    return enemies_[enemy]->aware;
}

}  // namespace game
