// Sliced searches and the path service: a sliced search equals the synchronous one, requests finish identically at any
// thread count, priorities, cancelling, the frame budget and a tile that changes under a running search.
#include <catch2/catch_test_macros.hpp>

#include "containers/vector.h"
#include "jobs/scheduler.h"
#include "lang/scalar.h"
#include "navigation/nav_mesh.h"
#include "navigation/nav_query.h"
#include "navigation/path_service.h"
#include "path_world.h"

using namespace vse;
using namespace vse::nav;

namespace
{

jobs::Scheduler::Config SvConfigFor(usize participants)
{
    jobs::Scheduler::Config config;
    config.participants = participants;
    config.pin = false;
    return config;
}

u64 SvMix(u64 h, u64 v)
{
    h ^= v;
    h *= 0x100000001B3ull;
    return h;
}

u32 SvBits(f32 v)
{
    u32 bits = 0;
    MemCopy(&bits, &v, sizeof(bits));
    return bits;
}

// Everything a service was asked, as ticket results in ticket order.
struct SvOutcome
{
    u64 hash = 0;
    u32 max_frame_expansions = 0;
    u64 frames = 0;
    u32 finished = 0;
};

SvOutcome SvRun(PathWorld& w, usize threads, u32 requests, u32 frame_budget)
{
    jobs::Scheduler scheduler(SvConfigFor(threads));
    PathServiceConfig config;
    config.max_active = 16;
    config.max_nodes = 2048;
    config.slice_nodes = 24;
    PathService service(&w.mesh, &scheduler, config);
    const Vector<PolyRef> all = w.AllPolys();
    Filter filter;
    u32 seed = 77;
    const auto next = [&seed]()
    {
        seed = seed * 1664525u + 1013904223u;
        return seed >> 8;
    };
    Vector<QueryTicket> tickets;
    for (u32 i = 0; i < requests; ++i)
    {
        const PolyRef a = all[next() % all.Size()];
        const PolyRef b = all[next() % all.Size()];
        QueryTicket t;
        REQUIRE(service.Request(a, b, w.Centre(a), w.Centre(b), filter, static_cast<i32>(next() % 3), &t) ==
                Status::Ok);
        tickets.Push(t);
    }
    SvOutcome out;
    u32 guard = 0;
    while (service.PendingCount() > 0 && guard++ < 100000)
    {
        service.Update(frame_budget);
        out.max_frame_expansions = service.LastFrameExpansions() > out.max_frame_expansions
                                       ? service.LastFrameExpansions()
                                       : out.max_frame_expansions;
    }
    out.frames = service.Frame();
    out.hash = 0xCBF29CE484222325ull;
    for (const QueryTicket t : tickets)
    {
        PathResult r;
        REQUIRE(service.Poll(t, &r) == Status::Ok);
        out.hash = SvMix(out.hash, static_cast<u64>(r.status));
        out.hash = SvMix(out.hash, r.frame);
        out.hash = SvMix(out.hash, SvBits(r.cost));
        out.hash = SvMix(out.hash, r.path.Size());
        for (const PolyRef p : r.path)
        {
            out.hash = SvMix(out.hash, p.value);
        }
        ++out.finished;
    }
    return out;
}

// How many expansions the search from a to b makes in all.
u32 SvExpansions(PathWorld& w, PolyRef a, PolyRef b, const Vec3& pa, const Vec3& pb)
{
    NavMeshQuery q(&w.mesh, 4096);
    Filter filter;
    REQUIRE(q.InitSliced(a, b, pa, pb, filter) == Status::Ok);
    u32 total = 0;
    for (Status s = Status::InProgress; s == Status::InProgress;)
    {
        u32 used = 0;
        s = q.UpdateSliced(1, &used);
        total += used;
    }
    return total;
}

}  // namespace

