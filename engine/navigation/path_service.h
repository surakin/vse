#pragma once

//! Path queries as tickets: requests are queued, run in slices on the job scheduler within a node budget shared by all
//! of them, and published at the frame's sync point in service order, so the finished paths and the frame each one
//! finishes in do not depend on the number of threads.

#include "containers/unique_ptr.h"
#include "containers/vector.h"
#include "jobs/scheduler.h"
#include "navigation/nav_mesh.h"
#include "navigation/nav_query.h"
#include "navigation/refs.h"
#include "navigation/status.h"
#include "types.h"

namespace vse::nav
{

/// The most search nodes all the pools of a `PathService` hold together.
inline constexpr u32 kMaxServiceNodes = 1u << 22;

/// The most requests a `PathService` holds at once (queued, running and finished but not yet collected).
inline constexpr u32 kMaxPathRequests = 1u << 20;

/// Names a request of a `PathService`.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: plain data.
struct QueryTicket
{
    u64 id = 0;     ///< Numbers the requests in the order they were made, from 1; 0 names none.
    u32 owner = 0;  ///< Names the service that made it; another service does not accept it.

    /// Returns whether it names a request.
    ///
    /// - Fails: never.
    bool IsValid() const { return id != 0; }
    /// Compares two tickets.
    ///
    /// - Fails: never.
    bool operator==(const QueryTicket& other) const { return id == other.id && owner == other.owner; }
};

/// How a `PathService` is sized.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: plain data.
struct PathServiceConfig
{
    u32 max_active = 32;       ///< The searches that run at once; the others wait in the queue, 1 to 4096.
    u32 max_nodes = 2048;      ///< The node pool of each search, 1 to `kMaxPoolNodes`.
    u32 slice_nodes = 128;     ///< The most node expansions one search gets in a frame, at least 1.
    u32 search_budget = 2000;  ///< The most node expansions of one search over all its frames (`SetBudget`).
};

/// A finished request.
///
/// - Thread-safety: thread-compatible; separate values are independent.
/// - Ownership: owns its path.
struct PathResult
{
    Status status = Status::Ok;  ///< As `NavMeshQuery::FindPath` reports it, or `Stale` after a second tile change.
    Vector<PolyRef> path;        ///< The polygons, empty on `InvalidParam`, `NotFound` and `Stale`.
    f32 cost = 0.0f;             ///< The cost of the route.
    u64 frame = 0;               ///< The frame (the count of `Update` calls) it finished in.
    u32 retries = 0;             ///< How many times it went back to the queue after a tile changed under it (0 or 1).
};

/// Runs path queries over several frames on the job scheduler.
///
/// `Request` queues a query and returns its ticket. Each frame the owner calls `Update` once, at the frame's sync
/// point and on the main thread: it starts queued requests as slots free up (higher priority first, then lower ticket),
/// hands each running search a slice of the frame's node budget in that same order, runs the slices as jobs (a search
/// that finishes early leaves its share to the others, handed out again in the same order), then publishes the finished
/// ones in ticket order. A slice of one search depends only on that search, so the paths, their costs and the frame
/// they finish in are the same at any thread count, and a path is the one the synchronous `NavMeshQuery::FindPath`
/// finds. A search that meets a tile replaced since it started goes back to the queue once and starts again with its
/// first references, so the retry helps when the changed tile was met on the way; when it held the start or the end
/// polygon, the request finishes `Stale`. The mesh must not change while `Update` runs.
///
/// - Thread-safety: thread-compatible; every method but `Update`'s jobs runs on the owner's thread. `Update` runs only
///   on participant 0 of the scheduler, outside any job.
/// - Ownership: borrows the mesh and the scheduler, which must outlive it; owns the queued requests, the search
///   states and the finished results.
class PathService
{
public:
    /// Makes a service.
    ///
    /// - Param mesh: not null.
    /// - Param scheduler: runs the slices; null runs them on the calling thread, with the same results.
    /// - Param config: the sizes; values outside their ranges are clamped.
    /// - Ownership: borrows the mesh and the scheduler.
    PathService(const NavMesh* mesh, jobs::Scheduler* scheduler, const PathServiceConfig& config);

