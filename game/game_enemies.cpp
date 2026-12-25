// The enemies' side of the game's world: the mesh they walk, the script they think with, and how their bodies follow
// what the script and the crowd want.
#include "game_world.h"

#include "actor_components.h"
#include "actor_shape.h"
#include "enemy_types.h"
#include "io/file.h"
#include "log/output.h"
#include "asset/script_blob.h"
#include "containers/hash.h"
#include "containers/shared_bytes.h"
#include "math/quaternion.h"
#include "navigation/nav_blob.h"
#include "navigation/nav_components.h"
#include "scene/components.h"

namespace game
{

namespace
{

constexpr f32 kEnemyGunLength = 0.72f;  // from the hand to the end of the barrel
constexpr f32 kEnemyTurn = 6.0f;        // radians per second
constexpr f32 kEnemyEyes = 1.5f;        // over the floor, what a ray leaves from

u64 TextMark(const Vector<u8>& text)
{
    Fnv1a64Builder hash;
    for (const u8 byte_of : text)
    {
        hash.AddByte(byte_of);
    }
    return hash.Value();
}

// A source as the minter stores it: no byte order mark, lines that end with a newline, and `module` asked for by its
// id.
String<HeapAllocator> StoredScript(const Vector<u8>& text, StringView module, asset::ResourceId id)
{
    String<HeapAllocator> plain(HeapAllocator::Default());
    const bool marked = text.Size() >= 3 && text[0] == 0xEF && text[1] == 0xBB && text[2] == 0xBF;
    for (usize i = marked ? 3 : 0; i < text.Size(); ++i)
    {
        if (text[i] != '\r')
        {
            plain.Append(static_cast<char>(text[i]));
        }
    }
    char hex[17];
    asset::FormatResourceId(id, hex);
    String<HeapAllocator> asked_for(HeapAllocator::Default(), StringView("__require(\""));
    asked_for.Append(StringView(hex, 16));
    asked_for.Append(StringView("\")"));
    const char* const forms[] = {"require('", "require(\"", "require '", "require \""};
    const char* const ends[] = {"')", "\")", "'", "\""};
    for (u32 form = 0; form < 4; ++form)
    {
        String<HeapAllocator> asked(HeapAllocator::Default(), StringView(forms[form]));
        asked.Append(module);
        asked.Append(StringView(ends[form]));
        String<HeapAllocator> out(HeapAllocator::Default());
        StringView rest = plain.View();
        for (usize at = rest.Find(asked.View()); at < rest.Length(); at = rest.Find(asked.View()))
        {
            out.Append(rest.Substring(0, at));
            out.Append(asked_for.View());
            rest = rest.Substring(at + asked.View().Length(), rest.Length() - at - asked.View().Length());
        }
        out.Append(rest);
        plain = Move(out);
    }
    return plain;
}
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
    nav_grid_ = view.Grid();
    nav_agent_ = view.Agent(0).agent;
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
    if (!names_.Resolve(StringView("/scripts/level"), &id) || scripts_->Add(id).Failed())
    {
        return Fail("the level's script could not be loaded");
    }
    return true;
}

bool GameWorld::GiveMind(u32 number, const Vector<Vec3>& route, bool alerted, bool hunts)
{
    Actor* enemy = enemies_[number].Get();
    enemy->route.Clear();
    for (const Vec3& point : route)
    {
        enemy->route.Push(point);
    }
    enemy->alerted = alerted;
    enemy->hunts = hunts;
    nav::NavAgent agent;
    agent.radius = 0.4f;
    const EnemyType& type = kEnemyTypes[static_cast<u32>(enemy->kind)];
    agent.max_speed = type.speed;
    agent.max_accel = 12.0f;
    agent.drive = nav::NavDrive::Controller;

    static constexpr const char* kAttacks[3] = {"ray", "melee", "shot"};
    script::Value told = script::Value::MakeMap();
    told.Set("name", script::Value::FromText(StringView(type.name)));
    told.Set("sight", script::Value::FromFloat(type.sight));
    told.Set("half_angle", script::Value::FromFloat(type.half_angle));
    told.Set("hearing", script::Value::FromFloat(type.hearing));
    told.Set("memory", script::Value::FromFloat(type.memory));
    told.Set("reaction", script::Value::FromFloat(type.reaction));
    told.Set("attack", script::Value::FromText(StringView(kAttacks[static_cast<u32>(type.attack)])));
    told.Set("range", script::Value::FromFloat(type.range));
    told.Set("windup", script::Value::FromFloat(type.windup));
    told.Set("cooldown", script::Value::FromFloat(type.cooldown));
    told.Set("hurt", script::Value::FromText(StringView(type.hurt)));
    script::Value params = script::Value::MakeMap();
    params.Set("type", Move(told));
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
    params.Set("alerted", script::Value::FromBool(alerted));
    params.Set("hunts", script::Value::FromBool(hunts));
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
            if (enemy->gun.Get() != nullptr)
            {
                Show(enemy->gun.Get(), false);
                HoldOut(*enemy, false);
            }
            continue;
        }
        const ecs::LocalTransform* body = world_->Peek<ecs::LocalTransform>(enemy->body);
        const Vec3 at(static_cast<f32>(body->position.x),
                      static_cast<f32>(body->position.y) - kHalfHeight - config.skin_width,
                      static_cast<f32>(body->position.z));
        const Vec3 moved = at - enemy->position;
        enemy->position = at;
        const f32 speed = seconds > 0.0f ? Sqrt(moved.x * moved.x + moved.z * moved.z) / seconds : 0.0f;
        const f32 fastest = kEnemyTypes[static_cast<u32>(enemy->kind)].speed;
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
        if (mind != nullptr)
        {
            enemy->state = static_cast<EnemyState>(mind->state);
            if (mind->windups > enemy->windups)
            {
                AddCue(Cue::Kind::WindUp, at + Vec3(0.0f, kEnemyEyes, 0.0f), Vec3(0.0f, 1.0f, 0.0f), false);
            }
            if (mind->attacks > enemy->attacks)
            {
                Attack(enemy.Get(), *mind);
            }
            enemy->windups = mind->windups;
            enemy->attacks = mind->attacks;
        }
        Place(enemy->prop.Get(), at, Quaternion::FromAxisAngle(Vec3(0.0f, 1.0f, 0.0f), enemy->yaw));
        if (enemy->gun.Get() != nullptr)
        {
            Show(enemy->gun.Get(), true);
            HoldOut(*enemy, true);
            PlaceGun(enemy->gun.Get(), at, enemy->yaw, 0.0f);
        }
        if (ActorBody* self = world_->Get<ActorBody>(enemy->body))
        {
            *self = ActorBody{enemy->yaw, enemy->health};
        }
    }
}