TEST_CASE("NavSliced: a search in slices equals the synchronous one", "[nav][service]")
{
    PathWorld w;
    PBuildMaze(&w, 7);
    w.Bake(24.0f);
    const Vector<PolyRef> all = w.AllPolys();
    NavMeshQuery whole(&w.mesh, 4096);
    NavMeshQuery sliced(&w.mesh, 4096);
    Filter filter;
    u32 seed = 5;
    const auto pick = [&seed, &all]()
    {
        seed = seed * 1664525u + 1013904223u;
        return all[(seed >> 8) % all.Size()];
    };
    for (const u32 budget : {2000u, 30u})
    {
        whole.SetBudget(budget);
        sliced.SetBudget(budget);
        u32 compared = 0;
        for (u32 i = 0; i < 150; ++i)
        {
            const PolyRef a = pick();
            const PolyRef b = pick();
            Vector<PolyRef> p1;
            Vector<PolyRef> p2;
            f32 c1 = 0.0f;
            f32 c2 = 0.0f;
            const Status s1 = whole.FindPath(a, b, w.Centre(a), w.Centre(b), filter, &p1, &c1);
            REQUIRE(sliced.InitSliced(a, b, w.Centre(a), w.Centre(b), filter) == Status::Ok);
            u32 total = 0;
            u32 slices = 0;
            Status s2 = Status::InProgress;
            while (s2 == Status::InProgress)
            {
                u32 used = 0;
                s2 = sliced.UpdateSliced(1 + (i % 7), &used);
                REQUIRE(used <= 1 + (i % 7));
                total += used;
                REQUIRE(++slices < 100000);
            }
            REQUIRE(sliced.FinalizeSliced(&p2, &c2) == s2);
            REQUIRE(s1 == s2);
            REQUIRE(p1.Size() == p2.Size());
            for (u32 k = 0; k < p1.Size(); ++k)
            {
                REQUIRE(p1[k] == p2[k]);
            }
            REQUIRE(c1 == c2);
            REQUIRE(total <= budget);
            ++compared;
        }
        CHECK(compared == 150);
    }
    // Nothing runs before InitSliced, and a finished search ends.
    NavMeshQuery idle(&w.mesh, 64);
    u32 used = 0;
    Vector<PolyRef> path;
    CHECK(idle.UpdateSliced(10, &used) == Status::InvalidParam);
    CHECK(idle.FinalizeSliced(&path, nullptr) == Status::InvalidParam);
}

TEST_CASE("NavSliced: a tile replaced under a search makes it stale", "[nav][service]")
{
    PathWorld w;
    w.Quad(0, 0, 24, 24, 1.0f);
    w.Bake(24.0f);
    NavMeshQuery query(&w.mesh, 4096);
    Filter filter;
    const PolyRef a = w.NearestRef(2.0f, 2.0f);
    const PolyRef b = w.NearestRef(22.0f, 2.0f);
    const u32 total = SvExpansions(w, a, b, Vec3(2, 1, 2), Vec3(22, 1, 2));
    REQUIRE(total > 3);
    REQUIRE(query.InitSliced(a, b, Vec3(2, 1, 2), Vec3(22, 1, 2), filter) == Status::Ok);
    u32 used = 0;
    REQUIRE(query.UpdateSliced(total - 1, &used) == Status::InProgress);
    w.ReplaceTile(w.grid.IndexOf(TileCoord{1, 0}));
    CHECK(query.UpdateSliced(total, &used) == Status::Stale);
    Vector<PolyRef> path;
    CHECK(query.FinalizeSliced(&path, nullptr) == Status::Stale);
    CHECK(path.Size() == 0);
}

TEST_CASE("NavService: 1000 requests finish identically at 1, 2, 4 and 16 threads, within the frame budget",
          "[nav][service]")
{
    PathWorld w;
    PBuildMaze(&w, 7);
    w.Bake(24.0f);
    const SvOutcome one = SvRun(w, 1, 1000, 300);
    CHECK(one.finished == 1000);
    CHECK(one.max_frame_expansions <= 300);
    CHECK(one.max_frame_expansions > 200);  // the budget is what limits the frame
    CHECK(one.frames > 10);
    for (const usize threads : {2u, 4u, 16u})
    {
        const SvOutcome other = SvRun(w, threads, 1000, 300);
        INFO("threads " << threads);
        CHECK(other.hash == one.hash);
        CHECK(other.frames == one.frames);
        CHECK(other.max_frame_expansions == one.max_frame_expansions);
    }
}