    /// Queues a path request.
    ///
    /// - Param start: the polygon the route starts in.
    /// - Param end: the polygon it ends in.
    /// - Param start_pos: where in `start` it starts; finite.
    /// - Param end_pos: where in `end` it ends; finite.
    /// - Param filter: a valid filter; copied.
    /// - Param priority: a higher number is served first.
    /// - Param ticket: receives the ticket; not null.
    /// - Returns: `Ok`; `InvalidParam` for a number that is not finite or a bad filter; `Budget` when
    ///   `kMaxPathRequests` are held. A reference that is not valid is reported in the result, not here.
    /// - Ownership: the arguments are copied.
    /// - Fails: as the return says; `ticket` names none then.
    Status Request(PolyRef start, PolyRef end, const Vec3& start_pos, const Vec3& end_pos, const Filter& filter,
                   i32 priority, QueryTicket* ticket);

    /// Collects a finished request, which ends it.
    ///
    /// - Param ticket: a ticket of this service.
    /// - Param out: receives the result when the call returns `Ok`; replaced; not null.
    /// - Returns: `Ok` when it was finished (its status is in `out->status`); `InProgress` when it is queued or
    ///   running; `Stale` for a ticket that was never made, was cancelled or was collected already.
    /// - Ownership: the path moves to `out`.
    /// - Fails: as the return says.
    Status Poll(QueryTicket ticket, PathResult* out);

    /// Drops a request, queued, running or finished.
    ///
    /// - Param ticket: a ticket of this service.
    /// - Returns: `Ok`, or `Stale` for a ticket that is not held.
    /// - Fails: as the return says.
    Status Cancel(QueryTicket ticket);

    /// Runs one frame of the service: starts requests, runs a slice of each running search within the budget and
    /// publishes what finished.
    ///
    /// - Param frame_budget: the most node expansions all searches may make in this frame (the setting
    ///   `nav.query_budget_nodes`).
    /// - Aborts: not called on participant 0 of the scheduler outside any job.
    /// - Thread-safety: owner-thread-only; the mesh must not change meanwhile.
    void Update(u32 frame_budget);

    /// Returns the number of `Update` calls so far.
    ///
    /// - Fails: never.
    u64 Frame() const { return frame_; }
    /// Returns the node expansions the last `Update` made, at most its budget.
    ///
    /// - Fails: never.
    u32 LastFrameExpansions() const { return last_expansions_; }
    /// Returns the requests that are queued or running.
    ///
    /// - Fails: never.
    u32 PendingCount() const;
    /// Returns the requests held in all, finished ones included.
    ///
    /// - Fails: never.
    u32 HeldCount() const { return static_cast<u32>(tickets_.Size() - dropped_); }

private:
    enum class State : u8
    {
        Queued,
        Running,
        Finished,
        Dropped  // collected or cancelled; removed at the next Update
    };

    struct Held
    {
        u64 id = 0;
        State state = State::Queued;
        bool retried = false;
        i32 priority = 0;
        u32 slot = 0;
        PolyRef start;
        PolyRef end;
        Vec3 start_pos;
        Vec3 end_pos;
        Filter filter;
        PathResult result;
    };

    Held* Find(QueryTicket ticket);
    bool Before(const Held& a, const Held& b) const;
    void Finish(Held* h, Status status, u64 frame);

    const NavMesh* mesh_;
    jobs::Scheduler* scheduler_;
    PathServiceConfig config_;
    Vector<UniquePtr<NavMeshQuery>> slots_;
    Vector<u8> slot_used_;
    Vector<Held> tickets_;  // ascending by id
    u32 dropped_ = 0;
    u32 owner_ = 0;
    u64 next_id_ = 1;
    u64 frame_ = 0;
    u32 last_expansions_ = 0;
};

}  // namespace vse::nav