void GameWorld::Attack(Actor* enemy, const EnemyMind& mind)
{
    const EnemyType& type = kEnemyTypes[static_cast<u32>(enemy->kind)];
    const Vec3 from = enemy->position + Vec3(0.0f, kEnemyEyes, 0.0f);
    const Vec3 way = mind.aim - from;
    const f32 length = way.Length();
    if (player_.health == 0 || !(length > 0.001f))
    {
        return;
    }
    const Vec3 direction = way * (1.0f / length);
    // What is seen to shoot is the gun; what hits is still the line from the eyes, which is what was seen along.
    const Vec3 muzzle = GunPoint(enemy->position, enemy->yaw, kEnemyGunLength);
    Actor* struck = nullptr;
    f32 distance = 0.0f;
    Vec3 normal = Vec3(0.0f, 1.0f, 0.0f);
    switch (type.attack)
    {
    case EnemyAttack::Ray:
        AddCue(Cue::Kind::EnemyShot, muzzle, direction, false);
        if (Cast(enemy->body, from, direction, type.range * 1.5f, &struck, &distance, &normal))
        {
            if (struck == &player_)
            {
                Wound(type.damage);
            }
            else
            {
                Struck(struck, from + direction * distance, normal);
            }
        }
        break;
    case EnemyAttack::Melee:
    {
        const Vec3 apart = position_ - enemy->position;
        // Within reach, and nothing between.
        if (Sqrt(apart.x * apart.x + apart.z * apart.z) <= type.range + 0.3f &&
            Cast(enemy->body, from, direction, length + 0.5f, &struck, &distance, &normal) && struck == &player_)
        {
            Wound(type.damage);
        }
        break;
    }
    case EnemyAttack::Shot:
        for (Projectile& projectile : projectiles_)
        {
            if (projectile.live)
            {
                continue;
            }
            AddCue(Cue::Kind::EnemyShot, muzzle, direction, false);
            projectile.live = true;
            projectile.from = enemy->body;
            projectile.position = from;
            projectile.velocity = direction * type.shot_speed;
            projectile.reach = type.range * 2.0f;
            projectile.damage = type.damage;
            projectile.drawn_off = muzzle - from;
            projectile.flown = 0.0f;
            Show(projectile.prop.Get(), true);
            history_.Snap(projectile.prop->root);
            for (const ecs::Entity part : projectile.prop->parts)
            {
                history_.Snap(part);
            }
            break;
        }
        break;
    }
}