TEST_CASE("NavService: a finished request is the synchronous path", "[nav][service]")
{
    PathWorld w;
    PBuildMaze(&w, 7);
    w.Bake(24.0f);
    jobs::Scheduler scheduler(SvConfigFor(4));
    PathServiceConfig config;
    config.max_active = 8;
    config.max_nodes = 2048;
    config.slice_nodes = 9;
    PathService service(&w.mesh, &scheduler, config);
    NavMeshQuery reference(&w.mesh, 2048);  // the default budget of both is 2000 expansions
    const Vector<PolyRef> all = w.AllPolys();
    Filter filter;
    u32 seed = 123;
    Vector<QueryTicket> tickets;
    Vector<PolyRef> starts;
    Vector<PolyRef> ends;
    for (u32 i = 0; i < 120; ++i)
    {
        seed = seed * 1664525u + 1013904223u;
        const PolyRef a = all[(seed >> 8) % all.Size()];
        seed = seed * 1664525u + 1013904223u;
        const PolyRef b = all[(seed >> 8) % all.Size()];
        QueryTicket t;
        REQUIRE(service.Request(a, b, w.Centre(a), w.Centre(b), filter, 0, &t) == Status::Ok);
        tickets.Push(t);
        starts.Push(a);
        ends.Push(b);
    }
    PathResult early;
    CHECK(service.Poll(tickets[0], &early) == Status::InProgress);
    for (u32 guard = 0; service.PendingCount() > 0 && guard < 100000; ++guard)
    {
        service.Update(200);
    }
    for (u32 i = 0; i < tickets.Size(); ++i)
    {
        PathResult r;
        REQUIRE(service.Poll(tickets[i], &r) == Status::Ok);
        Vector<PolyRef> path;
        f32 cost = 0.0f;
        const Status s = reference.FindPath(starts[i], ends[i], w.Centre(starts[i]), w.Centre(ends[i]), filter, &path,
                                            &cost);
        REQUIRE(r.status == s);
        REQUIRE(r.path.Size() == path.Size());
        for (u32 k = 0; k < path.Size(); ++k)
        {
            REQUIRE(r.path[k] == path[k]);
        }
        REQUIRE(r.cost == cost);
        CHECK(service.Poll(tickets[i], &r) == Status::Stale);  // collected once
    }
    CHECK(service.HeldCount() == 0);
}

TEST_CASE("NavService: priorities and cancelling", "[nav][service]")
{
    PathWorld w;
    PBuildMaze(&w, 7);
    w.Bake(24.0f);
    jobs::Scheduler scheduler(SvConfigFor(2));
    PathServiceConfig config;
    config.max_active = 1;
    PathService service(&w.mesh, &scheduler, config);
    const PolyRef p = w.AllPolys()[0];
    Filter filter;
    QueryTicket low;
    QueryTicket high_a;
    QueryTicket high_b;
    REQUIRE(service.Request(p, p, w.Centre(p), w.Centre(p), filter, 0, &low) == Status::Ok);
    REQUIRE(service.Request(p, p, w.Centre(p), w.Centre(p), filter, 5, &high_a) == Status::Ok);
    REQUIRE(service.Request(p, p, w.Centre(p), w.Centre(p), filter, 5, &high_b) == Status::Ok);
    CHECK(low.id < high_a.id);
    for (u32 i = 0; i < 3; ++i)
    {
        service.Update(100);
    }
    PathResult rl;
    PathResult ra;
    PathResult rb;
    REQUIRE(service.Poll(low, &rl) == Status::Ok);
    REQUIRE(service.Poll(high_a, &ra) == Status::Ok);
    REQUIRE(service.Poll(high_b, &rb) == Status::Ok);
    CHECK(ra.frame == 1);
    CHECK(rb.frame == 2);
    CHECK(rl.frame == 3);
    CHECK(ra.status == Status::Ok);
    CHECK(ra.path.Size() == 1);

    // Cancel before it runs, while it runs, and after it finished.
    PathServiceConfig slow;
    slow.max_active = 1;
    slow.slice_nodes = 1;
    PathService svc(&w.mesh, &scheduler, slow);
    const Vector<PolyRef> all = w.AllPolys();
    PolyRef far = all[0];
    f32 best = 0.0f;
    for (const PolyRef r : all)
    {
        const f32 d = DistanceSquaredXZ(w.Centre(r), w.Centre(all[0]));
        if (w.mesh.Connected(r, all[0]) && d > best)
        {
            best = d;
            far = r;
        }
    }
    QueryTicket running;
    QueryTicket queued;
    QueryTicket quick;
    REQUIRE(svc.Request(all[0], far, w.Centre(all[0]), w.Centre(far), filter, 0, &running) == Status::Ok);
    REQUIRE(svc.Request(all[0], far, w.Centre(all[0]), w.Centre(far), filter, 0, &queued) == Status::Ok);
    REQUIRE(svc.Request(p, p, w.Centre(p), w.Centre(p), filter, 0, &quick) == Status::Ok);
    PathResult r;
    CHECK(svc.Cancel(queued) == Status::Ok);  // before it ran
    CHECK(svc.Poll(queued, &r) == Status::Stale);
    svc.Update(100);
    CHECK(svc.Poll(running, &r) == Status::InProgress);
    CHECK(svc.Cancel(running) == Status::Ok);  // while it runs: the slot is free again
    CHECK(svc.Poll(running, &r) == Status::Stale);
    for (u32 guard = 0; svc.PendingCount() > 0 && guard < 100; ++guard)
    {
        svc.Update(100);
    }
    CHECK(svc.Cancel(quick) == Status::Ok);  // after it finished: the result is dropped
    CHECK(svc.Poll(quick, &r) == Status::Stale);
    CHECK(svc.Cancel(quick) == Status::Stale);
    CHECK(svc.HeldCount() == 0);
}

