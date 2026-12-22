#include "nav_demo_world.h"

#include "ecs/transform.h"
#include "lang/scalar.h"
#include "log/assert.h"
#include "navigation/nav_bake.h"
#include "navigation/nav_geometry.h"
#include "os/os.h"

namespace vse::nav_demo
{

using namespace vse::nav;

namespace
{

constexpr f32 kStep = 1.0f / 30.0f;
constexpr u32 kDoorShutFrame = 300;
constexpr u32 kDoorOpenFrame = 700;
constexpr u32 kCrateFrame = 450;

// The triangles of a level, added by the helpers below.
struct Builder
{
    TriangleSet* set;
    u32 next = 0;

    void Tri(const Vec3& a, const Vec3& b, const Vec3& c)
    {
        ENGINE_VERIFY(set->Add(a, b, c, kAreaGround, 0, next++) == Status::Ok, "the level's triangle was refused");
    }
    void Quad(f32 x0, f32 z0, f32 x1, f32 z1, f32 y)
    {
        Tri(Vec3(x0, y, z0), Vec3(x0, y, z1), Vec3(x1, y, z1));
        Tri(Vec3(x0, y, z0), Vec3(x1, y, z1), Vec3(x1, y, z0));
    }
    // A box from y0 to y1: its top is a floor, its sides stand.
    void Box(f32 x0, f32 z0, f32 x1, f32 z1, f32 y0, f32 y1)
    {
        const Vec3 a(x0, y0, z0), b(x1, y0, z0), c(x1, y0, z1), d(x0, y0, z1);
        const Vec3 e(x0, y1, z0), f(x1, y1, z0), g(x1, y1, z1), h(x0, y1, z1);
        const Vec3 q[5][4] = {{e, h, g, f}, {a, d, h, e}, {b, f, g, c}, {a, e, f, b}, {d, c, g, h}};
        for (const auto& quad : q)
        {
            Tri(quad[0], quad[1], quad[2]);
            Tri(quad[0], quad[2], quad[3]);
        }
    }
    // A slope rising along x from y0 at x0 to y1 at x1.
    void Ramp(f32 x0, f32 z0, f32 x1, f32 z1, f32 y0, f32 y1)
    {
        Tri(Vec3(x0, y0, z0), Vec3(x0, y0, z1), Vec3(x1, y1, z1));
        Tri(Vec3(x0, y0, z0), Vec3(x1, y1, z1), Vec3(x1, y1, z0));
    }
};

// Sine and cosine from `+ - * /` only (a Taylor series after reducing the angle), so the ring's places, and with them
// the demo's hash, are the same on every machine; libm's last bits are not.
void SinCos(f32 angle, f32* s, f32* c)
{
    const f64 pi2 = 6.283185307179586;
    f64 a = static_cast<f64>(angle);
    while (a > 3.141592653589793)
    {
        a -= pi2;
    }
    while (a < -3.141592653589793)
    {
        a += pi2;
    }
    f64 term = 1.0;
    f64 cos_sum = 1.0;
    for (u32 k = 1; k <= 12; ++k)
    {
        term = -term * a * a / (static_cast<f64>(2 * k - 1) * static_cast<f64>(2 * k));
        cos_sum += term;
    }
    term = a;
    f64 sin_sum = a;
    for (u32 k = 1; k <= 12; ++k)
    {
        term = -term * a * a / (static_cast<f64>(2 * k) * static_cast<f64>(2 * k + 1));
        sin_sum += term;
    }
    *s = static_cast<f32>(sin_sum);
    *c = static_cast<f32>(cos_sum);
}

void BuildLevel(TriangleSet* set)
{
    Builder b{set};
    // The ground (y 1), with a gap of 3.5 m across the east side that only the jump link crosses.
    b.Quad(0, 0, 80, 20, 1.0f);
    b.Quad(0, 20, 60, 23.5f, 1.0f);
    b.Quad(76, 20, 80, 23.5f, 1.0f);
    b.Quad(0, 23.5f, 80, 80, 1.0f);
    // A ramp at 43 degrees to a platform.
    b.Ramp(4, 4, 6.05f, 10, 1.0f, 2.9f);
    b.Quad(6.05f, 4, 14, 10, 2.9f);
    // Stairs: eight steps of 0.25 m, to a platform.
    for (u32 i = 0; i < 8; ++i)
    {
        const f32 x = 20.0f + 0.5f * static_cast<f32>(i);
        b.Box(x, 4, x + 0.5f, 10, 1.0f, 1.25f + 0.25f * static_cast<f32>(i));
    }
    b.Box(24, 4, 28, 10, 1.0f, 3.0f);
    // A bridge: a deck over open ground (two layers), reached by stairs.
    for (u32 i = 0; i < 8; ++i)
    {
        const f32 x = 40.0f + 0.5f * static_cast<f32>(i);
        b.Box(x, 10, x + 0.5f, 14, 1.0f, 1.25f + 0.25f * static_cast<f32>(i));
    }
    b.Quad(44, 6, 60, 18, 3.0f);
    // A wall with a door gap (the door is an obstacle).
    b.Box(34, 20, 35, 28, 1.0f, 3.0f);
    b.Box(34, 32, 35, 40, 1.0f, 3.0f);
}

jobs::Scheduler::Config SchedulerOf(usize threads)
{
    jobs::Scheduler::Config config;
    config.participants = threads;
    config.pin = false;
    return config;
}

}  // namespace

DemoWorld::DemoWorld(usize threads, u32 ring_agents)
    : own_(MakeUnique<jobs::Scheduler>(SchedulerOf(threads))), scheduler_(*own_)
{
    Build(ring_agents);
}

DemoWorld::DemoWorld(jobs::Scheduler& scheduler, u32 ring_agents) : scheduler_(scheduler)
{
    Build(ring_agents);
}

void DemoWorld::Build(u32 ring_agents)
{
    agent_.radius = 0.25f;
    agent_.height = 1.0f;
    agent_.max_climb = 0.4f;
    agent_.max_slope_degrees = 45.0f;
    agent_.max_drop = 0.4f;
    BuildLevel(&set_);
    AreaVolume water;
    ENGINE_VERIFY(MakeBoxVolume(Aabb::FromMinMax(Vec3(4, 0, 24), Vec3(16, 5, 36)), kAreaWater, &water) == Status::Ok,
                  "the water volume was refused");
    volumes_.Push(water);

    const u64 start = os::MonotonicTimeNanos();
    TileGridDesc d;
    d.cell_size = 0.25f;
    d.cell_height = 0.1f;
    d.tile_cells = 32;
    d.border_cells = 4;
    ENGINE_VERIFY(TileGrid::Create(Aabb::FromMinMax(Vec3(0, 0, 0), Vec3(kLevelSide, 6, kLevelSide)), d, &grid_) ==
                      Status::Ok,
                  "the grid was refused");
    ENGINE_VERIFY(BinTriangles(grid_, set_, nullptr, &bins_) == Status::Ok, "the binning failed");
    ENGINE_VERIFY(mesh_.Init(grid_, Span<const AgentType>(&agent_, 1)) == Status::Ok, "the mesh did not start");
    mesh_.BeginBatch();
    for (u32 i = 0; i < grid_.TileCount(); ++i)
    {
        TileMesh m;
        ENGINE_VERIFY(BakeTileMesh(grid_, grid_.CoordOf(i), set_, bins_.Triangles(i), agent_,
                                   Span<const AreaVolume>(volumes_.Data(), volumes_.Size()), BakeOptions(),
                                   &m) == Status::Ok,
                      "a tile did not bake");
        ENGINE_VERIFY(mesh_.AddTile(0, m, nullptr) == Status::Ok, "a tile was refused");
    }
    mesh_.EndBatch();
    bake_seconds_ = static_cast<f64>(os::MonotonicTimeNanos() - start) * 1e-9;

    TileCacheConfig cc;
    cc.rebuilds_per_frame = 64;
    cache_ = MakeUnique<TileCache>(&mesh_, &grid_, &set_, &bins_, agent_,
                                   Span<const AreaVolume>(volumes_.Data(), volumes_.Size()), cc, &scheduler_);
    NavSystemConfig sc;
    sc.fixed_step = kStep;
    sc.crowd.max_agents = 1100;
    sc.crowd.path.max_nodes = 8192;
    sc.crowd.path.search_budget = 20000;
    sc.spatial = false;
    system_ = MakeUnique<NavSystem>(&mesh_, &scheduler_, sc);
    system_->SetTileCache(cache_.Get());

    // The jump link across the gap, as an entity.
    {
        ecs::LocalTransform t;
        t.position = Vec3d(68.0, 1.0, 19.5);
        NavLinkPoints link;
        link.start = Vec3(68.0f, 1.0f, 19.7f);
        link.end = Vec3(68.0f, 1.0f, 23.8f);
        link.radius = 0.5f;
        link.two_way = true;
        world_.Create(t, link);
    }
    // The crate: an obstacle that moves once.
    {
        ecs::LocalTransform t;
        t.position = Vec3d(24.0, 1.0, 14.0);
        NavObstacle o;
        o.radius = 1.0f;
        crate_ = world_.Create(t, o);
    }
    AddRing(ring_agents);
    ring_count_ = static_cast<u32>(agents_.Size());
    AddWalkers();
}

void DemoWorld::AddRing(u32 count)
{
    // Two rings around the plaza (56, 56): each agent walks 110 degrees round, the rings in opposite directions.
    const Vec3d centre(56.0, 1.0, 56.0);
    for (u32 i = 0; i < count; ++i)
    {
        const bool outer = (i & 1u) != 0;
        const u32 k = i / 2;
        const u32 per = (count + 1) / 2;
        const f32 angle = 6.2831853f * static_cast<f32>(k) / static_cast<f32>(per > 0 ? per : 1);
        const f32 r = outer ? 13.0f : 9.0f;
        ecs::LocalTransform t;
        f32 sa, ca, sg, cg;
        const f32 turn = outer ? 1.9f : -1.9f;  // radians: the two rings go round the plaza in opposite ways
        SinCos(angle, &sa, &ca);
        SinCos(angle + turn, &sg, &cg);
        t.position = Vec3d(centre.x + static_cast<f64>(r * ca), 1.0, centre.z + static_cast<f64>(r * sa));
        NavAgent a;
        a.radius = 0.25f;
        a.settle_radius = 1.0f;
        a.settle_time = 0.5f;
        NavGoal g;
        g.point = Vec3(static_cast<f32>(centre.x) + r * cg, 1.0f, static_cast<f32>(centre.z) + r * sg);
        agents_.Push(world_.Create(t, a, g));
    }
}

void DemoWorld::AddWalkers()
{
    // Walkers that cross the door's gap, climb the stairs, and use the jump link.
    struct Route
    {
        f32 x, z, gx, gz;
    };
    const Route routes[] = {{30, 30, 40, 30}, {30, 36, 40, 34}, {29, 29, 41, 31}, {10, 6, 26, 7},
                            {22, 8, 8, 8},    {42, 12, 52, 12}, {68, 10, 68, 30}, {66, 10, 70, 32}};
    for (const Route& r : routes)
    {
        ecs::LocalTransform t;
        t.position = Vec3d(static_cast<f64>(r.x), 1.0, static_cast<f64>(r.z));
        NavAgent a;
        a.radius = 0.25f;
        a.settle_radius = 1.0f;
        a.settle_time = 0.5f;
        NavGoal g;
        g.point = Vec3(r.gx, 1.0f, r.gz);
        walkers_.Push(world_.Create(t, a, g));
        walker_start_.Push(Vec3(r.x, 1.0f, r.z));
        walker_goal_.Push(g.point);
        agents_.Push(walkers_[walkers_.Size() - 1]);
    }
}

void DemoWorld::Step()
{
    if (frame_ == kDoorShutFrame && !door_shut_)
    {
        ecs::LocalTransform t;
        t.position = Vec3d(static_cast<f64>(DoorPlace().x), 1.0, static_cast<f64>(DoorPlace().z));
        NavObstacle o;
        o.radius = 2.5f;
        door_ = world_.Create(t, o);
        door_shut_ = true;
    }
    if (frame_ == kDoorOpenFrame && door_shut_)
    {
        world_.Destroy(door_);
        door_shut_ = false;
    }
    if (frame_ == kCrateFrame)
    {
        world_.Get<ecs::LocalTransform>(crate_)->position = Vec3d(26.0, 1.0, 12.0);
    }
    if (frame_ % 400 == 399)
    {
        // The walkers turn round: each swaps its goal with the place it started from, and back.
        walkers_home_ = !walkers_home_;
        for (u32 i = 0; i < walkers_.Size(); ++i)
        {
            NavGoal* g = world_.Get<NavGoal>(walkers_[i]);
            if (g != nullptr)
            {
                g->point = walkers_home_ ? walker_start_[i] : walker_goal_[i];
            }
        }
    }
    system_->Update(world_, kStep);
    ++frame_;
}

void DemoWorld::Agents(Vector<DemoAgent>* out) const
{
    out->Clear();
    for (u32 i = 0; i < agents_.Size(); ++i)
    {
        const u32 id = system_->AgentOf(agents_[i]);
        DemoAgent agent;
        if (id != 0 && system_->GetCrowd().Get(id, &agent.view) == Status::Ok)
        {
            agent.walker = i >= ring_count_;
            out->Push(agent);
        }
    }
}

Vec3 DemoWorld::CratePlace() const
{
    const ecs::LocalTransform* t = world_.Peek<ecs::LocalTransform>(crate_);
    return t != nullptr
               ? Vec3(static_cast<f32>(t->position.x), static_cast<f32>(t->position.y), static_cast<f32>(t->position.z))
               : Vec3(0.0f, 0.0f, 0.0f);
}

u64 DemoWorld::Hash() const
{
    u64 h = system_->StateHash();
    h ^= static_cast<u64>(mesh_.Revision()) * 0x9E3779B97F4A7C15ull;
    return h;
}

u32 DemoWorld::CountState(CrowdState state)
{
    u32 n = 0;
    for (u32 i = 0; i < agents_.Size(); ++i)
    {
        const NavAgentState* s = world_.Get<NavAgentState>(agents_[i]);
        n += (s != nullptr && s->state == state) ? 1 : 0;
    }
    return n;
}

}  // namespace vse::nav_demo
