#include <catch2/catch_test_macros.hpp>

#include "containers/shared_bytes.h"
#include "containers/vector.h"
#include "particle_source.h"
#include "particles/particles.h"

namespace vse::asset
{
namespace
{

const char kHead[] = "id 5af10000000000a1\n";

StringView Text(const char* text)
{
    return StringView(text, CStrLength(text));
}

// Parses `body` after a valid id line; returns the line of the refusal, or 0 when it parses.
u32 RefusedAt(const char* body, const char* message_part = nullptr)
{
    Vector<char> text;
    for (const char* p = kHead; *p != 0; ++p)
    {
        text.Push(*p);
    }
    for (const char* p = body; *p != 0; ++p)
    {
        text.Push(*p);
    }
    ParticleSource source;
    ParticleSourceError error;
    const Status status = ParseParticleSource(StringView(text.Data(), text.Size()), &source, &error);
    if (status.Ok())
    {
        return 0;
    }
    if (message_part != nullptr)
    {
        CHECK(StringView(error.message.Data(), CStrLength(error.message.Data())).Contains(Text(message_part)));
    }
    return error.line;
}

}  // namespace

TEST_CASE("ParticleSource: a full emitter parses into the description it names", "[particles][source]")
{
    const char text[] = "# a comment\n"
                        "id 5af10000000000a1\n"
                        "emitter flame   # trailing comment\n"
                        "  capacity 2000\n  seed 7\n  lifetime 0.8 1.4\n  rate 120\n"
                        "  burst 0 50\n  burst 1 10 0.5 3\n"
                        "  loop off\n  duration 2\n  delay 0.25\n  prewarm on\n"
                        "  shape cone 0.5 2 surface\n"
                        "  speed 1 2\n  spread 0.2\n  spin -1 1\n  size 0.1 0.2\n  rotation 0 6\n"
                        "  colour 1 0.5 0.25 1 2 1 0.5 1\n"
                        "  space local\n  inherit 0.5\n  offset 1 2 3\n"
                        "  size_curve 0 1\n  size_curve 1 3\n"
                        "  stop 0 1 1 1 1\n  stop 1 0 0 0 1\n"
                        "  texture 7e00000000000002\n  mesh 7e00000000000003\n  blend premultiplied\n"
                        "emitter second\n";
    ParticleSource source;
    ParticleSourceError error;
    REQUIRE(ParseParticleSource(Text(text), &source, &error).Ok());
    CHECK(source.id.Value() == 0x5af10000000000a1ull);
    REQUIRE(source.emitters.Size() == 2);
    const particles::EmitterEntry& e = source.emitters[0];
    CHECK(StringView(e.name, 5) == StringView("flame"));
    CHECK(e.desc.capacity == 2000);
    CHECK(e.desc.seed == 7);
    CHECK(e.desc.lifetime.max == 1.4f);
    CHECK(e.desc.spawn.rate == 120.0f);
    CHECK(e.desc.spawn.burst_count == 2);
    CHECK(e.desc.spawn.bursts[1].repeats == 3);
    CHECK_FALSE(e.desc.spawn.looping);
    CHECK(e.desc.spawn.prewarm);
    CHECK(e.desc.spawn.duration == 2.0f);
    CHECK(e.desc.shape.kind == particles::ShapeKind::Cone);
    CHECK(e.desc.shape.angle == 0.5f);
    CHECK(e.desc.shape.radius == 2.0f);
    CHECK(e.desc.shape.surface_only);
    CHECK(e.desc.colour_max.r == 2.0f);
    CHECK(e.desc.space == particles::SimulationSpace::Local);
    CHECK(e.offset.z == 3.0f);
    CHECK(e.desc.size_over_life.count == 2);
    CHECK(e.desc.colour_over_life.count == 2);
    CHECK(e.texture.Value() == 0x7e00000000000002ull);
    CHECK(e.blend == particles::BlendMode::Premultiplied);
    // One colour is both ends.
    ParticleSource one;
    REQUIRE(
        ParseParticleSource(Text("id 1\nemitter a\n colour 0.1 0.2 0.3 0.4\n"), &one, &error).Failed());  // short id
    REQUIRE(ParseParticleSource(Text("id 0000000000000001\nemitter a\n colour 0.1 0.2 0.3 0.4\n"), &one, &error).Ok());
    CHECK(one.emitters[0].desc.colour_min.b == one.emitters[0].desc.colour_max.b);
}

TEST_CASE("ParticleSource: forces and the later curves parse", "[particles][source]")
{
    const char text[] = "id 5af10000000000a1\n"
                        "emitter fx\n"
                        "  force gravity 0 -9.8 0\n"
                        "  force drag 0.5 0.1\n"
                        "  force wind 1 0 0 2 0.3 0.5\n"
                        "  force attractor 1 2 3 4 5\n"
                        "  force vortex 0 1 0 1 2 3 4 5 6\n"
                        "  force radial 0 0 0 7 8\n"
                        "  force noise 2 0.5 0 0.3 0\n"
                        "  size_y_curve 0 1\n  size_y_curve 1 2\n  rotation_curve 0 3\n";
    ParticleSource source;
    ParticleSourceError error;
    REQUIRE(ParseParticleSource(Text(text), &source, &error).Ok());
    const particles::EmitterDesc& d = source.emitters[0].desc;
    REQUIRE(d.force_count == 7);
    CHECK(d.forces[0].kind == particles::ForceKind::Gravity);
    CHECK(d.forces[0].vector.y == -9.8f);
    CHECK(d.forces[1].strength == 0.5f);
    CHECK(d.forces[1].quadratic == 0.1f);
    CHECK(d.forces[2].vector.x == 1.0f);
    CHECK(d.forces[2].strength == 2.0f);
    CHECK(d.forces[2].rate == 0.3f);
    CHECK(d.forces[2].frequency == 0.5f);
    CHECK(d.forces[3].origin.z == 3.0f);
    CHECK(d.forces[3].radius == 5.0f);
    CHECK(d.forces[4].origin.y == 2.0f);
    CHECK(d.forces[4].rate == 6.0f);
    CHECK(d.forces[5].kind == particles::ForceKind::Radial);
    CHECK(d.forces[6].strength == 2.0f);
    CHECK(d.forces[6].frequency == 0.5f);
    CHECK(d.forces[6].vector.y == 0.3f);
    CHECK(d.size_y_over_life.count == 2);
    CHECK(d.rotation_over_life.count == 1);
    // The collision line.
    const char collide[] = "id 5af10000000000a1\nemitter c\n  collide world bounce 0.7 0.1 0.05 0.2\n";
    REQUIRE(ParseParticleSource(Text(collide), &source, &error).Ok());
    const particles::CollisionDesc& cd = source.emitters[0].desc.collision;
    CHECK(cd.mode == particles::CollisionMode::World);
    CHECK(cd.response == particles::CollisionResponse::Bounce);
    CHECK(cd.restitution == 0.7f);
    CHECK(cd.friction == 0.1f);
    CHECK(cd.radius == 0.05f);
    CHECK(cd.lifetime_loss == 0.2f);
    REQUIRE(
        ParseParticleSource(Text("id 5af10000000000a1\nemitter c\n  collide planes stick\n"), &source, &error).Ok());
    CHECK(source.emitters[0].desc.collision.response == particles::CollisionResponse::Stick);
    CHECK(RefusedAt("emitter a\n collide world\n") == 3);
    CHECK(RefusedAt("emitter a\n collide sometimes kill\n") == 3);
    CHECK(RefusedAt("emitter a\n collide world explode\n") == 3);
    CHECK(RefusedAt("emitter a\n collide world kill nan\n") == 3);
    CHECK(RefusedAt("emitter a\n collide world kill 1 1 1 1 1\n") == 3);
    CHECK(RefusedAt("emitter a\n collide world kill 2\n") == 2);  // restitution above 1: Validate
    CHECK(RefusedAt("emitter a\n collide world kill\n collide off kill\n", "twice") == 4);
    CHECK(RefusedAt("emitter a\n space local\n collide world kill\n") == 2);  // a local emitter cannot collide
    // Refusals, each at its line.
    CHECK(RefusedAt("emitter a\n force\n") == 3);
    CHECK(RefusedAt("emitter a\n force spring 1\n") == 3);
    CHECK(RefusedAt("emitter a\n force gravity 0 -9.8\n") == 3);
    CHECK(RefusedAt("emitter a\n force drag nan\n") == 3);
    CHECK(RefusedAt("emitter a\n force noise 2 0.5 1\n") == 3);  // a scroll is all three numbers or none
    CHECK(RefusedAt("emitter a\n force noise 2 0.5 1 1\n") == 3);
    CHECK(RefusedAt("emitter a\n force drag -1\n") == 2);
    CHECK(RefusedAt("emitter a\n force attractor 0 0 0 1 0\n") == 2);  // a radius of 0: refused by Validate
    CHECK(RefusedAt("emitter a\n force vortex 0 0 0 0 0 0 1 1 1\n") == 2);
    CHECK(
        RefusedAt(
            "emitter a\n force gravity 0 0 0\n force gravity 0 0 0\n force gravity 0 0 0\n force gravity 0 0 0\n "
            "force gravity 0 0 0\n force gravity 0 0 0\n force gravity 0 0 0\n force gravity 0 0 0\n force gravity 0 0 "
            "0\n",
            "8 forces") == 11);
}

TEST_CASE("ParticleSource: the look lines parse", "[particles][source]")
{
    const char text[] = "id 5af10000000000a1\n"
                        "emitter smoke\n"
                        "  flipbook 4 2 3 blend\n  soft 0.5\n  align velocity\n  stretch 0.1 5\n"
                        "  tint 1 0.5 0.25\n  intensity 4\n";
    ParticleSource source;
    ParticleSourceError error;
    REQUIRE(ParseParticleSource(StringView(text, CStrLength(text)), &source, &error).Ok());
    const particles::LookDesc& look = source.emitters[0].look;
    CHECK(look.flipbook.columns == 4);
    CHECK(look.flipbook.rows == 2);
    CHECK(look.flipbook.cycles == 3);
    CHECK(look.flipbook.blend);
    CHECK(look.soft_distance == 0.5f);
    CHECK(look.alignment == particles::ParticleAlignment::Velocity);
    CHECK(look.stretch == 0.1f);
    CHECK(look.stretch_limit == 5.0f);
    CHECK(look.tint.y == 0.5f);
    CHECK(look.intensity == 4.0f);

    const char blend_only[] = "id 5af10000000000a1\nemitter a\n  flipbook 2 2 blend\n";
    REQUIRE(ParseParticleSource(StringView(blend_only, CStrLength(blend_only)), &source, &error).Ok());
    CHECK(source.emitters[0].look.flipbook.cycles == 1);
    CHECK(source.emitters[0].look.flipbook.blend);

    CHECK(RefusedAt("emitter a\n  flipbook 4\n") == 3);
    CHECK(RefusedAt("emitter a\n  flipbook 0 2\n") == 2);  // the block's values fail Validate (at the block's line)
    CHECK(RefusedAt("emitter a\n  flipbook 2 2 x\n") == 3);
    CHECK(RefusedAt("emitter a\n  align sideways\n") == 3);
    CHECK(RefusedAt("emitter a\n  soft -1\n") == 2);
    CHECK(RefusedAt("emitter a\n  stretch 1\n  stretch 2\n") == 4);  // given twice
    CHECK(RefusedAt("emitter a\n  tint 1 1\n") == 3);
}

TEST_CASE("ParticleSource: every refusal names its line", "[particles][source]")
{
    CHECK(RefusedAt("emitter a\n shape mesh\n") == 0);
    CHECK(RefusedAt("emitter a\n shape mesh 3\n") == 3);
    CHECK(RefusedAt("") == 0);              // no emitter is a whole-file error: line 0
    CHECK(RefusedAt("capacity 5\n") == 2);  // before the first emitter
    CHECK(RefusedAt("emitter\n") == 2);
    CHECK(RefusedAt("emitter a b\n") == 2);
    CHECK(RefusedAt("emitter a\nemitter a\n") == 3);  // the same name
    CHECK(RefusedAt("emitter a\n capacity 5\n capacity 6\n", "twice") == 4);
    CHECK(RefusedAt("emitter a\n capacity -1\n") == 3);
    CHECK(RefusedAt("emitter a\n capacity 4294967296\n") == 3);
    CHECK(RefusedAt("emitter a\n lifetime 1\n") == 3);
    CHECK(RefusedAt("emitter a\n lifetime nan 1\n") == 3);
    CHECK(RefusedAt("emitter a\n lifetime 1 inf\n") == 3);
    CHECK(RefusedAt("emitter a\n lifetime 1e999 2\n") == 3);
    CHECK(RefusedAt("emitter a\n loop maybe\n") == 3);
    CHECK(RefusedAt("emitter a\n shape torus 1\n") == 3);
    CHECK(RefusedAt("emitter a\n shape sphere\n") == 3);
    CHECK(RefusedAt("emitter a\n colour 1 2 3\n") == 3);
    CHECK(RefusedAt("emitter a\n space sideways\n") == 3);
    CHECK(RefusedAt("emitter a\n blend multiply\n") == 3);
    CHECK(RefusedAt("emitter a\n texture 0000000000000000\n") == 3);  // none is spelled by leaving the line out
    CHECK(RefusedAt("emitter a\n texture zz\n") == 3);
    CHECK(RefusedAt("emitter a\n bogus 1\n", "unknown") == 3);
    CHECK(RefusedAt("emitter a\n sub b\n", "sub is") == 3);
    CHECK(RefusedAt("emitter a\n sub birth b 2\n", "death or a collision") == 3);
    CHECK(RefusedAt("emitter a\n sub death b 2\n", "does not have") == 3);
    CHECK(RefusedAt("emitter a\n sub death b 0\nemitter b\n rate 0\n", "limits") == 3);
    CHECK(RefusedAt("emitter a\n sub death a 1\n", "rule") == 3);
    CHECK(RefusedAt("emitter a\n sub death b 1\nemitter b\n rate 1\n", "rule") == 3);
    // a -> b -> c -> d is one emitter too long, and c -> a closes a cycle.
    CHECK(RefusedAt("emitter a\n rate 0\n sub death b 1\nemitter b\n rate 0\n sub death c 1\nemitter c\n rate 0\n"
                    " sub death d 1\nemitter d\n rate 0\n",
                    "rule") == 10);
    CHECK(RefusedAt("emitter a\n rate 0\n sub death b 1\nemitter b\n rate 0\n sub death a 1\n", "rule") == 7);
    CHECK(RefusedAt("emitter a\n events birth birth\n", "each once") == 3);
    CHECK(RefusedAt("emitter a\n size_curve 0.5 1\n size_curve 0.2 1\n") == 4);  // out of order
    CHECK(RefusedAt("emitter a\n stop 0 1 -1 1 1\n") == 3);                      // a negative component
    // A value outside the limits is found when the emitter ends, and named by the emitter's line.
    CHECK(RefusedAt("emitter a\n lifetime 0 0\n") == 2);
    CHECK(RefusedAt("emitter a\n capacity 0\nemitter b\n") == 2);
    CHECK(RefusedAt("emitter a\n burst 0 4000000000\n") == 2);
    CHECK(RefusedAt("emitter a\n offset 1e9 0 0\n") == 2);
    CHECK(RefusedAt("emitter a\n texture 5af10000000000a1\n") == 2);  // the effect's own id
    // Every message fits its array whole (a cut sentence would end mid-word).
    {
        ParticleSource source;
        ParticleSourceError error;
        REQUIRE(ParseParticleSource(Text("id 5af10000000000a1\nemitter a\n shape sphere\n"), &source, &error).Failed());
        CHECK(StringView(error.message.Data(), CStrLength(error.message.Data())).Contains(StringView("hemisphere R")));
    }
    // Too many bursts, curve points and emitters.
    {
        Vector<char> text;
        const char* head = "emitter a\n";
        for (const char* p = head; *p != 0; ++p)
        {
            text.Push(*p);
        }
        for (u32 i = 0; i < 17; ++i)
        {
            for (const char* p = " burst 0 1\n"; *p != 0; ++p)
            {
                text.Push(*p);
            }
        }
        text.Push('\0');
        CHECK(RefusedAt(text.Data()) == 2 + 17);
    }
    CHECK(RefusedAt("emitter a\n burst 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25\n") == 3);
    // The id.
    ParticleSource source;
    ParticleSourceError error;
    CHECK(ParseParticleSource(Text("emitter a\n"), &source, &error).Failed());
    CHECK(error.line == 1);
    CHECK(ParseParticleSource(Text("id 5af10000000000a1\nid 5af10000000000a1\n"), &source, &error).Failed());
    CHECK(error.line == 2);
    CHECK(ParseParticleSource(Text(""), &source, &error).Failed());
    CHECK(error.line == 0);
}

TEST_CASE("ParticleSource: a source mints to a blob that opens, deterministically", "[particles][source]")
{
    const char text[] = "id 5af10000000000a2\n"
                        "emitter a\n lifetime 1 2\n alpha_curve 0 0\n alpha_curve 1 1\n"
                        "emitter b\n texture 7e00000000000002\n alpha_curve 0 0\n alpha_curve 1 1\n";
    TypeRegistry types;
    Vector<byte> first;
    Vector<byte> second;
    ParticleSourceError error;
    REQUIRE(MintParticles(Text(text), types, &first, &error).Ok());
    REQUIRE(MintParticles(Text(text), types, &second, &error).Ok());
    REQUIRE(first.Size() == second.Size());
    CHECK(MemCompare(first.Data(), second.Data(), first.Size()) == 0);
    particles::ParticleBlobView view;
    REQUIRE(view.Open(CopyShared(first), types) == particles::Status::Ok);
    CHECK(view.EmitterCount() == 2);
    CHECK(view.Id().Value() == 0x5af10000000000a2ull);
    CHECK(view.Emitter(1).texture.Value() == 0x7e00000000000002ull);
    // A source the parser accepts but the writer refuses leaves no bytes.
    Vector<byte> none;
    CHECK(MintParticles(Text("id 5af10000000000a2\nemitter a\n texture 5af10000000000a2\n"), types, &none, &error)
              .Failed());
    CHECK(none.Size() == 0);
    // The target is recorded.
    Vector<byte> targeted;
    REQUIRE(MintParticles(Text(text), types, &targeted, &error, 3).Ok());
    asset::BlobReader reader;
    REQUIRE(reader.Open(ByteSpan(targeted.Data(), targeted.Size()), types).Ok());
    CHECK(reader.Target() == 3);
}

TEST_CASE("ParticleSource: a trail line sets the positions, the step and the tail", "[particles][source]")
{
    const char text[] = "id 5af10000000000a1\nemitter a\n  trail 8 0.1 0.5 0.25\n  lit on\nemitter b\n  trail 4 0.2\n";
    ParticleSource source;
    ParticleSourceError error;
    REQUIRE(ParseParticleSource(StringView(text, CStrLength(text)), &source, &error).Ok());
    CHECK(source.emitters[0].desc.trail.points == 8);
    CHECK(source.emitters[0].desc.trail.step == 0.1f);
    CHECK(source.emitters[0].look.trail_tail_width == 0.5f);
    CHECK(source.emitters[0].look.trail_tail_alpha == 0.25f);
    CHECK(source.emitters[1].desc.trail.points == 4);
    CHECK(source.emitters[0].look.lit);
    CHECK(!source.emitters[1].look.lit);
    CHECK(RefusedAt("emitter a\n  lit yes\n") == 3);
    CHECK(source.emitters[1].look.trail_tail_width == 0.0f);
    CHECK(RefusedAt("emitter a\n  trail 8\n") != 0);
    CHECK(RefusedAt("emitter a\n  trail 1000000 0.1\n") != 0);
    CHECK(RefusedAt("emitter a\n  trail 8 0.1\n  mesh 7e00000000000001\n", "trail or a mesh") == 2);
}

}  // namespace vse::asset