TEST_CASE("NavService: a tile that changes under a search sends it back once", "[nav][service]")
{
    PathWorld w;
    w.Quad(0, 0, 24, 24, 1.0f);
    w.Bake(24.0f);
    jobs::Scheduler scheduler(SvConfigFor(2));
    Filter filter;
    const PolyRef a = w.NearestRef(2.0f, 2.0f);
    const PolyRef b = w.NearestRef(22.0f, 2.0f);
    const u32 total = SvExpansions(w, a, b, Vec3(2, 1, 2), Vec3(22, 1, 2));
    REQUIRE(total > 3);
    PathServiceConfig config;
    config.slice_nodes = total - 1;
    PathService service(&w.mesh, &scheduler, config);
    QueryTicket t;
    REQUIRE(service.Request(a, b, Vec3(2, 1, 2), Vec3(22, 1, 2), filter, 0, &t) == Status::Ok);
    service.Update(1000);  // all but the last expansion
    w.ReplaceTile(w.grid.IndexOf(TileCoord{1, 0}));
    PathResult r;
    for (u32 guard = 0; service.Poll(t, &r) == Status::InProgress && guard < 1000; ++guard)
    {
        service.Update(100);
    }
    CHECK(r.status == Status::Ok);
    CHECK(r.retries == 1);
    REQUIRE(r.path.Size() > 1);
    for (const PolyRef p : r.path)
    {
        CHECK(w.mesh.IsValidPolyRef(p));
    }
    CHECK(r.path[0] == a);
    CHECK(r.path[r.path.Size() - 1] == b);

    // A request whose end tile is replaced is stale on the retry.
    QueryTicket t2;
    const PolyRef c = w.NearestRef(22.0f, 2.0f);
    REQUIRE(service.Request(a, c, Vec3(2, 1, 2), Vec3(22, 1, 2), filter, 0, &t2) == Status::Ok);
    service.Update(1000);
    w.ReplaceTile(w.grid.IndexOf(TileCoord{2, 0}));
    PathResult r2;
    for (u32 guard = 0; service.Poll(t2, &r2) == Status::InProgress && guard < 1000; ++guard)
    {
        service.Update(100);
    }
    CHECK(r2.status == Status::Stale);
    CHECK(r2.path.Size() == 0);
}

TEST_CASE("NavService: bad requests", "[nav][service]")
{
    PathWorld w;
    w.Quad(0, 0, 16, 16, 1.0f);
    w.Bake(16.0f);
    jobs::Scheduler scheduler(SvConfigFor(2));
    PathService service(&w.mesh, &scheduler, PathServiceConfig());
    Filter filter;
    const PolyRef a = w.NearestRef(2.0f, 2.0f);
    QueryTicket t;
    CHECK(service.Request(a, a, Vec3(NAN, 1, 2), Vec3(2, 1, 2), filter, 0, &t) == Status::InvalidParam);
    CHECK(!t.IsValid());
    Filter bad;
    bad.agent_type = 99;
    CHECK(service.Request(a, a, Vec3(2, 1, 2), Vec3(2, 1, 2), bad, 0, &t) == Status::InvalidParam);
    // A reference that is not valid is reported in the result.
    REQUIRE(service.Request(PolyRef(), a, Vec3(2, 1, 2), Vec3(2, 1, 2), filter, 0, &t) == Status::Ok);
    service.Update(100);
    PathResult r;
    REQUIRE(service.Poll(t, &r) == Status::Ok);
    CHECK(r.status == Status::Stale);
    CHECK(r.path.Size() == 0);
    CHECK(service.Poll(QueryTicket(), &r) == Status::Stale);
    CHECK(service.Cancel(QueryTicket()) == Status::Stale);
}

