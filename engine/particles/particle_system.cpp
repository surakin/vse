#include "particles/particle_system.h"

#include "particles/particle_debug.h"

#include "algorithm.h"
#include "ecs/query.h"
#include "ecs/transform.h"
#include "lang/scalar.h"
#include "lang/utility.h"
#include "log/assert.h"
#include "spatial/components.h"
#include "spatial/spatial_world.h"

namespace vse::particles
{

namespace
{

bool PsBefore(const ecs::Entity& a, const ecs::Entity& b)
{
    return a.index != b.index ? a.index < b.index : a.generation < b.generation;
}

Vec3 PsNarrow(const Vec3d& p)
{
    return Vec3(static_cast<f32>(p.x), static_cast<f32>(p.y), static_cast<f32>(p.z));
}

// A direction turned by the entity's matrix (its rotation and scale, not its translation).
Vec3 PsTurn(const Mat4& m, const Vec3& v)
{
    const Vec4 r = m * Vec4(v, 0.0f);
    return Vec3(r.x, r.y, r.z);
}

f32 PsClamp(f32 v, f32 low, f32 high)
{
    return !(v > low) ? low : (v < high ? v : high);  // NaN gives low
}

// The entity's scale factor, a number whatever the component holds.
f32 PsScaleOf(const ParticleEmitter& c)
{
    return IsFinite(c.scale) ? PsClamp(c.scale, 0.01f, 100.0f) : 1.0f;
}

// The values that need the emitters made again.
bool PsSameEmitters(const ParticleEmitter& a, const ParticleEmitter& b)
{
    return a.asset == b.asset && a.seed == b.seed && a.remove_when_done == b.remove_when_done;
}

// The values the playing emitters take as they are.
bool PsSameTuning(const ParticleEmitter& a, const ParticleEmitter& b)
{
    return a.priority == b.priority && PsScaleOf(a) == PsScaleOf(b);
}

void PsScale(RangeF* r, f32 s)
{
    r->min *= s;
    r->max *= s;
}

// The description of an emitter as this entity plays it.
EmitterDesc PsDesc(const EmitterEntry& entry, const ParticleEmitter& c)
{
    EmitterDesc d = entry.desc;
    const f32 s = PsScaleOf(c);
    d.seed += c.seed;
    if (c.remove_when_done)
    {
        // Played once, or the entity would never be done.
        d.spawn.looping = false;
        d.spawn.prewarm = false;
    }
    if (s != 1.0f)
    {
        d.shape.extent = d.shape.extent * s;
        d.shape.radius *= s;
        PsScale(&d.speed, s);
        PsScale(&d.size, s);
    }
    return d;
}

// The most a curve over the life reaches, at least 1.
f32 PsPeak(const Curve& curve)
{
    f32 peak = 1.0f;
    for (u32 i = 0; i <= 16; ++i)
    {
        const f32 v = Abs(curve.Evaluate(static_cast<f32>(i) / 16.0f));
        peak = v > peak ? v : peak;
    }
    return peak;
}

// The fastest a particle of the description can go.
f32 PsSpeed(const EmitterDesc& d)
{
    const f32 speed = Abs(d.speed.max) > Abs(d.speed.min) ? Abs(d.speed.max) : Abs(d.speed.min);
    return speed * PsPeak(d.speed_over_life) + 2.0f * EmitterReach(d) / d.lifetime.max;
}

// The longest axis of the entity's matrix: how much it stretches the offsets.
f32 PsStretch(const Mat4& m)
{
    f32 most = 0.0f;
    for (u32 i = 0; i < 3; ++i)
    {
        const f32 length = Vec3(m.col[i].x, m.col[i].y, m.col[i].z).Length();
        most = length > most ? length : most;
    }
    return most;
}

}  // namespace

ParticleSystem::ParticleSystem(ParticleWorld* world, asset::ResourceManager* manager) : world_(world), manager_(manager)
{
    ENGINE_ASSERT(world != nullptr && manager != nullptr, "ParticleSystem: null argument");
}

ParticleSystem::~ParticleSystem()
{
    for (u32 i = 0; i < tracked_.Size(); ++i)
    {
        DestroyEmitters(&tracked_[i]);
    }
    for (u32 i = 0; i < draining_.Size(); ++i)
    {
        DestroyEmitters(&draining_[i]);
    }
}

void ParticleSystem::SetView(const Frustum& frustum, const Vec3& eye)
{
    frustum_ = frustum;
    eye_ = eye;
    has_view_ = true;
}

void ParticleSystem::DestroyEmitters(Tracked* t)
{
    for (u32 i = 0; i < t->emitters.Size(); ++i)
    {
        world_->Destroy(t->emitters[i]);
    }
    t->emitters.Clear();
}

bool ParticleSystem::Reloaded(const Tracked& t)
{
    if (!t.effect.IsValid())
    {
        return false;
    }
    const ParticleBlobView* view = t.effect.Get();
    return view == nullptr || view->Bytes().Get() != t.bytes.Get();
}

// Takes off an entity what the system put on it.
void ParticleSystem::Forget(ecs::World& world, const Tracked& t)
{
    if (world.Has<ParticleState>(t.entity))
    {
        world.Remove<ParticleState>(t.entity);
    }
    if (world.Has<ParticleBounds>(t.entity))
    {
        world.Remove<ParticleBounds>(t.entity);
    }
    if (t.owns_bounds && world.Has<spatial::SpatialBounds>(t.entity))
    {
        world.Remove<spatial::SpatialBounds>(t.entity);
        world.Remove<spatial::SpatialMembership>(t.entity);
    }
}

ecs::Entity ParticleSystem::EntityOf(ParticleHandle handle) const
{
    return handle.index < owners_.Size() && owners_[handle.index].generation == handle.generation
               ? owners_[handle.index].entity
               : ecs::Entity();
}

Vec3 ParticleSystem::OriginOf(ParticleHandle handle) const
{
    return handle.index < owners_.Size() && owners_[handle.index].generation == handle.generation
               ? owners_[handle.index].origin
               : Vec3(0.0f, 0.0f, 0.0f);
}

void ParticleSystem::Emitters(ecs::Entity entity, Vector<ParticleInstance>* out) const
{
    ENGINE_ASSERT(out != nullptr, "ParticleSystem::Emitters: null out");
    out->Clear();
    for (const Tracked& t : tracked_)
    {
        const ParticleBlobView* view = t.entity == entity && t.effect.IsValid() ? t.effect.Get() : nullptr;
        if (view == nullptr || view->Bytes().Get() != t.bytes.Get())
        {
            continue;  // not this entity, or minted again and not yet remade
        }
        for (u32 k = 0; k < t.emitters.Size(); ++k)
        {
            out->Push({t.entity, t.emitters[k], &view->Emitter(k)});
        }
    }
}

void ParticleSystem::Remake(ecs::Entity entity)
{
    for (u32 i = 0; i < tracked_.Size(); ++i)
    {
        if (tracked_[i].entity == entity)
        {
            DestroyEmitters(&tracked_[i]);
            // As if never played, but the bounds the system added stay its own to keep and to take away.
            Tracked fresh;
            fresh.entity = entity;
            fresh.owns_bounds = tracked_[i].owns_bounds;
            fresh.remake = true;
            tracked_[i] = Move(fresh);
            visible_.Clear();
            return;
        }
    }
}

// The entities of one-shots that have nothing left to do (or never could) go. Not at once: the events of the last
// step are read after the next update and handled before the one after that, and the entity must still be there.
void ParticleSystem::RemoveFinished(ecs::World& world)
{
    for (Tracked& t : tracked_)
    {
        const ParticleEmitter* c = static_cast<const ecs::World&>(world).Get<ParticleEmitter>(t.entity);
        if (c == nullptr || !c->remove_when_done || t.remake)
        {
            continue;
        }
        bool done = t.status == ParticleEntityStatus::NoAsset || t.status == ParticleEntityStatus::Refused ||
                    t.status == ParticleEntityStatus::Ended || (t.status == ParticleEntityStatus::Playing && t.played);
        for (const ParticleHandle handle : t.emitters)
        {
            done = done && world_->Finished(handle);
        }
        t.done_updates = done ? t.done_updates + 1 : 0;
        if (t.done_updates >= 3)
        {
            world.Destroy(t.entity);  // the next update drops what was tracked for it
        }
    }
}

void ParticleSystem::Make(ecs::World& world, Tracked* t, const ParticleEmitter& component)
{
    DestroyEmitters(t);
    t->made = component;
    t->status = ParticleEntityStatus::NoAsset;
    t->effect.Reset();
    t->unseen = 0.0f;
    t->slept = 0.0f;
    t->shrink_in = 0.0f;
    t->looping = false;
    t->bytes = SharedBytesPtr();
    t->reach_speed = 0.0f;
    t->low = Vec3(0.0f, 0.0f, 0.0f);
    t->high = Vec3(0.0f, 0.0f, 0.0f);
    if (component.asset == 0)
    {
        return;
    }
    if (!manager_->Load<ParticleBlobView>(asset::ResourceId::FromValue(component.asset), &t->effect).Ok() ||
        !t->effect.IsValid())
    {
        events_.Push({ParticleSystemEventKind::LoadFailed, t->entity});
        return;
    }
    const ecs::WorldTransform& at = *static_cast<const ecs::World&>(world).Get<ecs::WorldTransform>(t->entity);
    const ParticleBlobView& view = *t->effect.Get();
    t->bytes = view.Bytes();
    t->position = PsNarrow(at.position);
    const f32 scale = PsScaleOf(component);
    const bool playing = component.playing && (component.age > 0.0f || component.play_on_start);
    for (u32 i = 0; i < view.EmitterCount(); ++i)
    {
        const EmitterEntry& entry = view.Emitter(i);
        const EmitterDesc desc = PsDesc(entry, component);
        EmitterOptions options;
        options.priority = component.priority;
        options.position = t->position + PsTurn(at.matrix, entry.offset * scale);
        options.playing = playing;
        // A looping effect that prewarms starts full; anything else that had played runs its age again below.
        options.prewarm = component.age == 0.0f || desc.spawn.looping;
        ParticleHandle handle;
        if (world_->Create(desc, options, &handle) != Status::Ok)
        {
            DestroyEmitters(t);
            t->status = ParticleEntityStatus::Refused;
            events_.Push({ParticleSystemEventKind::Refused, t->entity});
            return;
        }
        t->emitters.Push(handle);
        while (owners_.Size() <= handle.index)
        {
            owners_.Push(Owner());
        }
        owners_[handle.index] = {handle.generation, t->entity,
                                 desc.space == SimulationSpace::Local ? options.position : Vec3(0.0f, 0.0f, 0.0f)};
        bool child = false;
        for (u32 parent = 0; parent < view.EmitterCount(); ++parent)
        {
            for (u32 k = 0; k < view.Emitter(parent).link_count; ++k)
            {
                child = child || view.Emitter(parent).links[k].emitter == i;
            }
        }
        t->looping = t->looping || (desc.spawn.looping && !child);  // a child has no schedule of its own
    }
    // The links and events, once every emitter exists. The blob was checked: a link cannot be refused.
    for (u32 i = 0; i < t->emitters.Size(); ++i)
    {
        const EmitterEntry& entry = view.Emitter(i);
        world_->SetEvents(t->emitters[i], entry.events);
        for (u32 k = 0; k < entry.link_count; ++k)
        {
            world_->Link(t->emitters[i], entry.links[k], t->emitters[entry.links[k].emitter]);
        }
    }
    Measure(t, component, at.matrix);
    t->status = ParticleEntityStatus::Playing;
    t->played = t->played || playing || component.age > 0.0f;
    for (u32 i = 0; i < t->emitters.Size() && playing && component.age > 0.0f; ++i)
    {
        const SpawnDesc& spawn = view.Emitter(i).desc.spawn;
        // A loaded emitter runs the time it had played again (bounded).
        if (component.remove_when_done || !(spawn.prewarm && spawn.looping))
        {
            world_->CatchUp(t->emitters[i], static_cast<u64>(static_cast<f64>(component.age) * 1.0e9), false);
        }
    }
    if (component.playing != playing)
    {
        world.Get<ParticleEmitter>(t->entity)->playing = playing;
    }
    t->made.playing = playing;
}

// The box around the entity the effect can reach, and how much the emitter's own motion widens it.
void ParticleSystem::Measure(Tracked* t, const ParticleEmitter& component, const Mat4& matrix)
{
    const ParticleBlobView& view = *t->effect.Get();
    const f32 scale = PsScaleOf(component);
    const f32 stretch = PsStretch(matrix);
    f32 reach = 0.0f;
    t->reach_speed = 0.0f;
    for (u32 i = 0; i < view.EmitterCount(); ++i)
    {
        const EmitterEntry& entry = view.Emitter(i);
        const EmitterDesc desc = PsDesc(entry, component);
        const f32 r = EmitterReach(desc) + entry.offset.Length() * scale * stretch;
        reach = r > reach ? r : reach;
        // A moving emitter gives its velocity to births and leaves world-space particles behind.
        const f32 behind = (Abs(desc.inherit_velocity) + 1.0f) * desc.lifetime.max;
        t->reach_speed = behind > t->reach_speed ? behind : t->reach_speed;
    }
    // A child starts where its parent's particle was and may take its velocity: the box follows each chain up.
    for (u32 i = 0; i < t->emitters.Size(); ++i)
    {
        f32 chain = 0.0f;
        u32 current = i;
        for (u32 step = 1; step < kMaxSubEmitterDepth; ++step)
        {
            bool found = false;
            for (u32 p = 0; p < view.EmitterCount() && !found; ++p)
            {
                for (u32 k = 0; k < view.Emitter(p).link_count && !found; ++k)
                {
                    const SubEmitterLink& link = view.Emitter(p).links[k];
                    if (link.emitter == current)
                    {
                        const EmitterDesc parent = PsDesc(view.Emitter(p), component);
                        const EmitterDesc child = PsDesc(view.Emitter(current), component);
                        chain += EmitterReach(parent) + view.Emitter(p).offset.Length() * scale * stretch +
                                 Abs(link.inherit) * PsSpeed(parent) * child.lifetime.max;
                        current = p;
                        found = true;
                    }
                }
            }
        }
        if (current != i)
        {
            const f32 own = EmitterReach(PsDesc(view.Emitter(i), component));
            reach = chain + own > reach ? chain + own : reach;
        }
    }
    t->low = Vec3(-reach, -reach, -reach);
    t->high = Vec3(reach, reach, reach);
}

bool ParticleSystem::Retune(ecs::World& world, Tracked* t, const ParticleEmitter& component)
{
    const ParticleBlobView* view = t->effect.IsValid() ? t->effect.Get() : nullptr;
    if (view == nullptr || view->Bytes().Get() != t->bytes.Get() || t->emitters.Size() != view->EmitterCount())
    {
        return false;
    }
    for (u32 i = 0; i < t->emitters.Size(); ++i)
    {
        if (world_->SetParameter(t->emitters[i], PsDesc(view->Emitter(i), component)) != Status::Ok)
        {
            return false;
        }
        world_->SetPriority(t->emitters[i], component.priority);
    }
    const bool shrank = PsScaleOf(component) < PsScaleOf(t->made);
    const Vec3 low = t->low;
    const Vec3 high = t->high;
    t->made.priority = component.priority;
    t->made.scale = component.scale;
    const ecs::World& read = world;
    Measure(t, component, read.Get<ecs::WorldTransform>(t->entity)->matrix);
    // Particles born larger are as far out as they were: the box stays until the longest life has passed.
    if ((shrank || t->shrink_in > 0.0f) && high.x > t->high.x)
    {
        t->low = low;
        t->high = high;
        t->shrink_in = 0.0f;
        for (u32 i = 0; i < view->EmitterCount(); ++i)
        {
            const f32 life = view->Emitter(i).desc.lifetime.max;
            t->shrink_in = life > t->shrink_in ? life : t->shrink_in;
        }
    }
    return true;
}

// The commands, the movement, sleep and level of detail of one entity, before the world is stepped.
void ParticleSystem::Drive(ecs::World& world, Tracked* t, f32 dt)
{
    const ecs::World& read = world;  // a mutable Get marks the component changed
    ParticleEmitter c = *read.Get<ParticleEmitter>(t->entity);
    const ecs::WorldTransform& at = *read.Get<ecs::WorldTransform>(t->entity);
    const Vec3 position = PsNarrow(at.position);
    const Vec3 velocity = dt > 0.0f ? (position - t->position) * (1.0f / dt) : Vec3(0.0f, 0.0f, 0.0f);
    t->position = position;
    const ParticleControl* asked = read.Get<ParticleControl>(t->entity);
    if (asked != nullptr && asked->command != ParticleCommand::None)
    {
        ParticleControl* control = world.Get<ParticleControl>(t->entity);
        for (u32 i = 0; i < t->emitters.Size(); ++i)
        {
            if (control->command == ParticleCommand::Play)
            {
                const EmitterDesc* desc = world_->Description(t->emitters[i]);
                if (desc != nullptr && !desc->spawn.looping)
                {
                    world_->Restart(t->emitters[i]);  // a one-shot plays again from its beginning
                }
                else
                {
                    world_->Play(t->emitters[i]);
                }
            }
            else if (control->command == ParticleCommand::Stop)
            {
                world_->Stop(t->emitters[i]);
            }
            if (control->count > 0)  // a burst, alone or with a play or stop of the same tick
            {
                world_->Burst(t->emitters[i], control->count);
            }
        }
        if (control->command != ParticleCommand::Burst)
        {
            c.playing = control->command == ParticleCommand::Play;
            world.Get<ParticleEmitter>(t->entity)->playing = c.playing;
        }
        t->played = t->played || control->command == ParticleCommand::Play || control->count > 0;
        *control = ParticleControl();
    }
    if (t->status != ParticleEntityStatus::Playing && t->status != ParticleEntityStatus::Sleeping)
    {
        return;
    }
    bool seen = true;
    f32 distance = 0.0f;
    if (has_view_)
    {
        distance = (position - eye_).Length();
        const f32 motion = velocity.Length() * t->reach_speed;
        const Vec3 wider(motion, motion, motion);
        const Aabb box = Aabb::FromMinMax(position + t->low - wider, position + t->high + wider);
        seen = distance <= c.cull_distance && frustum_.TestAabb(box) != Containment::Outside;
    }
    ParticleOffscreen mode = c.offscreen;
    if (mode == ParticleOffscreen::Auto)
    {
        mode = t->looping ? ParticleOffscreen::Sleep : ParticleOffscreen::Keep;
    }
    t->unseen = seen ? 0.0f : t->unseen + dt;
    if (!seen && mode == ParticleOffscreen::Kill && t->unseen > c.kill_delay)
    {
        DestroyEmitters(t);
        t->status = ParticleEntityStatus::Ended;
        events_.Push({ParticleSystemEventKind::Ended, t->entity});
        return;
    }
    const bool sleep = !seen && mode == ParticleOffscreen::Sleep;
    f32 rate = 1.0f;
    if (distance > c.lod_near)
    {
        const f32 span = c.lod_far - c.lod_near;
        const f32 k = span > 0.0f ? PsClamp((distance - c.lod_near) / span, 0.0f, 1.0f) : 1.0f;
        rate = 1.0f + (PsClamp(c.lod_rate, 0.0f, 1.0f) - 1.0f) * k;
    }
    const f32 time_scale = PsClamp(c.time_scale, 0.0f, 100.0f);
    for (u32 i = 0; i < t->emitters.Size(); ++i)
    {
        const ParticleHandle handle = t->emitters[i];
        const Vec3 offset = PsTurn(at.matrix, t->effect.Get()->Emitter(i).offset * PsScaleOf(c));
        world_->SetTransform(handle, position + offset, velocity);
        if (handle.index < owners_.Size() && owners_[handle.index].generation == handle.generation &&
            world_->Description(handle) != nullptr && world_->Description(handle)->space == SimulationSpace::Local)
        {
            owners_[handle.index].origin = position + offset;
        }
        world_->SetSpawnScale(handle, rate);
        world_->SetTimeScale(handle, sleep ? 0.0f : time_scale);
        if (!sleep && t->slept > 0.0f)
        {
            world_->CatchUp(handle, static_cast<u64>(static_cast<f64>(t->slept) * 1.0e9));
        }
    }
    if (t->shrink_in > 0.0f && !sleep)
    {
        t->shrink_in -= dt * time_scale;
        if (t->shrink_in <= 0.0f)
        {
            Measure(t, c, at.matrix);
        }
    }
    t->slept = sleep ? t->slept + dt * time_scale : 0.0f;
    t->status = sleep ? ParticleEntityStatus::Sleeping : ParticleEntityStatus::Playing;
    if (c.playing && dt > 0.0f && time_scale > 0.0f)
    {
        world.Get<ParticleEmitter>(t->entity)->age += dt * time_scale;
    }
    if (seen)
    {
        for (u32 i = 0; i < t->emitters.Size(); ++i)
        {
            visible_.Push({t->entity, t->emitters[i], &t->effect.Get()->Emitter(i)});
        }
    }
}

void ParticleSystem::Update(ecs::World& world, f32 dt)
{
    const bool counts = IsFinite(dt) && dt > 0.0f;
    Update(world, dt, counts ? static_cast<u64>(static_cast<f64>(dt) * 1.0e9 + 0.5) : 0);
}

void ParticleSystem::Update(ecs::World& world, f32 dt, u64 nanos)
{
    events_.Clear();
    visible_.Clear();
    const bool stepping = IsFinite(dt) && dt > 0.0f;
    const f32 time = stepping ? dt : 0.0f;
    Vector<ecs::Entity> list;
    world.Query<ecs::Read<ParticleEmitter>>().ForEach([&](ecs::Entity e, const ParticleEmitter&) { list.Push(e); });
    Sort(Span<ecs::Entity>(list.Data(), list.Size()), PsBefore);
    // The components the system writes: structural changes, so before anything is read.
    for (u32 i = 0; i < list.Size(); ++i)
    {
        if (!world.Has<ParticleState>(list[i]))
        {
            world.Add<ParticleState>(list[i], ParticleState());
        }
        if (!world.Has<ParticleBounds>(list[i]))
        {
            world.Add<ParticleBounds>(list[i], ParticleBounds());
        }
    }
    Vector<Tracked> next;
    u32 old = 0;
    auto retire = [&](Tracked& t)
    {
        if (world.Exists(t.entity))
        {
            Forget(world, t);
            t.owns_bounds = false;
        }
        if (t.made.stop_mode == ParticleStopMode::Kill)
        {
            DestroyEmitters(&t);
            return;
        }
        for (u32 i = 0; i < t.emitters.Size(); ++i)
        {
            world_->Stop(t.emitters[i]);
            world_->SetTimeScale(t.emitters[i], 1.0f);
        }
        t.orphan = true;
        if (!t.emitters.Empty())
        {
            draining_.Push(Move(t));
        }
    };
    for (u32 i = 0; i < list.Size(); ++i)
    {
        const ecs::Entity e = list[i];
        while (old < tracked_.Size() && PsBefore(tracked_[old].entity, e))
        {
            retire(tracked_[old++]);
        }
        if (!world.Has<ecs::WorldTransform>(e))
        {
            if (old < tracked_.Size() && tracked_[old].entity == e)
            {
                retire(tracked_[old++]);
            }
            continue;
        }
        Tracked t;
        const ParticleEmitter component = *world.Get<ParticleEmitter>(e);
        if (old < tracked_.Size() && tracked_[old].entity == e)
        {
            t = Move(tracked_[old++]);
            if (t.remake)
            {
                t.remake = false;
                Make(world, &t, component);
            }
            else if (PsSameEmitters(t.made, component) && Reloaded(t))
            {
                Make(world, &t, component);  // the effect was minted again: its emitters as they now are
            }
            else if (!PsSameEmitters(t.made, component))
            {
                // Another effect starts from its beginning; other changes keep its age and whether it plays.
                ParticleEmitter fresh = component;
                if (t.made.asset != component.asset)
                {
                    fresh.age = 0.0f;
                    fresh.playing = true;
                    *world.Get<ParticleEmitter>(e) = fresh;
                    t.played = false;
                }
                Make(world, &t, fresh);
            }
            else if (!PsSameTuning(t.made, component) && !Retune(world, &t, component))
            {
                Make(world, &t, component);  // refused in place (or nothing plays): made again, which says why
            }
            t.made.stop_mode = component.stop_mode;
        }
        else
        {
            t.entity = e;
            Make(world, &t, component);
        }
        Drive(world, &t, time);
        next.Push(Move(t));
    }
    while (old < tracked_.Size())
    {
        retire(tracked_[old++]);
    }
    tracked_ = Move(next);
    if (stepping)
    {
        world_->Update(nanos);
    }
    else
    {
        world_->ClearEvents();
    }
    // Drained emitters go once empty.
    Vector<Tracked> still;
    for (u32 i = 0; i < draining_.Size(); ++i)
    {
        Tracked& t = draining_[i];
        if (Reloaded(t))
        {
            DestroyEmitters(&t);
            continue;
        }
        u32 live = 0;
        for (u32 k = 0; k < t.emitters.Size(); ++k)
        {
            live += world_->Count(t.emitters[k]);
        }
        if (live == 0)
        {
            DestroyEmitters(&t);
            continue;
        }
        for (u32 k = 0; k < t.emitters.Size(); ++k)
        {
            visible_.Push({t.entity, t.emitters[k], &t.effect.Get()->Emitter(k)});
        }
        still.Push(Move(t));
    }
    draining_ = Move(still);
    // The bounds join the spatial sets, for queries; an entity that has bounds of its own keeps them.
    for (u32 i = 0; i < tracked_.Size(); ++i)
    {
        Tracked& t = tracked_[i];
        if (t.emitters.Empty())
        {
            continue;
        }
        const Aabb box = Aabb::FromMinMax(t.low, t.high);
        const spatial::SpatialBounds* has = static_cast<const ecs::World&>(world).Get<spatial::SpatialBounds>(t.entity);
        if (has == nullptr)
        {
            spatial::SpatialBounds bounds;
            bounds.local = box;
            world.Add<spatial::SpatialBounds>(t.entity, bounds);
            spatial::SpatialMembership member;
            member.sets = static_cast<u8>(1u << spatial::kGameplaySet);
            world.Add<spatial::SpatialMembership>(t.entity, member);
            t.owns_bounds = true;
        }
        else if (t.owns_bounds && (has->local.min.x != box.min.x || has->local.max.x != box.max.x))
        {
            world.Get<spatial::SpatialBounds>(t.entity)->local = box;
        }
    }
    for (u32 i = 0; i < tracked_.Size(); ++i)
    {
        const Tracked& t = tracked_[i];
        ParticleState* state = world.Get<ParticleState>(t.entity);
        state->status = t.status;
        state->live = 0;
        state->gpu_emitters = 0;
        for (u32 k = 0; k < t.emitters.Size(); ++k)
        {
            state->live += world_->Count(t.emitters[k]);
            state->gpu_emitters += world_->Simulator(t.emitters[k]) == SimulatorKind::Gpu ? 1 : 0;
        }
        const ParticleBounds* had = static_cast<const ecs::World&>(world).Get<ParticleBounds>(t.entity);
        if (had->min.x != t.low.x || had->max.x != t.high.x)
        {
            ParticleBounds* bounds = world.Get<ParticleBounds>(t.entity);
            bounds->min = t.low;
            bounds->max = t.high;
        }
    }
    if (stepping)
    {
        RemoveFinished(world);
    }
}

}  // namespace vse::particles
