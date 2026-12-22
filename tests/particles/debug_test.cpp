// Seeing what the particle system is doing: the debug lines, the figures of a frame, and what the minter says about a
// good and a damaged effect.
#include <catch2/catch_test_macros.hpp>

#include "asset/blob.h"
#include "asset/cpu_loaders.h"
#include "containers/vector.h"
#include "cstr/cstr.h"
#include "particle_info.h"
#include "particles/particle_blob.h"
#include "particles/particle_debug.h"
#include "particles/particles.h"

using namespace vse;
using namespace vse::particles;

namespace
{

u32 Colored(const Vector<spatial::DebugLine>& lines, u32 color)
{
    u32 n = 0;
    for (const spatial::DebugLine& line : lines)
    {
        n += line.color == color ? 1 : 0;
    }
    return n;
}

}  // namespace

TEST_CASE("Particle debug: the lines of a known emitter, by what is asked for", "[particles][debug]")
{
    ParticleWorld world(ParticleConfig(), nullptr);
    AnalyticCollision solids;
    REQUIRE(solids.AddPlane(Vec3(0.0f, 1.0f, 0.0f), 0.0f) == Status::Ok);
    world.SetCollision(&solids, nullptr);
    EmitterDesc d;
    d.capacity = 100;
    d.spawn.rate = 0.0f;
    d.spawn.bursts[0].count = 10;
    d.spawn.burst_count = 1;
    d.lifetime = {5.0f, 5.0f};
    d.shape.kind = ShapeKind::Box;
    ParticleHandle handle;
    REQUIRE(world.Create(d, EmitterOptions(), &handle) == Status::Ok);
    world.Update(33400000);  // two steps
    REQUIRE(world.LiveParticles() == 10);

    ParticleDebugOptions none;
    none.bounds = false;
    none.shapes = false;
    none.counts = false;
    none.planes = false;
    none.velocities = false;
    const auto draw = [&](const ParticleDebugOptions& options)
    {
        Vector<spatial::DebugLine> lines;
        const u32 added = DebugDraw(world, options, &lines);
        CHECK(added == lines.Size());
        return lines;
    };
    CHECK(draw(none).Empty());
    ParticleDebugOptions one = none;
    one.bounds = true;
    CHECK(Colored(draw(one), kDebugCpuColor) == 12);
    one = none;
    one.shapes = true;
    CHECK(Colored(draw(one), kDebugCpuColor) == 12);
    {
        EmitterDesc quarter;
        quarter.shape.kind = ShapeKind::Disc;
        quarter.shape.arc = 1.5707963f;
        quarter.spawn.rate = 0.0f;
        ParticleHandle disc;
        REQUIRE(world.Create(quarter, EmitterOptions(), &disc) == Status::Ok);
        CHECK(draw(one).Size() == 12 + 16 + 2);  // the box, then the arc and its two radii
        REQUIRE(world.Destroy(disc) == Status::Ok);
    }
    one = none;
    one.counts = true;
    const Vector<spatial::DebugLine> bar = draw(one);
    REQUIRE(bar.Size() == 2);
    CHECK(Colored(bar, kDebugCapacityColor) == 1);
    CHECK(bar[1].b.y - bar[1].a.y == static_cast<f64>(0.1f));  // 10 of 100
    one = none;
    one.planes = true;
    CHECK(Colored(draw(one), kDebugPlaneColor) == 5);
    one = none;
    one.velocities = true;
    CHECK(Colored(draw(one), kDebugMotionColor) == 10);
    one.velocity_samples = 3;
    CHECK(Colored(draw(one), kDebugMotionColor) <= 3);
    one = ParticleDebugOptions();
    one.max_lines = 7;
    CHECK(draw(one).Size() == 7);
}

