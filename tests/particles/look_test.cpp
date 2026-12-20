#include <catch2/catch_test_macros.hpp>

#include "lang/limits.h"
#include "lang/scalar.h"
#include "particles/particle_look.h"

using namespace vse;
using namespace vse::particles;

TEST_CASE("Look: the flipbook frame is exact for the age", "[particles][look]")
{
    FlipbookDesc f;
    f.columns = 2;
    f.rows = 2;
    // Four frames over the life, once: frame k from age k/4, the last one held at the end.
    struct Row
    {
        f32 t;
        u32 frame;
    };
    const Row once[] = {{0.0f, 0},  {0.2499f, 0}, {0.25f, 1}, {0.5f, 2}, {0.7499f, 2},
                        {0.75f, 3}, {1.0f, 3},    {2.0f, 3},  {-1.0f, 0}};
    for (const Row& r : once)
    {
        const FlipbookFrames got = FlipbookAt(f, r.t);
        INFO("t " << r.t);
        CHECK(got.first == r.frame);
        CHECK(got.mix == 0.0f);  // no blend asked for
    }
    CHECK(FlipbookAt(f, Limits<f32>::QuietNaN()).first == 0);

    // Two cycles: the frames run twice.
    f.cycles = 2;
    CHECK(FlipbookAt(f, 0.0f).first == 0);
    CHECK(FlipbookAt(f, 0.125f).first == 1);
    CHECK(FlipbookAt(f, 0.5f).first == 0);
    CHECK(FlipbookAt(f, 0.99f).first == 3);
    CHECK(FlipbookAt(f, 1.0f).first == 3);

    // Blending: the weight of the next frame grows across the frame; the very last frame has no next.
    f.cycles = 1;
    f.blend = true;
    FlipbookFrames b = FlipbookAt(f, 0.375f);
    CHECK(b.first == 1);
    CHECK(b.second == 2);
    CHECK(Abs(b.mix - 0.5f) < 1.0e-6f);
    b = FlipbookAt(f, 1.0f);
    CHECK(b.first == 3);
    CHECK(b.second == 3);
    CHECK(b.mix == 0.0f);
    f.cycles = 2;  // across the seam of the cycles the next frame of the last one is the first
    b = FlipbookAt(f, 0.4375f);
    CHECK(b.first == 3);
    CHECK(b.second == 0);
}

TEST_CASE("Look: a flipbook with a zero field is read as 1, never divided by", "[particles][look]")
{
    FlipbookDesc f;
    f.columns = 0;
    f.rows = 0;
    f.cycles = 0;
    const FlipbookFrames got = FlipbookAt(f, 0.5f);
    CHECK(got.first == 0);
    CHECK(got.second == 0);
}

TEST_CASE("Look: Validate refuses what is out of range", "[particles][look]")
{
    LookDesc d;
    CHECK(d.Validate() == Status::Ok);
    auto bad = [](auto edit)
    {
        LookDesc l;
        edit(&l);
        return l.Validate();
    };
    CHECK(bad([](LookDesc* l) { l->flipbook.columns = 0; }) == Status::InvalidParam);
    CHECK(bad([](LookDesc* l) { l->flipbook.rows = 17; }) == Status::InvalidParam);
    CHECK(bad([](LookDesc* l) { l->flipbook.cycles = 0; }) == Status::InvalidParam);
    CHECK(bad([](LookDesc* l) { l->soft_distance = -0.1f; }) == Status::InvalidParam);
    CHECK(bad([](LookDesc* l) { l->stretch_limit = 0.5f; }) == Status::InvalidParam);
    CHECK(bad([](LookDesc* l) { l->tint.x = Limits<f32>::QuietNaN(); }) == Status::InvalidParam);
    CHECK(bad([](LookDesc* l) { l->intensity = 5000.0f; }) == Status::InvalidParam);
    CHECK(bad(
              [](LookDesc* l)
              {
                  l->tint = Vec3(1000.0f, 1.0f, 1.0f);
                  l->intensity = 1000.0f;
              }) == Status::InvalidParam);  // the product would overflow a half float
    CHECK(bad([](LookDesc* l) { l->alignment = static_cast<ParticleAlignment>(4); }) == Status::InvalidParam);
}
