// Saving the level's play and taking it up again. See `GameWorld::Save`.
#include "game_world.h"

#include "actor_components.h"
#include "animation/components.h"
#include "bytes/byte_reader.h"
#include "ecs/query.h"
#include "ecs/transform.h"
#include "lang/scalar.h"
#include "navigation/nav_components.h"
#include "physics/sync.h"
#include "scene/scene_components.h"
#include "script/script_persist.h"
#include "script/value_codec.h"

namespace game
{

namespace
{

constexpr u32 kSaveMagic = 0x56535342;  // "BSSV"
constexpr u32 kSaveVersion = 2;         // raise it whenever what follows changes: an older save is then refused
constexpr u32 kMostEnemies = 256;
constexpr u32 kMostRoute = 64;
constexpr u32 kMostEvents = 1024;

struct Out
{
    bytes::ByteWriter& w;

    void U8(u8 v) { w.WriteU8(v); }
    void U32(u32 v) { w.WriteU32(v); }
    void I32(i32 v) { w.WriteI32(v); }
    void U64(u64 v) { w.WriteU64(v); }
    void Bool(bool v) { w.WriteBool(v); }
    void F32(f32 v) { w.WriteF32(v); }
    void F64(f64 v) { w.WriteF64(v); }
    void V3(const Vec3& v) { F32(v.x), F32(v.y), F32(v.z); }
    void Blob(ByteSpan data)
    {
        U32(static_cast<u32>(data.Size()));
        w.WriteBytes(data);
    }
    void Place(const ecs::LocalTransform& t)
    {
        F64(t.position.x), F64(t.position.y), F64(t.position.z);
        F32(t.rotation.x), F32(t.rotation.y), F32(t.rotation.z), F32(t.rotation.w);
    }
};

// Reads; after anything short, out of range or not finite, `ok` is false and what is read is zero.
struct In
{
    bytes::ByteReader r;
    bool ok = true;