TEST_CASE("NavService: what a short search leaves of the frame goes to the next one", "[nav][service]")
{
    PathWorld w;
    PBuildMaze(&w, 7);
    w.Bake(24.0f);
    const Vector<PolyRef> all = w.AllPolys();
    // A short search and a longer one, by their expansions.
    PolyRef a1;
    PolyRef a2;
    PolyRef b1;
    PolyRef b2;
    u32 na = 0;
    u32 nb = 0;
    u32 seed = 9;
    for (u32 i = 0; i < 400 && (na == 0 || nb == 0); ++i)
    {
        seed = seed * 1664525u + 1013904223u;
        const PolyRef p = all[(seed >> 8) % all.Size()];
        seed = seed * 1664525u + 1013904223u;
        const PolyRef q = all[(seed >> 8) % all.Size()];
        if (!w.mesh.Connected(p, q))
        {
            continue;
        }
        const u32 n = SvExpansions(w, p, q, w.Centre(p), w.Centre(q));
        if (n >= 2 && n <= 6 && na == 0)
        {
            na = n;
            a1 = p;
            a2 = q;
        }
        else if (n >= 14 && nb == 0)
        {
            nb = n;
            b1 = p;
            b2 = q;
        }
    }
    REQUIRE(na > 0);
    REQUIRE(nb > na);
    jobs::Scheduler scheduler(SvConfigFor(2));
    PathServiceConfig config;
    config.max_active = 4;
    config.slice_nodes = nb;
    PathService service(&w.mesh, &scheduler, config);
    Filter filter;
    QueryTicket ta;
    QueryTicket tb;
    REQUIRE(service.Request(a1, a2, w.Centre(a1), w.Centre(a2), filter, 1, &ta) == Status::Ok);
    REQUIRE(service.Request(b1, b2, w.Centre(b1), w.Centre(b2), filter, 0, &tb) == Status::Ok);
    service.Update(nb);  // the whole budget: the short search takes its few, the long one the rest
    CHECK(service.LastFrameExpansions() == nb);
    PathResult r;
    CHECK(service.Poll(ta, &r) == Status::Ok);
    CHECK(service.Poll(tb, &r) == Status::InProgress);
}

TEST_CASE("NavService: a ticket belongs to its service, and big settings are lowered", "[nav][service]")
{
    PathWorld w;
    w.Quad(0, 0, 16, 16, 1.0f);
    w.Bake(16.0f);
    jobs::Scheduler scheduler(SvConfigFor(2));
    PathServiceConfig big;
    big.max_active = 4096;
    big.max_nodes = kMaxPoolNodes;  // 4096 pools of a million nodes would not fit anywhere
    PathService one(&w.mesh, &scheduler, big);
    PathService two(&w.mesh, &scheduler, PathServiceConfig());
    const PolyRef a = w.NearestRef(2.0f, 2.0f);
    Filter filter;
    QueryTicket t1;
    QueryTicket t2;
    REQUIRE(one.Request(a, a, Vec3(2, 1, 2), Vec3(2, 1, 2), filter, 0, &t1) == Status::Ok);
    REQUIRE(two.Request(a, a, Vec3(2, 1, 2), Vec3(2, 1, 2), filter, 0, &t2) == Status::Ok);
    CHECK(t1.id == t2.id);
    CHECK(!(t1 == t2));
    CHECK(two.Cancel(t1) == Status::Stale);
    PathResult r;
    CHECK(two.Poll(t1, &r) == Status::Stale);
    one.Update(100);
    two.Update(100);
    CHECK(one.Poll(t1, &r) == Status::Ok);
    CHECK(two.Poll(t2, &r) == Status::Ok);
}
