// What keeps a shadow tile: equal values, positions that are the same place around another render origin, and nothing
// drawn over it since.
#include <catch2/catch_test_macros.hpp>

#include "renderer/shadow_cache.h"

using namespace vse;
using namespace vse::renderer;

namespace shadow_cache_test
{

ShadowSignature Make(u32 word, const Vec3& place)
{
    ShadowSignature s;
    s.Add(word);
    s.places.Push(place);
    return s;
}

TEST_CASE("shadow cache: signatures are the same only for the same words and places", "[renderer][shadows]")
{
    const Vec3 at(1.5f, 2.0f, -3.0f);
    CHECK(SameShadow(Make(1, at), Make(1, at)));
    CHECK_FALSE(SameShadow(Make(1, at), Make(2, at)));
    CHECK_FALSE(SameShadow(Make(1, at), Make(1, at + Vec3(0.000001f, 0, 0) * 1000.0f)));
    ShadowSignature longer = Make(1, at);
    longer.Add(0);
    CHECK_FALSE(SameShadow(Make(1, at), longer));
    ShadowSignature more = Make(1, at);
    more.places.Push(at);
    CHECK_FALSE(SameShadow(Make(1, at), more));
    ShadowSignature unseen = Make(1, at);
    unseen.volatile_ = true;
    CHECK_FALSE(SameShadow(unseen, unseen));
}

TEST_CASE("shadow cache: a move of the render origin changes nothing, a move in the world does", "[renderer][shadows]")
{
    const ShadowSignature before = Make(1, Vec3(100.1f, 0.3f, -7.7f));
    ShadowSignature after = Make(1, Vec3(100.1f - 64.0f, 0.3f, -7.7f));  // rounded again around the new origin
    after.origin = Vec3d(64.0, 0.0, 0.0);
    CHECK(SameShadow(before, after));
    after.places[0].x += 0.01f;
    CHECK_FALSE(SameShadow(before, after));
    // With the origin where it was, the smallest change counts.
    ShadowSignature nudged = Make(1, Vec3(100.1001f, 0.3f, -7.7f));
    CHECK_FALSE(SameShadow(before, nudged));
}

TEST_CASE("shadow cache: small moves do not add up while the render origin keeps changing", "[renderer][shadows]")
{
    ShadowTileCache cache;
    const rhi::ScissorRect tile{0, 0, 256, 256};
    CHECK_FALSE(cache.Keep(tile, Make(1, Vec3(1.0f, 0, 0))));
    u32 drawn = 0;
    for (u32 frame = 1; frame <= 100; ++frame)
    {
        // A caster creeps by less than the tolerance a frame, and the origin moves every frame.
        const f32 origin = static_cast<f32>(frame) * 0.25f;
        ShadowSignature now = Make(1, Vec3(1.0f + static_cast<f32>(frame) * 0.0004f - origin, 0, 0));
        now.origin = Vec3d(origin, 0.0, 0.0);
        drawn += cache.Keep(tile, now) ? 0u : 1u;
    }
    CHECK(drawn >= 40);  // 40 mm in all, redrawn about every millimetre
}

TEST_CASE("shadow cache: a tile is kept until it changes or another is drawn over it", "[renderer][shadows]")
{
    ShadowTileCache cache;
    const rhi::ScissorRect a{0, 0, 256, 256};
    const rhi::ScissorRect b{256, 0, 256, 256};
    const rhi::ScissorRect over{0, 0, 512, 512};
    const ShadowSignature one = Make(1, Vec3(0, 0, 0));
    const ShadowSignature two = Make(2, Vec3(0, 0, 0));
    CHECK_FALSE(cache.Keep(a, one));
    CHECK_FALSE(cache.Keep(b, one));
    CHECK(cache.Keep(a, one));
    CHECK(cache.Keep(b, one));
    CHECK_FALSE(cache.Keep(a, two));
    CHECK(cache.Keep(a, two));
    CHECK(cache.Keep(b, one));  // a's change leaves b
    CHECK_FALSE(cache.Keep(over, one));
    CHECK_FALSE(cache.Keep(a, two));  // drawn over
    CHECK_FALSE(cache.Keep(b, one));
    cache.Forget(a);
    CHECK_FALSE(cache.Keep(a, two));
    CHECK(cache.Keep(b, one));
    cache.Clear();
    CHECK_FALSE(cache.Keep(a, two));
}

}  // namespace shadow_cache_test
