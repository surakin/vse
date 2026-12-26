// The tiles of the shadow atlas: the quadtree never overlaps or loses a square, a light keeps its tile across small
// changes of size, and a full atlas makes lights smaller and then leaves them out in one order.
#include <catch2/catch_test_macros.hpp>

#include "containers/vector.h"
#include "renderer/shadow_atlas.h"
#include "renderer/shadows.h"

using namespace vse;
using namespace vse::renderer;

namespace shadow_atlas_test
{

struct Rng
{
    u64 s = 99;
    u32 Next(u32 below)
    {
        s = s * 6364136223846793005ull + 1442695040888963407ull;
        return static_cast<u32>(s >> 33) % below;
    }
};

bool Overlap(const rhi::ScissorRect& a, const rhi::ScissorRect& b)
{
    return a.x < b.x + static_cast<i32>(b.width) && b.x < a.x + static_cast<i32>(a.width) &&
           a.y < b.y + static_cast<i32>(b.height) && b.y < a.y + static_cast<i32>(a.height);
}

bool Inside(const rhi::ScissorRect& r, u32 size)
{
    return r.x >= 0 && r.y >= 0 && static_cast<u32>(r.x) + r.width <= size && static_cast<u32>(r.y) + r.height <= size;
}

void CheckTiles(const Vector<AtlasGrant>& grants, u32 atlas)
{
    Vector<rhi::ScissorRect> all;
    for (const AtlasGrant& grant : grants)
    {
        for (u32 i = 0; i < grant.tiles; ++i)
        {
            CHECK(grant.rects[i].width == grant.size);
            CHECK(Inside(grant.rects[i], atlas));
            for (const rhi::ScissorRect& other : all)
            {
                CHECK_FALSE(Overlap(grant.rects[i], other));
            }
            all.Push(grant.rects[i]);
        }
    }
}

bool SameRect(const rhi::ScissorRect& a, const rhi::ScissorRect& b)
{
    return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
}

const AtlasGrant* Find(const Vector<AtlasGrant>& grants, u32 light)
{
    for (const AtlasGrant& grant : grants)
    {
        if (grant.light == light)
        {
            return &grant;
        }
    }
    return nullptr;
}

AtlasPlanStats Plan(ShadowAtlasPlan& plan, const Vector<AtlasRequest>& requests, Vector<AtlasGrant>* out)
{
    return plan.Plan(vse::Span<const AtlasRequest>(requests.Data(), requests.Size()), out);
}

TEST_CASE("shadow atlas: random allocations never overlap and freeing all leaves the whole free", "[renderer][shadows]")
{
    ShadowAtlasTiles tiles;
    tiles.Reset(2048, 128);
    Vector<rhi::ScissorRect> held;
    Rng rng;
    u32 refused = 0;
    for (u32 step = 0; step < 3000; ++step)
    {
        if (held.Size() > 0 && rng.Next(5) < 2)
        {
            const u32 at = rng.Next(static_cast<u32>(held.Size()));
            tiles.Free(held[at]);
            held[at] = held[held.Size() - 1];
            held.Pop();
            continue;
        }
        rhi::ScissorRect r;
        if (!tiles.Allocate(128u << rng.Next(4), &r))
        {
            ++refused;
            continue;
        }
        CHECK(Inside(r, 2048));
        for (const rhi::ScissorRect& other : held)
        {
            REQUIRE_FALSE(Overlap(r, other));
        }
        held.Push(r);
    }
    CHECK(refused > 100);  // it was full often
    u64 area = 0;
    for (const rhi::ScissorRect& r : held)
    {
        area += static_cast<u64>(r.width) * r.height;
    }
    CHECK(tiles.UsedTexels() == area);
    for (const rhi::ScissorRect& r : held)
    {
        tiles.Free(r);
    }
    CHECK(tiles.UsedTexels() == 0);
    rhi::ScissorRect whole;
    CHECK(tiles.Allocate(2048, &whole));
}

TEST_CASE("shadow atlas: a light's size follows its radius on screen with a quarter of margin", "[renderer][shadows]")
{
    CHECK(ShadowTileSize(10.0f, 0, 1024) == 128);
    CHECK(ShadowTileSize(129.0f, 0, 1024) == 256);
    CHECK(ShadowTileSize(1.0e9f, 0, 1024) == 1024);
    CHECK(ShadowTileSize(319.0f, 256, 1024) == 256);  // up to a quarter past
    CHECK(ShadowTileSize(321.0f, 256, 1024) == 512);
    CHECK(ShadowTileSize(97.0f, 256, 1024) == 256);  // down to a quarter below 128
    CHECK(ShadowTileSize(95.0f, 256, 1024) == 128);
    CHECK(ShadowTileSize(1.0f, 128, 1024) == 128);
    CHECK(ShadowTileSize(300.0f, 1024, 512) == 512);  // a side the preset no longer has
}

TEST_CASE("shadow atlas: a light on a size boundary keeps its tile", "[renderer][shadows]")
{
    ShadowAtlasPlan plan;
    plan.Reset(4096, 1024);
    Vector<AtlasGrant> grants;
    Vector<AtlasRequest> requests;
    requests.Push(AtlasRequest{3, 1, 250.0f});
    requests.Push(AtlasRequest{7, 1, 600.0f});
    Plan(plan, requests, &grants);
    const AtlasGrant first = *Find(grants, 3);
    CHECK(first.size == 256);
    const f32 wobble[] = {262.0f, 250.0f, 300.0f, 200.0f, 140.0f, 258.0f};
    for (const f32 radius : wobble)
    {
        requests[0].radius_pixels = radius;
        Plan(plan, requests, &grants);
        CHECK(Find(grants, 3)->size == 256);
        CHECK(SameRect(Find(grants, 3)->rects[0], first.rects[0]));
    }
    // Another light coming and going does not move it either.
    requests.Push(AtlasRequest{1, 6, 900.0f});
    Plan(plan, requests, &grants);
    CheckTiles(grants, 4096);
    CHECK(SameRect(Find(grants, 3)->rects[0], first.rects[0]));
    requests.Pop();
    Plan(plan, requests, &grants);
    CHECK(SameRect(Find(grants, 3)->rects[0], first.rects[0]));
}

TEST_CASE("shadow atlas: a full atlas halves from the least important up and then leaves lights out",
          "[renderer][shadows]")
{
    ShadowAtlasPlan plan;
    plan.Reset(2048, 1024);
    Vector<AtlasRequest> requests;
    Vector<AtlasGrant> grants;
    // Four lights that want a quarter of the atlas each just fit.
    for (u32 i = 0; i < 4; ++i)
    {
        requests.Push(AtlasRequest{i, 1, 1000.0f - static_cast<f32>(i)});
    }
    AtlasPlanStats stats = Plan(plan, requests, &grants);
    CHECK(stats.halved == 0);
    CHECK(stats.dropped == 0);
    // A fifth: the least important ones give way, one halving at a time.
    requests.Push(AtlasRequest{4, 1, 900.0f});
    stats = Plan(plan, requests, &grants);
    CHECK(stats.dropped == 0);
    CHECK(stats.halved == 2);
    CHECK(Find(grants, 0)->size == 1024);
    CHECK(Find(grants, 1)->size == 1024);
    CHECK(Find(grants, 2)->size == 1024);
    CHECK(Find(grants, 3)->size == 512);
    CHECK(Find(grants, 4)->size == 512);
    CheckTiles(grants, 2048);

    // 200 lights in 256 places of the smallest size fit; 300 do not.
    for (const u32 count : {200u, 300u})
    {
        requests.Clear();
        for (u32 i = 0; i < count; ++i)
        {
            requests.Push(AtlasRequest{i, 1, 2000.0f - static_cast<f32>(i)});
        }
        stats = Plan(plan, requests, &grants);
        CHECK(stats.dropped == (count > 256 ? count - 256 : 0));
        CHECK(grants.Size() == count - stats.dropped);
        CheckTiles(grants, 2048);
        for (usize i = 1; i < grants.Size(); ++i)
        {
            CHECK(grants[i - 1].light < grants[i].light);  // the order of importance
            CHECK(grants[i - 1].size >= grants[i].size);
        }
    }
}

TEST_CASE("shadow atlas: a light with no tile left for it makes no other smaller", "[renderer][shadows]")
{
    ShadowAtlasPlan plan;
    plan.Reset(2048, 1024);
    Vector<AtlasRequest> requests;
    Vector<AtlasGrant> grants;
    for (u32 i = 0; i < 6; ++i)
    {
        requests.Push(AtlasRequest{i, 1, 1000.0f - static_cast<f32>(i)});
    }
    const AtlasPlanStats stats = plan.Plan(vse::Span<const AtlasRequest>(requests.Data(), requests.Size()), &grants, 4);
    CHECK(stats.dropped == 2);
    CHECK(stats.halved == 0);
    REQUIRE(grants.Size() == 4);
    for (const AtlasGrant& grant : grants)
    {
        CHECK(grant.size == 1024);
    }
}

TEST_CASE("shadow atlas: the same requests give the same places in any order", "[renderer][shadows]")
{
    ShadowAtlasPlan a;
    ShadowAtlasPlan b;
    a.Reset(2048, 512);
    b.Reset(2048, 512);
    Rng rng;
    Vector<AtlasRequest> requests;
    Vector<AtlasGrant> ga;
    Vector<AtlasGrant> gb;
    for (u32 frame = 0; frame < 200; ++frame)
    {
        requests.Clear();
        for (u32 light = 0; light < 30; ++light)
        {
            if (rng.Next(3) != 0)
            {
                requests.Push(AtlasRequest{light, rng.Next(4) == 0 ? 6u : 1u, static_cast<f32>(rng.Next(700))});
            }
        }
        const AtlasPlanStats sa = Plan(a, requests, &ga);
        for (usize i = 0; i < requests.Size() / 2; ++i)
        {
            const AtlasRequest t = requests[i];
            requests[i] = requests[requests.Size() - 1 - i];
            requests[requests.Size() - 1 - i] = t;
        }
        const AtlasPlanStats sb = Plan(b, requests, &gb);
        REQUIRE(ga.Size() == gb.Size());
        CHECK(sa.dropped == sb.dropped);
        CHECK(sa.halved == sb.halved);
        for (usize i = 0; i < ga.Size(); ++i)
        {
            CHECK(ga[i].light == gb[i].light);
            for (u32 t = 0; t < ga[i].tiles; ++t)
            {
                CHECK(SameRect(ga[i].rects[t], gb[i].rects[t]));
            }
        }
        CheckTiles(ga, 2048);
    }
}

}  // namespace shadow_atlas_test
