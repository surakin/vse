#include "particles/particle_world.h"

#include "algorithm.h"
#include "containers/hash.h"
#include "lang/scalar.h"
#include "jobs/parallel_for.h"
#include "log/assert.h"
#include "log/log.h"

namespace vse::particles
{

namespace
{

bool WorldFinite(const Vec3& v)
{
    return IsFinite(v.x) && IsFinite(v.y) && IsFinite(v.z);
}

}  // namespace

struct ParticleWorld::StepJob
{
    ParticleWorld* world;
    u64 frame_nanos;
};

ParticleWorld::ParticleWorld(const ParticleConfig& config, jobs::Scheduler* scheduler)
    : config_(config), scheduler_(scheduler)
{
    // A config that is out of range is made usable, not trusted.
    if (config_.steps_per_second < 10)
    {
        config_.steps_per_second = 10;
    }
    if (config_.steps_per_second > 240)
    {
        config_.steps_per_second = 240;
    }
    if (config_.max_steps_per_update < 1)
    {
        config_.max_steps_per_update = 1;
    }
}

ParticleWorld::Emitter* ParticleWorld::Find(ParticleHandle handle)
{
    if (!handle.IsValid() || handle.index >= slots_.Size())
    {
        return nullptr;
    }
    Slot& slot = slots_[handle.index];
    if (slot.generation != handle.generation || !slot.emitter)
    {
        return nullptr;
    }
    return slot.emitter.Get();
}

const CpuEmitterState* ParticleWorld::State(ParticleHandle handle) const
{
    const Emitter* e = const_cast<ParticleWorld*>(this)->Find(handle);
    return e != nullptr ? &e->state : nullptr;
}

void ParticleWorld::SetGpuBackend(ParticleGpuBackend* backend)
{
    ENGINE_ASSERT(live_ == 0, "ParticleWorld::SetGpuBackend: the world holds emitters");
    backend_ = backend;
}

SimulatorKind ParticleWorld::Simulator(ParticleHandle handle) const
{
    const Emitter* e = const_cast<ParticleWorld*>(this)->Find(handle);
    return e != nullptr ? e->simulator : SimulatorKind::Cpu;
}

SimulatorReason ParticleWorld::Reason(ParticleHandle handle) const
{
    const Emitter* e = const_cast<ParticleWorld*>(this)->Find(handle);
    return e != nullptr ? e->reason : SimulatorReason::None;
}

SimulatorReason ParticleWorld::Decide(const EmitterDesc& desc) const
{
    if (config_.simulation == SimulationChoice::Cpu)
    {
        return SimulatorReason::Setting;
    }
    if (backend_ == nullptr)
    {
        return SimulatorReason::NoBackend;
    }
    if (desc.collision.mode == CollisionMode::World)
    {
        return SimulatorReason::WorldCollision;
    }
    if (desc.shape.kind == ShapeKind::Surface)
    {
        return SimulatorReason::SurfaceShape;
    }
    if (desc.collision.mode == CollisionMode::Planes && planes_ != nullptr && planes_->AsAnalytic() == nullptr)
    {
        return SimulatorReason::CollisionSet;
    }
    return backend_->Supports(desc, Planes());
}

const AnalyticCollision* ParticleWorld::Planes() const
{
    return planes_ != nullptr ? planes_->AsAnalytic() : nullptr;
}

u64 ParticleWorld::CapacityOn(SimulatorKind kind) const
{
    u64 total = 0;
    for (u32 i = 0; i < slots_.Size(); ++i)
    {
        if (slots_[i].emitter && slots_[i].emitter->simulator == kind)
        {
            total += slots_[i].emitter->desc.capacity;
        }
    }
    return total;
}

void ParticleWorld::LogFallback(SimulatorReason reason) const
{
    if (config_.simulation == SimulationChoice::Gpu)
    {
        Log(LogCore, LogVerbosity::Info, StringView("particles: an emitter runs on the CPU:"));
        Log(LogCore, LogVerbosity::Info, StringView(SimulatorReasonName(reason)));
    }
}

void ParticleWorld::StepGroup(u32 slot, Emitter* e, const StepParams& params)
{
    u8 mask = e->events_mask;
    for (u32 i = 0; i < e->link_count; ++i)
    {
        mask = static_cast<u8>(mask | ParticleEventBit(e->links[i].kind));
    }
    StepParams p = params;
    e->step_events.Clear();
    if (mask != 0)
    {
        p.events = &e->step_events;
        p.event_mask = mask;
    }
    RunStep(slot, e, p);
    const ParticleHandle self = {slot, slots_[slot].generation};
    for (const ParticleStepEvent& event : e->step_events)
    {
        if ((e->events_mask & ParticleEventBit(event.kind)) != 0)
        {
            Raise(e, {self, event});
        }
    }
    // A one-shot with no parent is finished once its time to spawn is over and nothing of it is left.
    const u32 left = e->simulator == SimulatorKind::Gpu ? backend_->WindowCount(slot) : e->state.buffer.count;
    const f64 time = static_cast<f64>(e->state.step) / static_cast<f64>(config_.steps_per_second);
    if (!e->finished && !e->desc.spawn.looping && Find(e->parent) == nullptr && left == 0 &&
        e->state.pending_burst == 0 &&
        time >= static_cast<f64>(e->desc.spawn.start_delay) + static_cast<f64>(e->desc.spawn.duration))
    {
        e->finished = true;
        if ((e->events_mask & ParticleEventBit(ParticleEventKind::Finished)) != 0)
        {
            ParticleStepEvent done;
            done.kind = ParticleEventKind::Finished;
            done.position = e->position;
            Raise(e, {self, done});
        }
    }
    for (u32 i = 0; i < e->link_count; ++i)
    {
        Emitter* child = Find(e->children[i]);
        if (child == nullptr)
        {
            continue;
        }
        const SubEmitterLink& link = e->links[i];
        const Vec3 from = e->desc.space == SimulationSpace::Local ? e->position : Vec3(0.0f, 0.0f, 0.0f);
        const Vec3 to = child->desc.space == SimulationSpace::Local ? child->position : Vec3(0.0f, 0.0f, 0.0f);
        child->triggers.Clear();
        for (const ParticleStepEvent& event : e->step_events)
        {
            if (event.kind == link.kind)
            {
                child->triggers.Push({event.position + (from - to), event.velocity * link.inherit, event.colour,
                                      link.inherit_colour, link.count, link.probability});
            }
        }
        StepParams cp = ParamsOf(*child);
        cp.forced_spawn = 0;  // no schedule of its own
        cp.triggers = Span<const SpawnTrigger>(child->triggers.Data(), child->triggers.Size());
        StepGroup(e->children[i].index, child, cp);
    }
}

// Keeps the newest: the list is cut back now and then, not at every push.
void ParticleWorld::Raise(Emitter* e, const ParticleEvent& event)
{
    if (e->raised.Size() == 2 * static_cast<usize>(kMaxWorldEvents))
    {
        e->raised.RemoveRange(0, kMaxWorldEvents);
        e->raised_dropped += kMaxWorldEvents;
    }
    e->raised.Push(event);
}

SimulatorReason ParticleWorld::OwnReason(const Emitter& e) const
{
    const SimulatorReason reason = Decide(e.desc);
    return reason == SimulatorReason::None && e.events_mask != 0 ? SimulatorReason::Events : reason;
}

ParticleWorld::Emitter* ParticleWorld::Root(Emitter* e)
{
    Emitter* parent = Find(e->parent);
    return parent != nullptr ? Root(parent) : e;
}

void ParticleWorld::Tree(u32 slot, Vector<u32>* out)
{
    // The root's slot, then every child below it, breadth first.
    u32 root = slot;
    while (Find(slots_[root].emitter->parent) != nullptr)
    {
        root = slots_[root].emitter->parent.index;
    }
    out->Clear();
    out->Push(root);
    for (u32 n = 0; n < out->Size(); ++n)
    {
        const Emitter& e = *slots_[(*out)[n]].emitter;
        for (u32 i = 0; i < e.link_count; ++i)
        {
            if (Find(e.children[i]) != nullptr)
            {
                out->Push(e.children[i].index);
            }
        }
    }
}

SimulatorReason ParticleWorld::TreeReason(Emitter* e)
{
    const SimulatorReason own = OwnReason(*e);
    if (own != SimulatorReason::None || (e->link_count == 0 && Find(e->parent) == nullptr))
    {
        return own;
    }
    Vector<Emitter*> group;
    group.Push(Root(e));
    for (u32 n = 0; n < group.Size(); ++n)
    {
        if (OwnReason(*group[n]) != SimulatorReason::None)
        {
            return SimulatorReason::Linked;
        }
        for (u32 i = 0; i < group[n]->link_count; ++i)
        {
            Emitter* child = Find(group[n]->children[i]);
            if (child != nullptr)
            {
                group.Push(child);
            }
        }
    }
    return SimulatorReason::None;
}

void ParticleWorld::SendLinks(u32 slot)
{
    Emitter& e = *slots_[slot].emitter;
    if (e.simulator != SimulatorKind::Gpu)
    {
        return;
    }
    GpuSubEmitter out[kMaxSubEmitterLinks];
    u32 count = 0;
    for (u32 i = 0; i < e.link_count; ++i)
    {
        if (Find(e.children[i]) != nullptr)
        {
            out[count++] = {e.children[i].index, e.links[i]};
        }
    }
    if (!backend_->SetLinks(slot, Span<const GpuSubEmitter>(out, count), Find(e.parent) != nullptr))
    {
        Vector<u32> group;
        Tree(slot, &group);
        for (const u32 member : group)
        {
            MoveToCpu(member, slots_[member].emitter.Get(), SimulatorReason::AllocationFailed);
        }
    }
}

// A group runs on one simulator: when the GPU took only part of it, all of it goes to the CPU.
void ParticleWorld::Unify(u32 slot)
{
    Vector<u32> group;
    Tree(slot, &group);
    bool cpu = false;
    for (const u32 member : group)
    {
        cpu = cpu || slots_[member].emitter->simulator == SimulatorKind::Cpu;
    }
    for (const u32 member : group)
    {
        Emitter* e = slots_[member].emitter.Get();
        if (cpu && e->simulator == SimulatorKind::Gpu)
        {
            MoveToCpu(member, e, SimulatorReason::Linked);
        }
    }
}

void ParticleWorld::PlaceTree(u32 slot)
{
    Vector<u32> group;
    Tree(slot, &group);
    for (const u32 member : group)
    {
        Place(member, slots_[member].emitter.Get());
    }
    Unify(slot);
    for (const u32 member : group)
    {
        SendLinks(member);
    }
}

Status ParticleWorld::SetEvents(ParticleHandle handle, u8 mask)
{
    Emitter* e = Find(handle);
    if (e == nullptr)
    {
        return Status::Stale;
    }
    if ((mask & ~kAllParticleEvents) != 0)
    {
        return Status::InvalidParam;
    }
    e->events_mask = mask;
    if (backend_ != nullptr)
    {
        PlaceTree(handle.index);
    }
    return Status::Ok;
}

Status ParticleWorld::Link(ParticleHandle parent, const SubEmitterLink& link, ParticleHandle child)
{
    Emitter* p = Find(parent);
    Emitter* c = Find(child);
    if (p == nullptr || c == nullptr)
    {
        return Status::Stale;
    }
    if (!link.Valid() || p->link_count == kMaxSubEmitterLinks || Find(c->parent) != nullptr ||
        c->desc.spawn.rate > 0.0f || c->desc.spawn.burst_count != 0)
    {
        return Status::InvalidParam;
    }
    // The chain above the parent must not hold the child, and the whole chain must stay short.
    u32 above = 0;
    for (Emitter* a = p; a != nullptr; a = Find(a->parent))
    {
        if (a == c)
        {
            return Status::InvalidParam;
        }
        ++above;
    }
    u32 below = 1;
    for (u32 i = 0; i < c->link_count; ++i)
    {
        Emitter* g = Find(c->children[i]);
        u32 height = 2;
        for (u32 k = 0; g != nullptr && k < g->link_count; ++k)
        {
            height = Find(g->children[k]) != nullptr ? 3 : height;
        }
        below = g != nullptr && height > below ? height : below;
    }
    if (above + below > kMaxSubEmitterDepth)
    {
        return Status::InvalidParam;
    }
    p->links[p->link_count] = link;
    p->children[p->link_count++] = child;
    c->parent = parent;
    c->state.pending_burst = 0;  // a child has no spawns of its own
    if (backend_ != nullptr)
    {
        PlaceTree(parent.index);
    }
    return Status::Ok;
}

StepParams ParticleWorld::ParamsOf(const Emitter& e) const
{
    StepParams p;
    p.gravity = gravity_;
    p.steps_per_second = config_.steps_per_second;
    p.emitter_position = e.position;
    p.emitter_velocity = e.velocity;
    p.planes = planes_;
    p.world = world_;
    p.spawn_scale = (config_.quality == ParticleQuality::Low ? 0.5f : 1.0f) * e.spawn_scale;
    p.spawn_enabled = e.spawning;
    p.throttled = e.throttled;
    p.max_steps_per_update = config_.max_steps_per_update;
    return p;
}

void ParticleWorld::Remember(Emitter* e, const HistoryStep& step)
{
    const u32 capacity = static_cast<u32>(e->history.Size());
    if (capacity == 0)
    {
        return;
    }
    e->history[e->history_next] = step;
    e->history_next = e->history_next + 1 == capacity ? 0 : e->history_next + 1;
    if (e->history_count < capacity)
    {
        ++e->history_count;
    }
}

// Room for the longest lifetime of `desc`, at most the replay bound; what was remembered is kept, oldest first.
bool ParticleWorld::SizeHistory(Emitter* e, const EmitterDesc& desc) const
{
    const u64 lifetime = static_cast<u64>(desc.lifetime.max * static_cast<f32>(config_.steps_per_second)) + 2;
    const u32 keep = static_cast<u32>(lifetime < config_.max_replay_steps ? lifetime : config_.max_replay_steps);
    if (keep <= e->history.Size())
    {
        return true;
    }
    Vector<HistoryStep> grown;
    if (!grown.TryResize(keep))
    {
        return false;
    }
    const u32 capacity = static_cast<u32>(e->history.Size());
    const u32 oldest = e->history_count == 0 ? 0 : (e->history_next + capacity - e->history_count) % capacity;
    for (u32 k = 0; k < e->history_count; ++k)
    {
        grown[k] = e->history[(oldest + k) % capacity];
    }
    e->history = Move(grown);
    e->history_next = e->history_count;
    return true;
}

void ParticleWorld::RunStep(u32 slot, Emitter* e, const StepParams& params)
{
    HistoryStep h = {e->state.step, 0, params.gravity, params.emitter_position, params.emitter_velocity};
    if (e->simulator == SimulatorKind::Cpu)
    {
        const u64 before = e->state.stats.spawned;
        StepEmitter(&e->state, e->desc, params);
        // A child's particles come from its parent's events, which a replay does not have.
        h.spawned = Find(e->parent) != nullptr ? 0 : static_cast<u32>(e->state.stats.spawned - before);
    }
    else
    {
        const u64 due = params.forced_spawn != kScheduleSpawns ? params.forced_spawn
                                                               : ScheduleSpawns(&e->state, e->desc, params);
        GpuStepRequest request;
        request.spawn = due < kMaxEmitterParticles ? static_cast<u32>(due) : kMaxEmitterParticles;
        request.step = e->state.step;
        request.gravity = params.gravity;
        request.position = params.emitter_position;
        request.velocity = params.emitter_velocity;
        request.throttled = params.throttled;
        const Emitter* parent = Find(e->parent);
        if (parent != nullptr)
        {
            const Vec3 from = parent->desc.space == SimulationSpace::Local ? parent->position : Vec3(0.0f, 0.0f, 0.0f);
            const Vec3 to = e->desc.space == SimulationSpace::Local ? e->position : Vec3(0.0f, 0.0f, 0.0f);
            request.trigger_offset = from - to;
        }
        h.spawned = backend_->Step(slot, request);
        e->state.next_index += h.spawned;
        e->state.stats.spawned += h.spawned;
        e->state.stats.dropped += due - h.spawned;
        ++e->state.step;
    }
    Remember(e, h);
}

bool ParticleWorld::MakeCpuState(const Emitter& e, CpuEmitterState* out) const
{
    return CpuEmitterState::Create(e.desc, out) == Status::Ok;
}

// Runs the remembered steps again, into `target` (a fresh CPU state) or, for null, into the backend's emptied emitter.
// The spawn counts are the remembered ones, so the particles get the indices they had and, with them, their values.
void ParticleWorld::Replay(u32 slot, Emitter* e, CpuEmitterState* target)
{
    const u32 capacity = static_cast<u32>(e->history.Size());
    const u32 count = e->history_count;
    const u32 oldest = count == 0 ? 0 : (e->history_next + capacity - count) % capacity;
    u32 total = 0;
    for (u32 k = 0; k < count; ++k)
    {
        total += e->history[(oldest + k) % capacity].spawned;
    }
    const u32 first_index = e->state.next_index - total;
    if (target != nullptr)
    {
        target->next_index = first_index;
    }
    else
    {
        backend_->Restart(slot, first_index);
    }
    for (u32 k = 0; k < count; ++k)
    {
        const HistoryStep& h = e->history[(oldest + k) % capacity];
        if (target != nullptr)
        {
            StepParams p = ParamsOf(*e);
            p.gravity = h.gravity;
            p.emitter_position = h.position;
            p.emitter_velocity = h.velocity;
            p.forced_spawn = h.spawned;
            target->step = h.step;
            StepEmitter(target, e->desc, p);
        }
        else
        {
            backend_->Step(slot, {h.spawned, h.step, h.gravity, h.position, h.velocity, true});
        }
    }
}

void ParticleWorld::MoveToCpu(u32 slot, Emitter* e, SimulatorReason reason)
{
    e->reason = reason;
    if (e->simulator == SimulatorKind::Cpu)
    {
        return;
    }
    CpuEmitterState fresh;
    if (!MakeCpuState(*e, &fresh))
    {
        Log(LogCore, LogVerbosity::Error, "particles: no memory to move an emitter to the CPU; it stops");
        e->spawning = false;
        return;  // it stays where it is
    }
    fresh.surface = Move(e->state.surface);
    Replay(slot, e, &fresh);
    fresh.step = e->state.step;
    fresh.clock_nanos = e->state.clock_nanos;
    fresh.spawn_carry = e->state.spawn_carry;
    fresh.pending_burst = e->state.pending_burst;
    fresh.next_index = e->state.next_index;
    fresh.delay_skipped = e->state.delay_skipped;
    fresh.stats = e->state.stats;
    backend_->Destroy(slot);
    e->state = Move(fresh);
    e->simulator = SimulatorKind::Cpu;
}

// Puts an emitter on the simulator the settings and its description now choose, carrying its particles over.
void ParticleWorld::Place(u32 slot, Emitter* e)
{
    const SimulatorReason reason = TreeReason(e);
    if (reason != SimulatorReason::None)
    {
        if (e->reason != reason)
        {
            LogFallback(reason);
        }
        MoveToCpu(slot, e, reason);
        return;
    }
    if (e->simulator == SimulatorKind::Gpu)
    {
        e->reason = reason;
        if (!backend_->Update(slot, e->desc, Planes()))
        {
            MoveToCpu(slot, e, SimulatorReason::AllocationFailed);
        }
        return;
    }
    if (!backend_->Create(slot, e->desc, config_, Planes()))
    {
        Log(LogCore, LogVerbosity::Warn, "particles: the GPU refused an emitter; it runs on the CPU");
        e->reason = SimulatorReason::AllocationFailed;
        return;
    }
    e->reason = SimulatorReason::None;
    Replay(slot, e, nullptr);
    CpuEmitterState schedule;  // the schedule alone: the particles are the backend's
    schedule.step = e->state.step;
    schedule.clock_nanos = e->state.clock_nanos;
    schedule.spawn_carry = e->state.spawn_carry;
    schedule.pending_burst = e->state.pending_burst;
    schedule.next_index = e->state.next_index;
    schedule.delay_skipped = e->state.delay_skipped;
    schedule.stats = e->state.stats;
    schedule.surface = Move(e->state.surface);
    e->state = Move(schedule);
    e->simulator = SimulatorKind::Gpu;
}

void ParticleWorld::ReplaceGpuBackend(ParticleGpuBackend* backend)
{
    for (u32 i = 0; i < slots_.Size(); ++i)
    {
        Emitter* e = slots_[i].emitter.Get();
        if (e != nullptr && e->simulator == SimulatorKind::Gpu)
        {
            MoveToCpu(i, e, SimulatorReason::NoBackend);
            if (e->simulator == SimulatorKind::Gpu)
            {
                Destroy({i, slots_[i].generation});  // no memory for it: it cannot stay on a simulator that goes
            }
        }
    }
    backend_ = backend;
    PlaceAll();
}

void ParticleWorld::ApplyConfig(const ParticleConfig& config)
{
    const u32 rate = config_.steps_per_second;
    const u32 replay = config_.max_replay_steps;
    config_ = config;
    config_.steps_per_second = rate;  // the history is counted in steps
    config_.max_replay_steps = replay;
    if (config_.max_steps_per_update < 1)
    {
        config_.max_steps_per_update = 1;
    }
    PlaceAll();
}

void ParticleWorld::PlaceAll()
{
    for (u32 i = 0; i < slots_.Size(); ++i)
    {
        if (slots_[i].emitter)
        {
            Place(i, slots_[i].emitter.Get());
        }
    }
    for (u32 i = 0; i < slots_.Size(); ++i)
    {
        if (slots_[i].emitter)
        {
            Unify(i);
            SendLinks(i);
        }
    }
}

namespace
{

u64 WorldScaled(u64 nanos, f32 scale)
{
    return scale == 1.0f ? nanos : static_cast<u64>(static_cast<f64>(nanos) * static_cast<f64>(scale));
}

}  // namespace

Status ParticleWorld::SetTimeScale(ParticleHandle handle, f32 scale)
{
    Emitter* e = Find(handle);
    if (e == nullptr)
    {
        return Status::Stale;
    }
    if (!(scale >= 0.0f && scale <= 100.0f))
    {
        return Status::InvalidParam;
    }
    e->time_scale = scale;
    return Status::Ok;
}

Status ParticleWorld::SetSpawnScale(ParticleHandle handle, f32 scale)
{
    Emitter* e = Find(handle);
    if (e == nullptr)
    {
        return Status::Stale;
    }
    if (!(scale >= 0.0f && scale <= 1.0f))
    {
        return Status::InvalidParam;
    }
    e->spawn_scale = scale;
    return Status::Ok;
}

Status ParticleWorld::CatchUp(ParticleHandle handle, u64 nanos, bool report_finish)
{
    Emitter* e = Find(handle);
    if (e == nullptr)
    {
        return Status::Stale;
    }
    if (Find(e->parent) != nullptr)
    {
        return Status::Ok;  // its root's catch-up steps it
    }
    const f64 steps = static_cast<f64>(nanos) * static_cast<f64>(config_.steps_per_second) / 1.0e9 + 0.001;
    const u32 count = steps < static_cast<f64>(config_.max_replay_steps) ? static_cast<u32>(steps)
                                                                         : config_.max_replay_steps;
    const StepParams p = ParamsOf(*e);
    for (u32 k = 0; k < count; ++k)
    {
        StepGroup(handle.index, e, p);
    }
    Vector<u32> group;
    Tree(handle.index, &group);
    for (const u32 member : group)
    {
        // What happened in the time made up is not news, except that an emitter finished: that is said only once.
        auto& raised = slots_[member].emitter->raised;
        usize kept = 0;
        for (usize i = 0; i < raised.Size(); ++i)
        {
            if (report_finish && raised[i].event.kind == ParticleEventKind::Finished)
            {
                raised[kept++] = raised[i];
            }
        }
        raised.Resize(kept);
    }
    EndPrewarm(&e->state, config_.steps_per_second);
    return Status::Ok;
}

const EmitterDesc* ParticleWorld::Description(ParticleHandle handle) const
{
    const Emitter* e = const_cast<ParticleWorld*>(this)->Find(handle);
    return e != nullptr ? &e->desc : nullptr;
}

ParticleHandle ParticleWorld::Parent(ParticleHandle handle) const
{
    const Emitter* e = const_cast<ParticleWorld*>(this)->Find(handle);
    return e != nullptr ? e->parent : ParticleHandle();
}

Status ParticleWorld::SetPriority(ParticleHandle handle, u8 priority)
{
    Emitter* e = Find(handle);
    if (e == nullptr)
    {
        return Status::Stale;
    }
    e->priority = priority;
    return Status::Ok;
}

u8 ParticleWorld::Priority(ParticleHandle handle) const
{
    const Emitter* e = const_cast<ParticleWorld*>(this)->Find(handle);
    return e != nullptr ? e->priority : 0;
}

Vec3 ParticleWorld::Position(ParticleHandle handle) const
{
    const Emitter* e = const_cast<ParticleWorld*>(this)->Find(handle);
    return e != nullptr ? e->position : Vec3(0.0f, 0.0f, 0.0f);
}

bool ParticleWorld::Finished(ParticleHandle handle) const
{
    ParticleWorld* self = const_cast<ParticleWorld*>(this);
    const Emitter* e = self->Find(handle);
    if (e == nullptr)
    {
        return false;
    }
    return self->Find(e->parent) != nullptr ? Count(handle) == 0 : e->finished && Count(handle) == 0;
}

void ParticleWorld::Handles(Vector<ParticleHandle>* out) const
{
    for (u32 i = 0; i < slots_.Size(); ++i)
    {
        if (slots_[i].emitter)
        {
            out->Push({i, slots_[i].generation});
        }
    }
}

Vec3 ParticleWorld::Velocity(ParticleHandle handle) const
{
    const Emitter* e = const_cast<ParticleWorld*>(this)->Find(handle);
    return e != nullptr ? e->velocity : Vec3(0.0f, 0.0f, 0.0f);
}

u32 ParticleWorld::Count(ParticleHandle handle) const
{
    const Emitter* e = const_cast<ParticleWorld*>(this)->Find(handle);
    if (e == nullptr)
    {
        return 0;
    }
    return e->simulator == SimulatorKind::Gpu ? backend_->WindowCount(handle.index) : e->state.buffer.count;
}

Status ParticleWorld::Create(const EmitterDesc& desc, const EmitterOptions& options, ParticleHandle* out)
{
    ENGINE_ASSERT(out != nullptr, "ParticleWorld::Create: null out");
    *out = ParticleHandle();
    if (desc.Validate() != Status::Ok || !WorldFinite(options.position))
    {
        return Status::InvalidParam;
    }
    const u64 samples = static_cast<u64>(desc.capacity) * desc.trail.points;
    // The capacity each simulator holds has a budget of its own.
    const auto fits = [&](SimulatorKind kind)
    {
        const u32 budget = kind == SimulatorKind::Gpu ? config_.max_particles : config_.max_particles_cpu;
        return CapacityOn(kind) + desc.capacity <= static_cast<u64>(budget) * kCapacityBudgetFactor;
    };
    if (desc.capacity > config_.max_per_emitter ||
        !fits(Decide(desc) == SimulatorReason::None ? SimulatorKind::Gpu : SimulatorKind::Cpu) ||
        trail_total_ + samples > config_.max_trail_points || live_ >= kMaxWorldEmitters)
    {
        return Status::Budget;
    }
    UniquePtr<Emitter> emitter = MakeUnique<Emitter>();
    emitter->desc = desc;
    emitter->position = options.position;
    emitter->priority = options.priority;
    emitter->order = next_order_;
    // The lowest free slot.
    u32 index = 0;
    while (index < slots_.Size() && slots_[index].emitter)
    {
        ++index;
    }
    Emitter* e = emitter.Get();
    e->spawning = options.playing;
    if ((backend_ != nullptr || keep_history_) && !SizeHistory(e, desc))
    {
        return Status::Budget;
    }
    e->reason = Decide(desc);
    if (e->reason == SimulatorReason::None && backend_->Create(index, desc, config_, Planes()))
    {
        e->simulator = SimulatorKind::Gpu;
        backend_->Restart(index, 0);
    }
    else
    {
        if (e->reason == SimulatorReason::None)
        {
            e->reason = SimulatorReason::AllocationFailed;
            if (!fits(SimulatorKind::Cpu))
            {
                return Status::Budget;
            }
        }
        LogFallback(e->reason);
        const Status made = CpuEmitterState::Create(desc, &e->state);
        if (made != Status::Ok)
        {
            return made;
        }
    }
    if (index == slots_.Size())
    {
        slots_.Push(Slot());
    }
    if (desc.spawn.prewarm && options.playing && options.prewarm)
    {
        const StepParams p = ParamsOf(*e);
        const u32 steps = BeginPrewarm(&e->state, e->desc, p, config_.max_replay_steps);
        for (u32 k = 0; k < steps; ++k)
        {
            RunStep(index, e, p);
        }
        EndPrewarm(&e->state, config_.steps_per_second);
    }
    ++next_order_;
    trail_total_ += samples;
    ++live_;
    slots_[index].emitter = Move(emitter);
    out->index = index;
    out->generation = slots_[index].generation;
    return Status::Ok;
}

Status ParticleWorld::Destroy(ParticleHandle handle)
{
    Emitter* e = Find(handle);
    if (e == nullptr)
    {
        return Status::Stale;
    }
    Slot& slot = slots_[handle.index];
    // The links to and from it go; what it leaves behind may run elsewhere now.
    Vector<u32> relatives;
    Emitter* parent = Find(e->parent);
    if (parent != nullptr)
    {
        u32 kept = 0;
        for (u32 i = 0; i < parent->link_count; ++i)
        {
            if (parent->children[i] != handle)
            {
                parent->children[kept] = parent->children[i];
                parent->links[kept++] = parent->links[i];
            }
        }
        parent->link_count = kept;
        relatives.Push(e->parent.index);
    }
    for (u32 i = 0; i < e->link_count; ++i)
    {
        Emitter* child = Find(e->children[i]);
        if (child != nullptr)
        {
            child->parent = ParticleHandle();
            // It counted its parent's steps: its own clock goes on from there.
            const u64 sps = config_.steps_per_second;
            child->state.clock_nanos = (child->state.step * 1000000000ull + sps - 1) / sps;
            relatives.Push(e->children[i].index);
        }
    }
    if (e->simulator == SimulatorKind::Gpu)
    {
        backend_->Destroy(handle.index);
    }
    trail_total_ -= static_cast<u64>(e->desc.capacity) * e->desc.trail.points;
    AddCounters(e->state.stats, &retired_);
    slot.emitter.Reset();
    ++slot.generation;
    if (slot.generation == 0)
    {
        slot.generation = 1;  // 0 is never a generation
    }
    --live_;
    for (const u32 index : relatives)
    {
        if (backend_ != nullptr)
        {
            PlaceTree(index);
        }
    }
    return Status::Ok;
}

Status ParticleWorld::Play(ParticleHandle handle)
{
    Emitter* e = Find(handle);
    if (e == nullptr)
    {
        return Status::Stale;
    }
    e->spawning = true;
    return Status::Ok;
}

Status ParticleWorld::Restart(ParticleHandle handle)
{
    Emitter* e = Find(handle);
    if (e == nullptr)
    {
        return Status::Stale;
    }
    CpuEmitterState& s = e->state;
    s.step = 0;
    s.clock_nanos = 0;
    s.spawn_carry = 0;
    s.delay_skipped = false;
    e->finished = false;
    e->spawning = true;
    return Status::Ok;
}

Status ParticleWorld::Stop(ParticleHandle handle)
{
    Emitter* e = Find(handle);
    if (e == nullptr)
    {
        return Status::Stale;
    }
    e->spawning = false;
    return Status::Ok;
}

Status ParticleWorld::Burst(ParticleHandle handle, u32 count)
{
    Emitter* e = Find(handle);
    if (e == nullptr)
    {
        return Status::Stale;
    }
    if (count > kMaxEmitterParticles || Find(e->parent) != nullptr)
    {
        return Status::InvalidParam;
    }
    const u32 total = e->state.pending_burst + count;
    e->state.pending_burst = total > kMaxEmitterParticles ? kMaxEmitterParticles : total;
    return Status::Ok;
}

Status ParticleWorld::SetTransform(ParticleHandle handle, const Vec3& position, const Vec3& velocity)
{
    Emitter* e = Find(handle);
    if (e == nullptr)
    {
        return Status::Stale;
    }
    if (!WorldFinite(position) || !WorldFinite(velocity))
    {
        return Status::InvalidParam;
    }
    e->position = position;
    e->velocity = velocity;
    return Status::Ok;
}

Status ParticleWorld::SetParameter(ParticleHandle handle, const EmitterDesc& desc)
{
    Emitter* e = Find(handle);
    if (e == nullptr)
    {
        return Status::Stale;
    }
    if (desc.Validate() != Status::Ok || desc.capacity != e->desc.capacity ||
        desc.trail.points != e->desc.trail.points || desc.trail.step != e->desc.trail.step)
    {
        return Status::InvalidParam;
    }
    CpuEmitterState& s = e->state;
    if (e->simulator == SimulatorKind::Cpu && desc.collision.mode != CollisionMode::Off &&
        (s.segments.Size() < desc.capacity || s.hits.Size() < desc.capacity || s.world_hits.Size() < desc.capacity ||
         s.segment_slot.Size() < desc.capacity))
    {
        if (!s.segments.TryResize(desc.capacity) || !s.hits.TryResize(desc.capacity) ||
            !s.world_hits.TryResize(desc.capacity) || !s.segment_slot.TryResize(desc.capacity))
        {
            return Status::Budget;
        }
    }
    if ((backend_ != nullptr || keep_history_) && !SizeHistory(e, desc))
    {
        return Status::Budget;
    }
    e->desc = desc;
    if (backend_ != nullptr)
    {
        PlaceTree(handle.index);
    }
    return Status::Ok;
}

void ParticleWorld::SetGravity(const Vec3& gravity)
{
    if (WorldFinite(gravity))
    {
        gravity_ = gravity;
    }
}

void ParticleWorld::SetCollision(const CollisionWorld* planes, const CollisionWorld* world)
{
    planes_ = planes;
    world_ = world;
    planes_revision_ = Planes() != nullptr ? Planes()->Revision() : 0;
    if (backend_ != nullptr)
    {
        PlaceAll();
    }
}

void ParticleWorld::StepRange(void* user, usize begin, usize end)
{
    StepJob* job = static_cast<StepJob*>(user);
    ParticleWorld* w = job->world;
    for (usize i = begin; i < end; ++i)
    {
        const u32 slot = w->live_slots_[static_cast<u32>(i)];
        Emitter& e = *w->slots_[slot].emitter;
        if (e.simulator != SimulatorKind::Cpu || w->Find(e.parent) != nullptr)
        {
            continue;  // a child steps with its root
        }
        const StepParams p = w->ParamsOf(e);
        const u32 due = TakeDueSteps(&e.state, p, WorldScaled(job->frame_nanos, e.time_scale));
        for (u32 k = 0; k < due; ++k)
        {
            w->StepGroup(slot, &e, p);
        }
    }
}

void ParticleWorld::Update(u64 frame_nanos)
{
    delivered_ = Move(pending_);
    pending_ = Vector<ParticleEvent>();
    if (!config_.enabled || live_ == 0)
    {
        return;
    }
    // A solid added to the set since the GPU took its copy.
    if (backend_ != nullptr && Planes() != nullptr && Planes()->Revision() != planes_revision_)
    {
        planes_revision_ = Planes()->Revision();
        PlaceAll();
    }
    live_slots_.Clear();
    for (u32 i = 0; i < slots_.Size(); ++i)
    {
        if (!slots_[i].emitter)
        {
            continue;
        }
        live_slots_.Push(i);
        Emitter& e = *slots_[i].emitter;
        if (e.simulator != SimulatorKind::Gpu)
        {
            continue;
        }
        if (!backend_->Alive(i))
        {
            Vector<u32> group;
            Tree(i, &group);
            for (const u32 member : group)
            {
                MoveToCpu(member, slots_[member].emitter.Get(), SimulatorReason::AllocationFailed);
            }
        }
        else if (backend_->TakeReplayRequest(i))
        {
            Replay(i, &e, nullptr);
        }
    }
    // Throttle: rank by priority (higher kept first), then by creation (older first); the emitters past the budget
    // drop their spawns for this update. The ranking is a total order (the creation order is unique), so it does not
    // depend on how the sort breaks ties.
    ranked_.Clear();
    for (u32 i = 0; i < live_slots_.Size(); ++i)
    {
        ranked_.Push(live_slots_[i]);
    }
    const Vector<Slot>& slots = slots_;
    Sort(Span<u32>(ranked_.Data(), ranked_.Size()),
         [&slots](u32 a, u32 b)
         {
             const Emitter& x = *slots[a].emitter;
             const Emitter& y = *slots[b].emitter;
             if (x.priority != y.priority)
             {
                 return x.priority > y.priority;
             }
             return x.order < y.order;
         });
    u64 kept[2] = {0, 0};  // per simulator: each has its own budget
    bool over[2] = {false, false};
    for (u32 i = 0; i < ranked_.Size(); ++i)
    {
        Emitter& e = *slots_[ranked_[i]].emitter;
        const bool gpu = e.simulator == SimulatorKind::Gpu;
        const u32 side = gpu ? 1 : 0;
        kept[side] += gpu ? backend_->WindowCount(ranked_[i]) : e.state.buffer.count;
        if (kept[side] > (gpu ? config_.max_particles : config_.max_particles_cpu))
        {
            over[side] = true;
        }
        e.throttled = over[side];
    }
    StepJob job;
    job.world = this;
    job.frame_nanos = frame_nanos;
    // One job per emitter: the work of an emitter is its own, so the result is the same at any thread count.
    jobs::ParallelForBlocking(scheduler_, live_slots_.Size(), 1, &ParticleWorld::StepRange, &job);
    // The backend is called from this thread only.
    for (u32 i = 0; i < live_slots_.Size(); ++i)
    {
        const u32 slot = live_slots_[i];
        Emitter& e = *slots_[slot].emitter;
        if (e.simulator != SimulatorKind::Gpu || Find(e.parent) != nullptr)
        {
            continue;
        }
        const StepParams p = ParamsOf(e);
        const u32 due = TakeDueSteps(&e.state, p, WorldScaled(frame_nanos, e.time_scale));
        for (u32 k = 0; k < due; ++k)
        {
            StepGroup(slot, &e, p);
        }
    }
    // Emitter order, then each emitter's own: the same at any thread count.
    for (u32 i = 0; i < live_slots_.Size(); ++i)
    {
        Emitter& e = *slots_[live_slots_[i]].emitter;
        for (const ParticleEvent& event : e.raised)
        {
            pending_.Push(event);
        }
        e.raised.Clear();
        events_dropped_ += e.raised_dropped;
        e.raised_dropped = 0;
    }
    if (pending_.Size() > kMaxWorldEvents)
    {
        const usize excess = pending_.Size() - kMaxWorldEvents;
        events_dropped_ += excess;
        pending_.RemoveRange(0, excess);
    }
}

u64 ParticleWorld::LiveParticles() const
{
    u64 total = 0;
    for (u32 i = 0; i < slots_.Size(); ++i)
    {
        if (slots_[i].emitter)
        {
            const Emitter& e = *slots_[i].emitter;
            total += e.simulator == SimulatorKind::Gpu ? backend_->WindowCount(i) : e.state.buffer.count;
        }
    }
    return total;
}

u64 ParticleWorld::Hash() const
{
    Fnv1a64Builder h;
    for (u32 i = 0; i < slots_.Size(); ++i)
    {
        if (slots_[i].emitter)
        {
            h.AddU64Bytes(static_cast<u64>(i) | (static_cast<u64>(slots_[i].generation) << 32));
            const Emitter& e = *slots_[i].emitter;
            if (e.simulator == SimulatorKind::Gpu)
            {
                h.AddU64Bytes(e.state.step);
                h.AddU64Bytes(e.state.next_index);
            }
            else
            {
                h.AddU64Bytes(StateHash(e.state));
            }
        }
    }
    return h.Value();
}

void ParticleWorld::AddCounters(const EmitterStats& from, WorldStats* to)
{
    to->spawned += from.spawned;
    to->dropped += from.dropped;
    to->throttled += from.throttled;
    to->skipped_steps += from.skipped_steps;
    to->collisions += from.collisions;
    to->bad_hits += from.bad_hits;
}

WorldStats ParticleWorld::Stats() const
{
    WorldStats total = retired_;
    for (u32 i = 0; i < slots_.Size(); ++i)
    {
        if (slots_[i].emitter)
        {
            const EmitterStats& s = slots_[i].emitter->state.stats;
            total.gpu_emitters += slots_[i].emitter->simulator == SimulatorKind::Gpu ? 1 : 0;
            total.cpu_emitters += slots_[i].emitter->simulator == SimulatorKind::Cpu ? 1 : 0;
            AddCounters(s, &total);
        }
    }
    return total;
}

}  // namespace vse::particles