    explicit In(ByteSpan data) : r(data) {}
    template <typename T> T Read(bytes::ByteError (bytes::ByteReader::*read)(T*))
    {
        T value{};
        ok = ok && (r.*read)(&value) == bytes::ByteError::Ok;
        return ok ? value : T{};
    }
    u8 U8() { return Read(&bytes::ByteReader::ReadU8); }
    u32 U32() { return Read(&bytes::ByteReader::ReadU32); }
    i32 I32() { return Read(&bytes::ByteReader::ReadI32); }
    u64 U64() { return Read(&bytes::ByteReader::ReadU64); }
    bool Bool() { return Read(&bytes::ByteReader::ReadBool); }
    f32 F32()
    {
        const f32 v = Read(&bytes::ByteReader::ReadF32);
        ok = ok && IsFinite(v);
        return ok ? v : 0.0f;
    }
    f64 F64()
    {
        const f64 v = Read(&bytes::ByteReader::ReadF64);
        ok = ok && IsFinite(v);
        return ok ? v : 0.0;
    }
    Vec3 V3()
    {
        const f32 x = F32();
        const f32 y = F32();
        const f32 z = F32();
        return Vec3(x, y, z);
    }
    // A number below `limit`: a count or an enumerator.
    u32 Below(u32 limit)
    {
        const u32 v = U32();
        ok = ok && v < limit;
        return ok ? v : 0;
    }
    ByteSpan Blob()
    {
        const u32 size = U32();
        ByteSpan data;
        ok = ok && r.ReadBytes(size, &data) == bytes::ByteError::Ok;
        return ok ? data : ByteSpan();
    }
    void Place(ecs::LocalTransform* t)
    {
        const f64 x = F64();
        const f64 y = F64();
        const f64 z = F64();
        const f32 a = F32();
        const f32 b = F32();
        const f32 c = F32();
        const f32 d = F32();
        if (ok && t != nullptr)
        {
            t->position = Vec3d(x, y, z);
            t->rotation = Quaternion(a, b, c, d);
        }
    }
};

// A registered component, in the storage module's encoding.
template <typename T>
bool PutComponent(Out& out, const storage::ComponentRegistry& registry, u32 id, const T* component)
{
    out.Bool(component != nullptr);
    if (component == nullptr)
    {
        return true;
    }
    const storage::RegisteredComponent* known = registry.FindById(id);
    bytes::ByteWriter data;
    if (known == nullptr || !known->Encode(component, data, storage::CodecLimits()).Ok())
    {
        return false;
    }
    out.U32(known->Version());
    out.Blob(data.Bytes());
    return true;
}

// Gives `entity` the component the save has for it, or takes it away.
template <typename T>
bool TakeComponent(In& in, const storage::ComponentRegistry& registry, u32 id, ecs::World& world, ecs::Entity entity)
{
    if (!in.Bool())
    {
        if (world.Has<T>(entity))
        {
            world.Remove<T>(entity);
        }
        return in.ok;
    }
    const u32 version = in.U32();
    const ByteSpan data = in.Blob();
    const storage::RegisteredComponent* known = registry.FindById(id);
    T component;
    if (!in.ok || known == nullptr || !known->DecodeRecord(version, data, &component, storage::CodecLimits()).Ok())
    {
        return false;
    }
    if (world.Has<T>(entity))
    {
        world.Set(entity, component);
        return true;
    }
    return world.Add(entity, component) == ecs::Status::Ok;
}

}  // namespace

bool GameWorld::RestartNavigation()
{
    Vector<ecs::Entity> walking;
    world_->Query<ecs::Read<nav::NavAgentState>>().ForEach([&](ecs::Entity entity, const nav::NavAgentState&)
                                                           { walking.Push(entity); });
    for (const ecs::Entity entity : walking)
    {
        world_->Remove<nav::NavAgentState>(entity);
    }
    navigation_.Reset();  // before the cache it updates
    nav_cache_.Reset();
    nav_bins_ = nav::TileBins();
    return LoadNavigation() && BuildNavigationCache();
}

bool GameWorld::Save(bytes::ByteWriter* bytes_out)
{
    if (player_.health == 0 || unharmed_ || Enemies() > kMostEnemies || phase_ == LevelPhase::Won ||
        phase_ == LevelPhase::Lost || !RestartNavigation())
    {
        return false;
    }
    bytes::ByteWriter written;
    Out out{written};
    out.U32(kSaveMagic);
    out.U32(kSaveVersion);
    out.U32(Doors());
    out.U32(Crates());
    out.U32(static_cast<u32>(pickups_.Size()));
    out.U32(static_cast<u32>(projectiles_.Size()));

    const auto prop = [&](const Prop& p)
    {
        out.Bool(p.shown);
        out.Place(*world_->Peek<ecs::LocalTransform>(p.root));
    };
    bool whole = true;
    const auto actor = [&](const Actor& a)
    {
        out.U32(static_cast<u32>(a.gait));
        out.F32(a.yaw);
        out.Bool(a.aware);
        out.U32(static_cast<u32>(a.state));
        out.I32(a.windups);
        out.I32(a.attacks);
        out.I32(a.health);
        out.V3(a.position);
        out.Place(*world_->Peek<ecs::LocalTransform>(a.body));
        prop(*a.prop);
        for (const ecs::Entity part : a.prop->parts)
        {
            const animation::AnimationPlayer& p = *world_->Peek<animation::AnimationPlayer>(part);
            out.U64(p.clip);
            out.F32(p.time);
            out.Bool(p.looping);
            out.Bool(p.finished);
            out.Bool(p.started);
            out.U64(p.fade_clip);
            out.F32(p.fade_time);
            out.F32(p.fade_total);
            out.F32(p.fade_elapsed);
        }
        whole = PutComponent(out, registry_, kActorBodyId, world_->Peek<ActorBody>(a.body)) && whole;
        whole = PutComponent(out, registry_, kEnemyMindId, world_->Peek<EnemyMind>(a.body)) && whole;
        whole = PutComponent(out, registry_, nav::kNavGoalId, world_->Peek<nav::NavGoal>(a.body)) && whole;
    };

    // Who there is, before how they are: a load makes them all first.
    out.U32(Enemies());
    for (const UniquePtr<Actor>& enemy : enemies_)
    {
        out.U32(static_cast<u32>(enemy->kind));
        out.Bool(enemy->alerted);
        out.Bool(enemy->hunts);
        out.U32(static_cast<u32>(enemy->route.Size()));
        for (const Vec3& point : enemy->route)
        {
            out.V3(point);
        }
        out.U64(enemy->body.ToU64());
    }
    out.U64(player_.body.ToU64());
    actor(player_);
    for (const UniquePtr<Actor>& enemy : enemies_)
    {
        actor(*enemy);
    }

    for (const Projectile& projectile : projectiles_)
    {
        out.Bool(projectile.live);
        out.U64(projectile.from.ToU64());
        out.V3(projectile.position);
        out.V3(projectile.velocity);
        out.F32(projectile.reach);
        out.I32(projectile.damage);
        prop(*projectile.prop);
    }
    for (const Pickup& pickup : pickups_)
    {
        out.Bool(pickup.taken);
        prop(*pickup.prop);
    }
    for (const Door& door : doors_)
    {
        out.F32(door.open);
        out.Bool(door.wanted);
        out.Bool(door.solid);
        out.Bool(door.locked);
        out.Place(*world_->Peek<ecs::LocalTransform>(door.leaf));
    }
    for (const Crate& crate : crates_)
    {
        out.Place(*world_->Peek<ecs::LocalTransform>(crate.body));
        out.Place(*world_->Peek<ecs::LocalTransform>(crate.drawn));
        out.Place(*world_->Peek<ecs::LocalTransform>(crate.obstacle));
    }

    const Arsenal::Saved arms = arsenal_.Save();
    for (u32 weapon = 0; weapon < kWeapons; ++weapon)
    {
        out.Bool(arms.has[weapon]);
        out.U32(arms.magazine[weapon]);
        out.U32(arms.reserve[weapon]);
    }
    out.U32(static_cast<u32>(arms.current));
    out.U32(arms.cooldown);
    out.U32(arms.reloading);
    out.U32(static_cast<u32>(phase_));
    out.F32(left_);
    out.I32(wave_);
    out.F32(yaw_);
    out.F32(spin_);
    out.F32(stride_);
    out.V3(position_);
    out.V3(previous_);
    whole = PutComponent(out, registry_, kGameRulesId, world_->Peek<GameRules>(rules_)) && whole;

    bytes::ByteWriter physics;
    world_->Resource<physics::PhysicsWorld>().Snapshot(&physics);
    out.Blob(physics.Bytes());
    bytes::ByteWriter characters;
    characters_->Snapshot(&characters);
    out.Blob(characters.Bytes());

    // The scripts: what each has marked to be kept, and the events that wait for the next tick.
    script::PersistReport report;
    runtime_->CapturePersistent(world_.Get(), index_, &report);
    whole = whole && report.instances_failed == 0 && report.fields_skipped == 0;
    out.U64(report.tick);
    out.F64(report.sim_time);
    const auto fields = [&](ecs::Entity entity)
    {
        const script::ScriptPersist* kept = world_->Peek<script::ScriptPersist>(entity);
        // One killed since the last tick has an instance still, and no script: nothing of it is kept.
        const bool scripted = kept != nullptr && world_->Has<script::ScriptComponent>(entity);
        out.U32(scripted ? static_cast<u32>(kept->blob.Size()) : 0);
        if (scripted)
        {
            for (const u8 one : kept->blob)
            {
                out.U8(one);
            }
        }
        if (kept != nullptr)
        {
            world_->Remove<script::ScriptPersist>(entity);
        }
    };
    fields(rules_);
    for (const UniquePtr<Actor>& enemy : enemies_)
    {
        fields(enemy->body);
    }
    const Span<const script::EventRecord> waiting = runtime_->Events().Queued();
    out.U32(static_cast<u32>(waiting.Size()));
    for (const script::EventRecord& event : waiting)
    {
        out.Blob(ByteSpan(reinterpret_cast<const byte*>(event.name.CStr()), event.name.Length()));
        out.U64(event.target_key);
        out.U64(event.sender_key);
        out.U32(event.chain);
        bytes::ByteWriter payload;
        script::EncodeValueRecord(event.payload, &payload, nullptr);
        out.Blob(payload.Bytes());
    }
    if (!whole)
    {
        return false;
    }
    bytes_out->WriteBytes(written.Bytes());
    return true;
}

bool GameWorld::Restore(ByteSpan data)
{
    if (ticked_)
    {
        return false;
    }
    In in(data);
    if (in.U32() != kSaveMagic || in.U32() != kSaveVersion || in.U32() != Doors() || in.U32() != Crates() ||
        in.U32() != static_cast<u32>(pickups_.Size()) || in.U32() != static_cast<u32>(projectiles_.Size()) || !in.ok)
    {
        return false;
    }
    const u32 standing = Enemies();
    const u32 count = in.Below(kMostEnemies + 1);
    if (!in.ok || count < standing)
    {
        return false;
    }
    for (u32 i = 0; i < count; ++i)
    {
        const EnemyKind kind = static_cast<EnemyKind>(in.Below(3));
        const bool alerted = in.Bool();
        const bool hunts = in.Bool();
        const u32 points = in.Below(kMostRoute + 1);
        Vector<Vec3> route;
        for (u32 point = 0; point < points; ++point)
        {
            route.Push(in.V3());
        }
        const u64 body = in.U64();
        if (!in.ok)
        {
            return false;
        }
        if (i >= standing)
        {
            // One who came later, made in the order they came: the entities get the same ids again.
            UniquePtr<Actor> enemy = MakeUnique<Actor>();
            enemy->kind = kind;
            enemy->model = static_cast<u32>(kind) + 1;
            if (!SpawnEnemyActor(enemy.Get()))
            {
                return false;
            }
            enemies_.Push(Move(enemy));
            if (!GiveMind(i, route, alerted, hunts))
            {
                return false;
            }
        }
        if (enemies_[i]->kind != kind || enemies_[i]->body.ToU64() != body)
        {
            return false;
        }
    }
    if (in.U64() != player_.body.ToU64())
    {
        return false;
    }

    const auto prop = [&](Prop* p)
    {
        const bool shown = in.Bool();
        in.Place(world_->Get<ecs::LocalTransform>(p->root));
        if (in.ok)
        {
            Show(p, shown);
        }
    };
    const auto actor = [&](Actor* a)
    {
        a->gait = static_cast<Gait>(in.Below(4));
        a->yaw = in.F32();
        a->aware = in.Bool();
        a->state = static_cast<EnemyState>(in.Below(5));
        a->windups = in.I32();
        a->attacks = in.I32();
        a->health = in.I32();
        a->position = in.V3();
        in.Place(world_->Get<ecs::LocalTransform>(a->body));
        prop(a->prop.Get());
        for (const ecs::Entity part : a->prop->parts)
        {
            animation::AnimationPlayer& p = *world_->Get<animation::AnimationPlayer>(part);
            p.clip = in.U64();
            p.time = in.F32();
            p.looping = in.Bool();
            p.finished = in.Bool();
            p.started = in.Bool();
            p.fade_clip = in.U64();
            p.fade_time = in.F32();
            p.fade_total = in.F32();
            p.fade_elapsed = in.F32();
            p.sampler = animation::SamplerState();
            p.fade_sampler = animation::SamplerState();
        }
        return TakeComponent<ActorBody>(in, registry_, kActorBodyId, *world_, a->body) &&
               TakeComponent<EnemyMind>(in, registry_, kEnemyMindId, *world_, a->body) &&
               TakeComponent<nav::NavGoal>(in, registry_, nav::kNavGoalId, *world_, a->body);
    };
    if (!actor(&player_))
    {
        return false;
    }
    for (UniquePtr<Actor>& enemy : enemies_)
    {
        if (!actor(enemy.Get()) || !in.ok)
        {
            return false;
        }
        if (enemy->health <= 0)
        {
            // As `Hit` leaves the dead.
            characters_->Remove(enemy->body);
            world_->Remove<script::ScriptComponent>(enemy->body);
            world_->Remove<nav::NavAgent>(enemy->body);
        }
    }

    for (Projectile& projectile : projectiles_)
    {
        projectile.live = in.Bool();
        projectile.from = ecs::Entity::FromU64(in.U64());
        projectile.position = in.V3();
        projectile.velocity = in.V3();
        projectile.reach = in.F32();
        projectile.damage = in.I32();
        prop(projectile.prop.Get());
        // One in flight goes somewhere.
        in.ok = in.ok && (!projectile.live || projectile.velocity.Length() > 0.0f);
    }
    for (Pickup& pickup : pickups_)
    {
        pickup.taken = in.Bool();
        prop(pickup.prop.Get());
    }
    for (Door& door : doors_)
    {
        door.open = in.F32();
        door.wanted = in.Bool();
        const bool solid = in.Bool();
        const bool locked = in.Bool();
        in.Place(world_->Get<ecs::LocalTransform>(door.leaf));
        if (!in.ok)
        {
            return false;
        }
        if (door.solid && !solid)
        {
            world_->Remove<physics::Collider>(door.block);
            world_->Remove<physics::RigidBody>(door.block);
        }
        if (door.locked && !locked)
        {
            world_->Remove<nav::NavObstacle>(door.block);
        }
        door.solid = solid;
        door.locked = locked;
    }
    for (Crate& crate : crates_)
    {
        in.Place(world_->Get<ecs::LocalTransform>(crate.body));
        in.Place(world_->Get<ecs::LocalTransform>(crate.drawn));
        in.Place(world_->Get<ecs::LocalTransform>(crate.obstacle));
    }

    Arsenal::Saved arms;
    for (u32 weapon = 0; weapon < kWeapons; ++weapon)
    {
        arms.has[weapon] = in.Bool();
        arms.magazine[weapon] = in.U32();
        arms.reserve[weapon] = in.U32();
    }
    arms.current = static_cast<Weapon>(in.Below(kWeapons));
    arms.cooldown = in.U32();
    arms.reloading = in.U32();
    arsenal_.Restore(arms);
    phase_ = static_cast<LevelPhase>(in.Below(5));
    left_ = in.F32();
    wave_ = in.I32();
    yaw_ = in.F32();
    spin_ = in.F32();
    stride_ = in.F32();
    position_ = in.V3();
    previous_ = in.V3();
    if (!TakeComponent<GameRules>(in, registry_, kGameRulesId, *world_, rules_) || !world_->Has<GameRules>(rules_))
    {
        return false;
    }

    physics::PhysicsWorld& physics = world_->Resource<physics::PhysicsWorld>();
    const ByteSpan bodies = in.Blob();
    const ByteSpan characters = in.Blob();
    if (!in.ok || physics.Restore(bodies) != physics::SnapshotStatus::Ok || !characters_->Restore(characters))
    {
        return false;
    }
    // The restored bodies name their entities; the entities are told which body is theirs.
    for (u32 slot = 0; slot < physics.Stats().body_slots; ++slot)
    {
        const physics::BodyId id = physics.BodyAtSlot(slot);
        const physics::Body* body = physics.Find(id);
        if (body == nullptr || !body->entity.IsValid() || !world_->Exists(body->entity) ||
            !world_->Has<physics::RigidBody>(body->entity))
        {
            continue;
        }
        if (world_->Has<physics::BodyLink>(body->entity))
        {
            world_->Set(body->entity, physics::BodyLink{id});
        }
        else
        {
            world_->Add(body->entity, physics::BodyLink{id});
        }
    }
    if (!RestartNavigation())
    {
        return false;
    }

    const u64 tick = in.U64();
    const f64 sim_time = in.F64();
    const auto fields = [&](ecs::Entity entity)
    {
        const ByteSpan kept = in.Blob();
        if (!in.ok || kept.Size() == 0)
        {
            return;
        }
        script::ScriptPersist record;
        for (const byte one : kept)
        {
            record.blob.Push(static_cast<u8>(one));
        }
        in.ok = world_->Add(entity, Move(record)) == ecs::Status::Ok;
    };
    fields(rules_);
    for (const UniquePtr<Actor>& enemy : enemies_)
    {
        fields(enemy->body);
    }
    if (!in.ok)
    {
        return false;
    }
    if (!index_.Sync(*world_).Ok())
    {
        return false;
    }
    script::LoadReport loaded;
    runtime_->ResolveLoaded(world_.Get(), index_, &loaded);
    if (loaded.corrupt != 0)
    {
        return false;
    }
    runtime_->RestoreClock(tick, sim_time);
    runtime_->StartInstances(world_.Get());
    const u32 events = in.Below(kMostEvents + 1);
    for (u32 i = 0; i < events; ++i)
    {
        const ByteSpan name = in.Blob();
        script::EventRecord event;
        event.name = String<HeapAllocator>(HeapAllocator::Default(),
                                           StringView(reinterpret_cast<const char*>(name.Data()), name.Size()));
        event.target_key = in.U64();
        event.sender_key = in.U64();
        event.chain = in.U32();
        bytes::ByteReader payload(in.Blob());
        if (!in.ok ||
            script::DecodeValueRecord(&payload, &event.payload, nullptr, script::ValueLimits()) !=
                script::ValueRecordStatus::Ok ||
            !runtime_->Events().Requeue(Move(event)))
        {
            return false;
        }
    }
    if (!in.ok || !in.r.AtEnd())
    {
        return false;
    }
    ticked_ = true;
    transforms_->RunSimulation(*world_, 0.0f);
    history_.Snap(player_.prop->root);
    PlaceGuns();
    PrepareMeshes();
    return true;
}

}  // namespace game
