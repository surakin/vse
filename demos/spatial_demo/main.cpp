// spatial_demo: Phase 18 Day 248. 50,000 entities (static city blocks and moving agents) in an ECS world with the
// spatial sync, printing what the spatial module answers each frame: the entities a camera culls, the contacts of the
// physics set, the entity under a ray, the neighbors within a radius, and optionally the statistics and the size of the
// debug drawing. Headless: it draws nothing (the lines are counted, a program with a line pass would draw them).
//
//   spatial_demo [--entities N]  entity count (default 50000; a fifth are static blocks)
//                [--frames N]    frames to run (default 120)
//                [--stats]       print the statistics of the render set every 30 frames
//                [--debug-draw]  also produce the debug lines of the render set and print their count
//                [--serial]      compute the world boxes on one thread
#include "app/application.h"
#include "containers/vector.h"
#include "cstr/format.h"
#include "log/output.h"
#include "cstr/cstr.h"
#include "cstr/number.h"
#include "ecs/schedule.h"
#include "ecs/transform.h"
#include "ecs/world.h"
#include "lang/scalar.h"
#include "math/geometry.h"
#include "os/console.h"
#include "os/os.h"
#include "spatial/components.h"
#include "spatial/entity_query.h"
#include "spatial/query.h"
#include "spatial/spatial_debug.h"
#include "spatial/spatial_sync.h"
#include "spatial/spatial_world.h"

using namespace vse;
using namespace vse::spatial;