TEST_CASE("Particle debug: the figures of a frame and their text", "[particles][debug]")
{
    ParticleWorld world(ParticleConfig(), nullptr);
    EmitterDesc d;
    d.capacity = 4;
    d.spawn.rate = 0.0f;
    d.spawn.bursts[0].count = 10;
    d.spawn.burst_count = 1;
    ParticleHandle handle;
    REQUIRE(world.Create(d, EmitterOptions(), &handle) == Status::Ok);
    const WorldStats before = world.Stats();
    world.Update(33400000);  // two steps
    ParticleRenderNumbers render;
    render.draws = 3;
    render.bytes_uploaded = 4096;
    const ParticleStats stats = GatherStats(world, before, render);
    CHECK(stats.emitters == 1);
    CHECK(stats.cpu_emitters == 1);
    CHECK(stats.live == 4);
    CHECK(stats.spawned == 4);
    CHECK(stats.dropped == 6);
    CHECK(GatherStats(world, world.Stats(), render).spawned == 0);
    char text[512];
    const usize length = StatsText(stats, text, sizeof(text));
    CHECK(length == CStrLength(text));
    CHECK(CStrFind(text, "4 live, 4 spawned, 6 dropped") != nullptr);
    CHECK(CStrFind(text, "1 (0 GPU, 1 CPU)") != nullptr);
    CHECK(CStrFind(text, "3 draws") != nullptr);
    char small[8];
    CHECK(StatsText(stats, small, sizeof(small)) == length);
    CHECK(CStrLength(small) == 7);

    // An emitter destroyed between two samples takes none of the totals with it.
    const WorldStats sampled = world.Stats();
    REQUIRE(world.Destroy(handle) == Status::Ok);
    CHECK(world.Stats().spawned == sampled.spawned);
    CHECK(GatherStats(world, sampled, render).spawned == 0);
    CHECK(GatherStats(world, sampled, render).dropped == 0);
}

TEST_CASE("Particle tools: the worst case, a damaged blob and a named texture", "[particles][debug]")
{
    EmitterEntry e;
    e.name[0] = 'a';
    e.desc.capacity = 1000;
    e.desc.spawn.rate = 10.0f;
    e.desc.lifetime = {1.0f, 2.0f};
    CHECK(asset_mint::WorstCaseLive(e) == 21);
    e.desc.spawn.looping = false;
    e.desc.spawn.duration = 0.1f;
    CHECK(asset_mint::WorstCaseLive(e) == 2);
    e.desc.spawn.looping = true;
    e.desc.spawn.duration = 5.0f;
    e.desc.spawn.rate = 0.0f;
    CHECK(asset_mint::WorstCaseLive(e) == 1000);  // a child
    e.desc.spawn.burst_count = 1;
    e.desc.spawn.bursts[0].count = 50;
    e.desc.spawn.duration = 1.0f;
    CHECK(asset_mint::WorstCaseLive(e) == 150);  // three loops' bursts live at once
    e.desc.spawn.rate = 100000.0f;
    CHECK(asset_mint::WorstCaseLive(e) == 1000);

    asset::TypeRegistry types;
    Vector<byte> blob;
    REQUIRE(WriteBlob(types, asset::ResourceId::FromValue(7), Span<const EmitterEntry>(&e, 1), &blob) == Status::Ok);
    const Span<const Vector<byte>> nothing;
    CHECK(asset_mint::ParticlesInfo(blob) == 0);
    CHECK(asset_mint::ParticlesVerify(blob, nothing) == 0);
    const auto copy = [](const Vector<byte>& from)
    {
        Vector<byte> to;
        for (const byte b : from)
        {
            to.Push(b);
        }
        return to;
    };
    Vector<byte> damaged = copy(blob);
    damaged[damaged.Size() - 1] ^= byte{1};
    CHECK(asset_mint::ParticlesVerify(damaged, nothing) == 1);

    e.texture = asset::ResourceId::FromValue(99);
    REQUIRE(WriteBlob(types, asset::ResourceId::FromValue(7), Span<const EmitterEntry>(&e, 1), &blob) == Status::Ok);
    CHECK(asset_mint::ParticlesVerify(blob, nothing) == 0);  // unchecked
    Vector<Vector<byte>> assets;
    assets.Push(copy(blob));  // not the texture
    CHECK(asset_mint::ParticlesVerify(blob, Span<const Vector<byte>>(assets.Data(), assets.Size())) == 1);
}