bool GameWorld::WatchScripts(StringView directory)
{
    watched_.Clear();
    io::Path folder;
    if (!io::Path::Parse(directory, io::NativePathStyle(), &folder))
    {
        return false;
    }
    for (const char* name : {"fsm", "enemy", "level"})
    {
        String<HeapAllocator> resource(HeapAllocator::Default(), StringView("/scripts/"));
        resource.Append(StringView(name));
        String<HeapAllocator> file_name(HeapAllocator::Default(), StringView(name));
        file_name.Append(StringView(".lua"));
        Watched watched;
        io::Path relative;
        Vector<u8> text;
        if (!names_.Resolve(resource.View(), &watched.id) ||
            !io::Path::Parse(file_name.View(), io::NativePathStyle(), &relative) ||
            !folder.TryJoin(relative, &watched.path) || io::ReadFile(watched.path, &text).Failed())
        {
            watched_.Clear();
            return false;
        }
        watched.seen = watched.applied = 0;  // the world runs the pak's text: what is in the folder is still to apply
        watched_.Push(Move(watched));
    }
    reloader_ = MakeUnique<script::ScriptReloader>(&runtime_->Scripts(), script_backend_.Get(), true);
    PollScripts();  // the folder's texts from the start, a new level's too
    return true;
}

u32 GameWorld::PollScripts()
{
    Vector<Vector<u8>> texts;
    bool changed = false;
    for (const Watched& watched : watched_)
    {
        Vector<u8> text;
        if (io::ReadFile(watched.path, &text).Failed() || text.Empty())
        {
            return 0;  // being written: the next poll reads it
        }
        changed = changed || TextMark(text) != watched.seen;
        texts.Push(Move(text));
    }
    if (!changed)
    {
        return 0;
    }
    // Everything the scripts do not yet run, so that what was refused beside a broken file goes with its mending.
    Vector<script::ModuleReplacement> changes;
    Vector<u32> of;  // which file each change is of
    for (u32 i = 0; i < watched_.Size(); ++i)
    {
        Watched& watched = watched_[i];
        watched.seen = TextMark(texts[i]);
        if (watched.seen == watched.applied)
        {
            continue;
        }
        const String<HeapAllocator> stored = StoredScript(texts[i], StringView("fsm"), watched_[0].id);
        char key[17];
        asset::FormatResourceId(watched.id, key);
        script::ModuleReplacement change;
        change.key = String<HeapAllocator>(HeapAllocator::Default(), StringView(key, 16));
        change.bytes = CopyShared(
            ByteSpan(reinterpret_cast<const byte*>(stored.View().Data()), stored.View().Length()));
        change.size = stored.View().Length();
        changes.Push(Move(change));
        of.Push(i);
    }
    script_problem_ = String<HeapAllocator>(HeapAllocator::Default());
    if (changes.Empty())
    {
        return 0;
    }
    script::ReloadReport report;
    const script::Outcome outcome = reloader_->Reload(
        Span<const script::ModuleReplacement>(changes.Data(), changes.Size()), ++reloads_, &report);
    const auto say = [this](StringView key, StringView message)
    {
        script_problem_.Append(key);
        script_problem_.Append(StringView(": "));
        script_problem_.Append(message);
        script_problem_.Append('\n');
    };
    for (const script::ReloadProblem& problem : report.compile_failures)
    {
        say(problem.key.View(), problem.message.View());
    }
    if (!outcome.IsOk())
    {
        say(StringView("reload"), outcome.message.View());
    }
    else if (!report.applied && report.compile_failures.Empty())
    {
        say(report.run_failure.key.View(), report.run_failure.message.View());
    }
    u32 taken = 0;
    for (u32 c = 0; c < changes.Size() && outcome.IsOk() && report.applied; ++c)
    {
        bool broken = false;
        for (const script::ReloadProblem& problem : report.compile_failures)
        {
            broken = broken || problem.key.View() == changes[c].key.View();
        }
        if (!broken)
        {
            watched_[of[c]].applied = watched_[of[c]].seen;
            ++taken;
        }
    }
    if (script_problem_.View().Length() != 0)
    {
        out::PrintError("game: a changed script was not taken up: %s", script_problem_.CStr());
    }
    return taken;
}

EnemyState GameWorld::EnemyDoing(u32 enemy) const
{
    return enemies_[enemy]->state;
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