namespace
{

struct Rng
{
    u64 state = 0x9E3779B97F4A7C15ull;
    u32 Next()
    {
        state = state * 6364136223846793005ull + 1442695040888963407ull;
        return static_cast<u32>(state >> 33);
    }
    f32 Range(f32 lo, f32 hi)
    {
        return lo + (hi - lo) * (static_cast<f32>(Next() & 0xFFFFFF) / static_cast<f32>(1u << 24));
    }
};

Aabb BoxOf(const Vec3& c, const Vec3& h)
{
    return Aabb::FromMinMax(c - h, c + h);
}

const os::CommandLineOption kCliOptions[] = {
    {"entities", true}, {"stats", false}, {"debug-draw", false}, {"serial", false}};

app::ApplicationDesc Desc()
{
    app::ApplicationDesc desc;
    desc.name = "spatial_demo";
    desc.usage = "usage: PROGRAM [--entities N] [--frames N] [--stats] [--debug-draw] [--serial]\n";
    desc.options = Span<const os::CommandLineOption>(kCliOptions, 4);
    desc.window = false;
    desc.headless_option = false;
    return desc;
}

// A frame of the old program is a tick of this one.
class SpatialDemo final : public app::Application
{
public:
    SpatialDemo() : app::Application(Desc()) {}

protected:
    bool OnCommandLine(const os::CommandLine<HeapAllocator>& line) override;
    bool OnStart() override;
    void OnTick(const loop::TickInfo& tick, const app::Input& input) override;
    void OnShutdown() override;

private:
    u32 entities_ = 50000;
    bool stats_ = false;
    bool debug_draw_ = false;
    bool serial_ = false;
    Rng rng_;
    f32 half_ = 0.0f;
    ecs::World world_;
    ecs::Schedule schedule_;
    Vector<ecs::Entity> agents_;
    Frustumd view_;
    Vector<ecs::Entity> neighbors_;
    Vector<DebugLine> lines_;
    u64 total_contacts_ = 0;
    u64 picks_ = 0;
};

bool SpatialDemo::OnCommandLine(const os::CommandLine<HeapAllocator>& line)
{
    if (line.ArgCount() != 0)
    {
        out::PrintError("usage: spatial_demo [--entities N] [--frames N] [--stats] [--debug-draw] [--serial]\n");
        return false;
    }
    StringView value;
    if (line.TryGetOption("entities", value))
    {
        char text[32];
        FormatTo(text, sizeof(text), "%.*s", static_cast<int>(value.Length()), value.Data());
        entities_ = static_cast<u32>(CStrToLong(text));
    }
    stats_ = line.HasFlag("stats");
    debug_draw_ = line.HasFlag("debug-draw");
    serial_ = line.HasFlag("serial");
    if (entities_ == 0 || entities_ > 5000000)
    {
        entities_ = 50000;  // a negative or absurd count wrapped to a huge u32
    }
    if (Frames() == 0 || Frames() > 100000000)
    {
        SetFrames(120);
    }
    return true;
}

bool SpatialDemo::OnStart()
{
    world_.SetResource(ecs::TransformReport{});
    world_.SetResource(SpatialWorld());
    world_.Resource<SpatialWorld>().SetParallel(!serial_);
    schedule_.Add(ecs::MakeTransformSystem("transforms"));
    schedule_.Add(MakeSpatialSyncSystem("spatial_sync").InStage(ecs::kPostUpdate));
    schedule_.SetScheduler(&Jobs());
    if (!schedule_.Build().ok)
    {
        out::PrintError("spatial_demo: the schedule did not build\n");
        return false;
    }

    // A city whose density is fixed: about one entity per 40 square units.
    half_ = Sqrt(static_cast<f32>(entities_) * 40.0f) * 0.5f;
    for (u32 i = 0; i < entities_; ++i)
    {
        const bool block = i % 5 == 0;
        ecs::LocalTransform local;
        local.position = Vec3(rng_.Range(-half_, half_), block ? 4.0f : 0.5f, rng_.Range(-half_, half_));
        SpatialBounds bounds;
        bounds.local = block ? BoxOf(Vec3(0, 0, 0), Vec3(3, 4, 3)) : BoxOf(Vec3(0, 0, 0), Vec3(0.4f, 0.5f, 0.4f));
        SpatialMembership membership;
        membership.sets = 3;  // render and physics
        const ecs::Entity e = world_.Create(local, ecs::WorldTransform{}, bounds, membership);
        if (block)
        {
            world_.Add<SpatialStatic>(e, SpatialStatic{});
        }
        else
        {
            agents_.Push(e);
        }
    }
    out::Print("spatial_demo: %u entities (%u moving agents), a city of %.0f x %.0f units\n", entities_,
               static_cast<u32>(agents_.Size()), static_cast<double>(half_ * 2), static_cast<double>(half_ * 2));

    // The camera: a pyramid at the edge of the city looking across it, seeing about a tenth of it.
    {
        const Vec3d apex(0, 3.0f, half_);
        const f32 reach = half_ * 0.7f;
        const f32 w = 0.45f;
        const f32 inv = 1.0f / Sqrt(1.0f + w * w);
        view_.planes[0] = Planed::FromPointNormal(apex, Vec3d(inv, 0, -w * inv));
        view_.planes[1] = Planed::FromPointNormal(apex, Vec3d(-inv, 0, -w * inv));
        view_.planes[2] = Planed::FromPointNormal(apex - Vec3d(0, 50, 0), Vec3d(0, 1, 0));
        view_.planes[3] = Planed::FromPointNormal(apex + Vec3d(0, 50, 0), Vec3d(0, -1, 0));
        view_.planes[4] = Planed::FromPointNormal(apex + Vec3d(0, 0, -0.1f), Vec3d(0, 0, -1));
        view_.planes[5] = Planed::FromPointNormal(apex + Vec3d(0, 0, -reach), Vec3d(0, 0, 1));
    }
    return true;
}

void SpatialDemo::OnTick(const loop::TickInfo& tick, const app::Input&)
{
    const u32 frame = static_cast<u32>(tick.index);
    for (usize i = 0; i < agents_.Size(); ++i)
    {
        ecs::LocalTransform* l = world_.Get<ecs::LocalTransform>(agents_[i]);
        l->position = l->position + Vec3(rng_.Range(-0.1f, 0.1f), 0, rng_.Range(-0.1f, 0.1f));
    }
    schedule_.Run(world_, 0.016f);
    SpatialWorld& spatial = world_.Resource<SpatialWorld>();
    const SpatialSet& render = *spatial.Set(kRenderSet);

    u32 visible = 0;
    Overlap(render, view_, QueryFilter(),
            [&](const Item&)
            {
                ++visible;
                return true;
            });

    u32 contacts = 0;
    ForEachPair(*spatial.Set(kPhysicsSet), 0xFFFFFFFFu, 0xFFFFFFFFu, QueryFilter(),
                [&](const Item&, const Item&)
                {
                    ++contacts;
                    return true;
                });
    total_contacts_ += contacts;

    // A "mouse ray" that sweeps across the city; the entity under it and its neighbors within a radius.
    const f32 sweep = -half_ + (2.0f * half_) * (static_cast<f32>(frame % 60) / 60.0f);
    const Rayd ray = Rayd::Make(Vec3d(sweep, 3.0f, half_), Vec3d(0, 0, -1));
    EntityHit hit;
    u32 near_count = 0;
    const bool picked = RaycastEntity(spatial, kRenderSet, ray, half_ * 2.0f, QueryFilter(), &hit);
    if (picked)
    {
        ++picks_;
        near_count = static_cast<u32>(OverlapEntities(
            spatial, kRenderSet, Aabbd::FromMinMax(hit.point - Vec3d(5, 5, 5), hit.point + Vec3d(5, 5, 5)),
            QueryFilter(), &neighbors_));
    }

    if (frame % 30 == 0)
    {
        out::Print("frame %3u  visible %6u  contacts %6u  pick %s  neighbors %u\n", frame, visible, contacts,
                   picked ? "hit " : "none", near_count);
        if (stats_)
        {
            const SpatialStats s = DescribeSet(render);
            out::Print(
                "          render set: %u static + %u dynamic items, static tree %u nodes depth %u, dynamic tree %u nodes height %u, sah %.2f (built %.2f), moves %llu (%llu reinserted)\n",
                s.set.static_items, s.set.dynamic_items, s.static_nodes, s.static_depth, s.dynamic_nodes,
                s.dynamic_height, static_cast<double>(s.dynamic_sah_cost),
                static_cast<double>(s.dynamic_built_sah_cost), static_cast<unsigned long long>(s.moves),
                static_cast<unsigned long long>(s.reinserts));
        }
        if (debug_draw_)
        {
            DebugOptions options;
            options.has_query = true;
            options.query = BoxOf(Vec3(sweep, 3, 0), Vec3(1, 1, 1));
            out::Print("          debug lines: %u\n", static_cast<u32>(DebugLines(render, options, &lines_)));
        }
    }
}

void SpatialDemo::OnShutdown()
{
    const SpatialWorldStats& ws = world_.Resource<SpatialWorld>().Stats();
    out::Print("spatial_demo: %u frames, %llu items moved (%llu reinserted), %llu contacts in all, %llu picks\n",
               static_cast<u32>(Frames()), static_cast<unsigned long long>(ws.items_moved),
               static_cast<unsigned long long>(ws.items_reinserted), static_cast<unsigned long long>(total_contacts_),
               static_cast<unsigned long long>(picks_));
    out::Print("spatial_demo: ok\n");
}

}  // namespace

int main(int argc, char** argv)
{
    SpatialDemo demo;
    return demo.Main(argc, argv);
}
