#include "navigation/path_service.h"

#include "jobs/parallel_for.h"
#include "log/assert.h"
#include "navigation/nav_math.h"

namespace vse::nav
{

namespace
{

u32 PsClamp(u32 value, u32 low, u32 high)
{
    return value < low ? low : (value > high ? high : value);
}

// One running search's share of a frame: the query that runs it, the expansions it may make, and what it did.
struct PsWork
{
    NavMeshQuery* query = nullptr;
    u32 allowed = 0;
    u32 used = 0;
    Status status = Status::InProgress;
};

void PsRunSlices(void* user, usize begin, usize end)
{
    PsWork* work = static_cast<PsWork*>(user);
    for (usize i = begin; i < end; ++i)
    {
        work[i].status = work[i].query->UpdateSliced(work[i].allowed, &work[i].used);
    }
}

}  // namespace

PathService::PathService(const NavMesh* mesh, jobs::Scheduler* scheduler, const PathServiceConfig& config)
    : mesh_(mesh), scheduler_(scheduler), config_(config)
{
    config_.max_active = PsClamp(config_.max_active, 1, 4096);
    config_.max_nodes = PsClamp(config_.max_nodes, 1, kMaxPoolNodes);
    if (static_cast<u64>(config_.max_active) * config_.max_nodes > kMaxServiceNodes)
    {
        config_.max_nodes = PsClamp(kMaxServiceNodes / config_.max_active, 1, kMaxPoolNodes);
    }
    const u64 address = static_cast<u64>(reinterpret_cast<usize>(this));
    owner_ = static_cast<u32>((address * 0x9E3779B97F4A7C15ull) >> 32) | 1u;
    config_.slice_nodes = config_.slice_nodes < 1 ? 1u : config_.slice_nodes;
    config_.search_budget = config_.search_budget < 1 ? 1u : config_.search_budget;
    slots_.Resize(config_.max_active);
    slot_used_.Resize(config_.max_active);
    for (u32 i = 0; i < config_.max_active; ++i)
    {
        slots_[i] = MakeUnique<NavMeshQuery>(mesh_, config_.max_nodes);
        slots_[i]->SetBudget(config_.search_budget);
        slot_used_[i] = 0;
    }
}

PathService::Held* PathService::Find(QueryTicket ticket)
{
    if (ticket.owner != owner_)
    {
        return nullptr;
    }
    u32 low = 0;
    u32 high = static_cast<u32>(tickets_.Size());
    while (low < high)
    {
        const u32 mid = low + (high - low) / 2;
        if (tickets_[mid].id < ticket.id)
        {
            low = mid + 1;
        }
        else
        {
            high = mid;
        }
    }
    if (low < tickets_.Size() && tickets_[low].id == ticket.id && tickets_[low].state != State::Dropped)
    {
        return &tickets_[low];
    }
    return nullptr;
}

bool PathService::Before(const Held& a, const Held& b) const
{
    return a.priority != b.priority ? a.priority > b.priority : a.id < b.id;
}

Status PathService::Request(PolyRef start, PolyRef end, const Vec3& start_pos, const Vec3& end_pos,
                            const Filter& filter, i32 priority, QueryTicket* ticket)
{
    *ticket = QueryTicket();
    if (!IsFinitePoint(start_pos) || !IsFinitePoint(end_pos) || filter.Validate() != Status::Ok)
    {
        return Status::InvalidParam;
    }
    if (tickets_.Size() - dropped_ >= kMaxPathRequests)
    {
        return Status::Budget;
    }
    Held h;
    h.id = next_id_++;
    h.priority = priority;
    h.start = start;
    h.end = end;
    h.start_pos = start_pos;
    h.end_pos = end_pos;
    h.filter = filter;
    tickets_.Push(Move(h));
    ticket->id = tickets_[tickets_.Size() - 1].id;
    ticket->owner = owner_;
    return Status::Ok;
}

Status PathService::Poll(QueryTicket ticket, PathResult* out)
{
    Held* h = Find(ticket);
    if (h == nullptr)
    {
        return Status::Stale;
    }
    if (h->state != State::Finished)
    {
        return Status::InProgress;
    }
    *out = Move(h->result);
    h->state = State::Dropped;
    ++dropped_;
    return Status::Ok;
}

Status PathService::Cancel(QueryTicket ticket)
{
    Held* h = Find(ticket);
    if (h == nullptr)
    {
        return Status::Stale;
    }
    if (h->state == State::Running)
    {
        slot_used_[h->slot] = 0;
    }
    h->result = PathResult();
    h->state = State::Dropped;
    ++dropped_;
    return Status::Ok;
}

u32 PathService::PendingCount() const
{
    u32 n = 0;
    for (const Held& h : tickets_)
    {
        n += (h.state == State::Queued || h.state == State::Running) ? 1u : 0u;
    }
    return n;
}

void PathService::Finish(Held* h, Status status, u64 frame)
{
    h->state = State::Finished;
    h->result.status = status;
    h->result.frame = frame;
}

void PathService::Update(u32 frame_budget)
{
    ++frame_;
    last_expansions_ = 0;
    // 0. Drop what was collected or cancelled, once there is enough of it to be worth the move.
    if (dropped_ > 0 && dropped_ * 2 >= tickets_.Size())
    {
        u32 keep = 0;
        for (u32 i = 0; i < tickets_.Size(); ++i)
        {
            if (tickets_[i].state == State::Dropped)
            {
                continue;
            }
            if (keep != i)
            {
                tickets_[keep] = Move(tickets_[i]);
            }
            ++keep;
        }
        tickets_.Resize(keep);
        dropped_ = 0;
    }
    // 1. Start queued requests while a slot is free, best first.
    for (;;)
    {
        u32 slot = config_.max_active;
        for (u32 i = 0; i < config_.max_active; ++i)
        {
            if (slot_used_[i] == 0)
            {
                slot = i;
                break;
            }
        }
        if (slot == config_.max_active)
        {
            break;
        }
        Held* pick = nullptr;
        for (Held& h : tickets_)
        {
            if (h.state == State::Queued && (pick == nullptr || Before(h, *pick)))
            {
                pick = &h;
            }
        }
        if (pick == nullptr)
        {
            break;
        }
        NavMeshQuery& query = *slots_[slot];
        const Status init = query.InitSliced(pick->start, pick->end, pick->start_pos, pick->end_pos, pick->filter);
        if (init != Status::Ok)
        {
            pick->result.path.Clear();
            pick->result.cost = 0.0f;
            Finish(pick, init, frame_);
            continue;
        }
        pick->state = State::Running;
        pick->slot = slot;
        slot_used_[slot] = 1;
    }
    // 2. The running searches in service order.
    Vector<Held*> running;
    for (Held& h : tickets_)
    {
        if (h.state == State::Running)
        {
            running.Push(&h);
        }
    }
    for (u32 i = 1; i < running.Size(); ++i)  // insertion sort (stable, deterministic)
    {
        Held* x = running[i];
        u32 j = i;
        while (j > 0 && Before(*x, *running[j - 1]))
        {
            running[j] = running[j - 1];
            --j;
        }
        running[j] = x;
    }
    // 3. Rounds: each unfinished search takes its share of what is left, in service order, up to `slice_nodes` in all
    // this frame; what a search that finished early did not use goes to the next round.
    Vector<u32> frame_used;
    Vector<Status> status;
    frame_used.Resize(running.Size());
    status.Resize(running.Size());
    for (u32 i = 0; i < running.Size(); ++i)
    {
        frame_used[i] = 0;
        status[i] = Status::InProgress;
    }
    u32 spent = 0;
    for (u32 round = 0; round < 16 && spent < frame_budget; ++round)
    {
        Vector<PsWork> work;
        Vector<u32> who;
        u32 remaining = frame_budget - spent;
        for (u32 i = 0; i < running.Size() && remaining > 0; ++i)
        {
            if (status[i] != Status::InProgress || frame_used[i] >= config_.slice_nodes)
            {
                continue;
            }
            PsWork item;
            item.query = slots_[running[i]->slot].Get();
            const u32 room = config_.slice_nodes - frame_used[i];
            item.allowed = remaining < room ? remaining : room;
            remaining -= item.allowed;
            work.Push(item);
            who.Push(i);
        }
        if (work.Size() == 0)
        {
            break;
        }
        jobs::ParallelForBlocking(scheduler_, work.Size(), 1, &PsRunSlices, work.Data());
        u32 progress = 0;
        for (u32 k = 0; k < work.Size(); ++k)
        {
            const u32 i = who[k];
            frame_used[i] += work[k].used;
            spent += work[k].used;
            progress += work[k].used;
            status[i] = work[k].status;
        }
        if (progress == 0)
        {
            break;
        }
    }
    last_expansions_ = spent;
    // 4. Publish in service order.
    for (u32 i = 0; i < running.Size(); ++i)
    {
        Held* h = running[i];
        if (status[i] == Status::InProgress)
        {
            continue;
        }
        NavMeshQuery& query = *slots_[h->slot];
        if (status[i] == Status::Stale && !h->retried)
        {
            h->retried = true;  // a tile changed under the search: start again once
            h->result.retries = 1;
            slot_used_[h->slot] = 0;
            h->state = State::Queued;
            continue;
        }
        h->result.path.Clear();
        const Status final_status = query.FinalizeSliced(&h->result.path, &h->result.cost);
        slot_used_[h->slot] = 0;
        Finish(h, final_status, frame_);
    }
}

}  // namespace vse::nav
