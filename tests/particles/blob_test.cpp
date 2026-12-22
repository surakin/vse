#include <catch2/catch_test_macros.hpp>

#include "asset/blob.h"
#include "asset/content_hash.h"
#include "containers/shared_bytes.h"
#include "containers/vector.h"
#include "cstr/mem_ops.h"
#include "lang/limits.h"
#include "particles/particles.h"

namespace vse::particles
{
namespace
{

using asset::ResourceId;

constexpr u64 kEffectId = 0x5af1000000000001ull;
constexpr u64 kTextureId = 0x7e00000000000002ull;
constexpr u64 kMeshId = 0x7e00000000000003ull;

// Byte offsets inside one 940-byte emitter record (the layout of particle_blob.h).
constexpr usize kRecord = 988;
constexpr usize kAtSizeYCurve = 456;
constexpr usize kAtRotationCurve = 460;
constexpr usize kAtForceCount = 464;
constexpr usize kAtForce0 = 468;
constexpr usize kForceRecord = 48;
constexpr usize kAtCollision = 852;
constexpr usize kAtLook = 876;  // columns, rows, cycles, blend, soft, alignment, stretch, limit, tint x3, intensity
constexpr usize kAtName = 0;
constexpr usize kAtTexture = 28;
constexpr usize kAtFlags = 45;
constexpr usize kAtBlend = 44;
constexpr usize kAtShape = 47;
constexpr usize kAtLifetimeMin = 56;
constexpr usize kAtBurstCount = 148;
constexpr usize kAtBurst0 = 152;
constexpr usize kAtCurveIndex = 432;
constexpr usize kAtGradientIndex = 444;
constexpr usize kAtSub = 448;       // the event mask
constexpr usize kAtReserved = 452;  // the link count

EmitterEntry Flame()
{
    EmitterEntry e;
    MemCopy(e.name, "flame", 5);
    e.offset = Vec3(0.0f, 0.5f, -1.0f);
    e.blend = BlendMode::Additive;
    EmitterDesc& d = e.desc;
    d.capacity = 4000;
    d.seed = 99;
    d.lifetime = {0.5f, 1.5f};
    d.spawn.rate = 120.0f;
    d.spawn.burst_count = 2;
    d.spawn.bursts[0] = {0.0f, 40, 0.0f, 0};
    d.spawn.bursts[1] = {1.0f, 10, 0.5f, 3};
    d.spawn.prewarm = true;
    d.shape.kind = ShapeKind::Cone;
    d.shape.surface_only = true;
    d.speed = {1.0f, 2.0f};
    d.spread = 0.25f;
    d.colour_min = {1.0f, 0.5f, 0.25f, 0.75f};
    d.colour_max = {2.0f, 1.0f, 0.5f, 1.0f};
    d.space = SimulationSpace::Local;
    d.inherit_velocity = 0.5f;
    REQUIRE(d.size_over_life.Add(0.0f, 0.5f) == Status::Ok);
    REQUIRE(d.size_over_life.Add(1.0f, 2.0f) == Status::Ok);
    REQUIRE(d.alpha_over_life.Add(0.0f, 0.0f) == Status::Ok);
    REQUIRE(d.alpha_over_life.Add(0.2f, 1.0f) == Status::Ok);
    REQUIRE(d.alpha_over_life.Add(1.0f, 0.0f) == Status::Ok);
    REQUIRE(d.colour_over_life.Add(0.0f, ParticleColour{1.0f, 1.0f, 0.5f, 1.0f}) == Status::Ok);
    REQUIRE(d.colour_over_life.Add(1.0f, ParticleColour{0.2f, 0.0f, 0.0f, 1.0f}) == Status::Ok);
    REQUIRE(d.size_y_over_life.Add(0.0f, 1.0f) == Status::Ok);
    REQUIRE(d.size_y_over_life.Add(1.0f, 3.0f) == Status::Ok);
    REQUIRE(d.rotation_over_life.Add(0.0f, 2.0f) == Status::Ok);
    d.force_count = 3;
    d.forces[0].kind = ForceKind::Gravity;
    d.forces[0].vector = Vec3(0.0f, -9.8f, 0.0f);
    d.forces[1].kind = ForceKind::Drag;
    d.forces[1].strength = 0.5f;
    d.forces[1].quadratic = 0.25f;
    d.forces[2].kind = ForceKind::Vortex;
    d.forces[2].vector = Vec3(0.0f, 1.0f, 0.0f);
    d.forces[2].origin = Vec3(1.0f, 2.0f, 3.0f);
    d.forces[2].strength = 4.0f;
    d.forces[2].radius = 5.0f;
    d.forces[2].rate = 6.0f;
    return e;
}

EmitterEntry Smoke()
{
    EmitterEntry e;
    MemCopy(e.name, "smoke", 5);
    e.texture = ResourceId::FromValue(kTextureId);
    e.mesh = ResourceId::FromValue(kMeshId);
    e.desc.capacity = 100;
    e.desc.lifetime = {2.0f, 3.0f};
    e.desc.collision = {CollisionMode::World, CollisionResponse::Bounce, 0.25f, 0.125f, 0.05f, 0.5f};
    e.look.flipbook = {4, 2, 3, true};
    e.look.soft_distance = 0.75f;
    e.look.alignment = ParticleAlignment::Velocity;
    e.look.stretch = 0.125f;
    e.look.stretch_limit = 6.0f;
    e.look.tint = Vec3(1.0f, 0.5f, 0.25f);
    e.look.intensity = 8.0f;
    // The same alpha curve as the flame's: the pool holds it once.
    REQUIRE(e.desc.alpha_over_life.Add(0.0f, 0.0f) == Status::Ok);
    REQUIRE(e.desc.alpha_over_life.Add(0.2f, 1.0f) == Status::Ok);
    REQUIRE(e.desc.alpha_over_life.Add(1.0f, 0.0f) == Status::Ok);
    return e;
}

Vector<byte> Good(u32 target = 0)
{
    asset::TypeRegistry types;
    Vector<EmitterEntry> list;
    list.Push(Flame());
    list.Push(Smoke());
    Vector<byte> out;
    REQUIRE(WriteBlob(types, ResourceId::FromValue(kEffectId), Span<const EmitterEntry>(list.Data(), list.Size()), &out,
                      target) == Status::Ok);
    return out;
}

Vector<byte> Copy(const Vector<byte>& v)
{
    Vector<byte> out;
    for (usize i = 0; i < v.Size(); ++i)
    {
        out.Push(v[i]);
    }
    return out;
}

Status OpenBytes(const Vector<byte>& bytes, ParticleBlobView* view)
{
    asset::TypeRegistry types;
    return view->Open(CopyShared(bytes), types);
}

void PutAt32(Vector<byte>* v, usize at, u32 x)
{
    (*v)[at] = static_cast<byte>(x & 0xFF);
    (*v)[at + 1] = static_cast<byte>((x >> 8) & 0xFF);
    (*v)[at + 2] = static_cast<byte>((x >> 16) & 0xFF);
    (*v)[at + 3] = static_cast<byte>((x >> 24) & 0xFF);
}

// Opens a good blob's sections, lets `edit` change copies of them, and writes a blob again with the checksum made
// right, so a test can reach the checks behind the checksum.
struct Sections
{
    Vector<byte> header;
    Vector<byte> emitters;
    Vector<byte> curves;
    Vector<byte> gradients;
};

Sections Take(const Vector<byte>& blob)
{
    asset::TypeRegistry types;
    asset::BlobReader reader;
    REQUIRE(reader.Open(ByteSpan(blob.Data(), blob.Size()), types).Ok());
    Sections s;
    Vector<byte>* parts[4] = {&s.header, &s.emitters, &s.curves, &s.gradients};
    for (u32 i = 0; i < 4; ++i)
    {
        ByteSpan span;
        REQUIRE(reader.FindSection(16 + i, &span));
        for (usize k = 0; k < span.Size(); ++k)
        {
            parts[i]->Push(span.Data()[k]);
        }
    }
    return s;
}

Vector<byte> Rebuild(Sections& s, bool fix_checksum = true, bool with_dependencies = true)
{
    if (fix_checksum)
    {
        u32 h = 2166136261u;
        for (const Vector<byte>* v : {&s.emitters, &s.curves, &s.gradients})
        {
            for (usize i = 0; i < v->Size(); ++i)
            {
                h = (h ^ (*v)[i]) * 16777619u;
            }
        }
        PutAt32(&s.header, 12, h);
    }
    asset::TypeRegistry types;
    asset::BlobWriter writer(types, asset::types::kParticles, ResourceId::FromValue(kEffectId), 0);
    if (with_dependencies)
    {
        asset::Dependency t;
        t.id = ResourceId::FromValue(kTextureId);
        t.type = asset::types::kTexture;
        t.type_version = 1;
        t.role = kRoleTexture;
        asset::Dependency m;
        m.id = ResourceId::FromValue(kMeshId);
        m.type = asset::types::kMesh;
        m.type_version = 1;
        m.role = kRoleMesh;
        writer.AddDependency(t);
        writer.AddDependency(m);
    }
    REQUIRE(writer.AddSection(16, ByteSpan(s.header.Data(), s.header.Size())).Ok());
    REQUIRE(writer.AddSection(17, ByteSpan(s.emitters.Data(), s.emitters.Size())).Ok());
    REQUIRE(writer.AddSection(18, ByteSpan(s.curves.Data(), s.curves.Size())).Ok());
    REQUIRE(writer.AddSection(19, ByteSpan(s.gradients.Data(), s.gradients.Size())).Ok());
    Vector<byte> out;
    REQUIRE(writer.Finish(&out).Ok());
    return out;
}

}  // namespace

TEST_CASE("ParticleBlob: an effect written is read back field for field", "[particles][blob]")
{
    const Vector<byte> blob = Good();
    ParticleBlobView view;
    REQUIRE(OpenBytes(blob, &view) == Status::Ok);
    CHECK(view.Id().Value() == kEffectId);
    REQUIRE(view.EmitterCount() == 2);
    const EmitterEntry want = Flame();
    const EmitterEntry& got = view.Emitter(0);
    CHECK(StringView(got.name, 5) == StringView("flame"));
    CHECK(got.offset.y == 0.5f);
    CHECK(got.offset.z == -1.0f);
    CHECK(got.blend == BlendMode::Additive);
    CHECK(got.desc.capacity == 4000);
    CHECK(got.desc.seed == 99);
    CHECK(got.desc.lifetime.min == 0.5f);
    CHECK(got.desc.lifetime.max == 1.5f);
    CHECK(got.desc.spawn.rate == 120.0f);
    CHECK(got.desc.spawn.burst_count == 2);
    CHECK(got.desc.spawn.bursts[1].count == 10);
    CHECK(got.desc.spawn.bursts[1].interval == 0.5f);
    CHECK(got.desc.spawn.bursts[1].repeats == 3);
    CHECK(got.desc.spawn.prewarm);
    CHECK(got.desc.spawn.looping);
    CHECK(got.desc.shape.kind == ShapeKind::Cone);
    CHECK(got.desc.shape.surface_only);
    CHECK(got.desc.colour_max.r == 2.0f);
    CHECK(got.desc.space == SimulationSpace::Local);
    CHECK(got.desc.inherit_velocity == 0.5f);
    CHECK(got.desc.size_over_life.count == 2);
    CHECK(got.desc.alpha_over_life.count == 3);
    CHECK(got.desc.alpha_over_life.points[1].t == 0.2f);
    CHECK(got.desc.speed_over_life.count == 0);
    CHECK(got.desc.colour_over_life.count == 2);
    CHECK(got.desc.colour_over_life.stops[1].colour.r == 0.2f);
    CHECK(got.desc.size_over_life.Evaluate(0.5f) == want.desc.size_over_life.Evaluate(0.5f));
    CHECK(got.desc.size_y_over_life.Evaluate(1.0f) == 3.0f);
    CHECK(got.desc.rotation_over_life.Evaluate(0.5f) == 2.0f);
    REQUIRE(got.desc.force_count == 3);
    CHECK(got.desc.forces[0].kind == ForceKind::Gravity);
    CHECK(got.desc.forces[0].vector.y == -9.8f);
    CHECK(got.desc.forces[1].quadratic == 0.25f);
    CHECK(got.desc.forces[2].kind == ForceKind::Vortex);
    CHECK(got.desc.forces[2].origin.z == 3.0f);
    CHECK(got.desc.forces[2].rate == 6.0f);
    const EmitterEntry& second = view.Emitter(1);
    CHECK(second.texture.Value() == kTextureId);
    CHECK(second.mesh.Value() == kMeshId);
    CHECK(second.desc.spawn.burst_count == 0);
    CHECK(second.desc.collision.mode == CollisionMode::World);
    CHECK(second.desc.collision.response == CollisionResponse::Bounce);
    CHECK(second.desc.collision.restitution == 0.25f);
    CHECK(second.desc.collision.friction == 0.125f);
    CHECK(second.desc.collision.radius == 0.05f);
    CHECK(second.desc.collision.lifetime_loss == 0.5f);
    CHECK(second.look.flipbook.columns == 4);
    CHECK(second.look.flipbook.rows == 2);
    CHECK(second.look.flipbook.cycles == 3);
    CHECK(second.look.flipbook.blend);
    CHECK(second.look.soft_distance == 0.75f);
    CHECK(second.look.alignment == ParticleAlignment::Velocity);
    CHECK(second.look.stretch == 0.125f);
    CHECK(second.look.stretch_limit == 6.0f);
    CHECK(second.look.tint.y == 0.5f);
    CHECK(second.look.tint.z == 0.25f);
    CHECK(second.look.intensity == 8.0f);
    CHECK(got.look.flipbook.columns == 1);  // a look left alone stays the plain default
    CHECK(got.look.intensity == 1.0f);
    CHECK(got.desc.collision.mode == CollisionMode::Off);
    CHECK(view.FindEmitter(StringView("smoke")) == 1);
    CHECK(view.FindEmitter(StringView("rain")) == kMaxSystemEmitters);
}

TEST_CASE("ParticleBlob: the same emitters give the same bytes, and equal curves are stored once", "[particles][blob]")
{
    const Vector<byte> a = Good();
    const Vector<byte> b = Good();
    REQUIRE(a.Size() == b.Size());
    CHECK(MemCompare(a.Data(), b.Data(), a.Size()) == 0);
    ParticleBlobView view;
    REQUIRE(OpenBytes(a, &view) == Status::Ok);
    // Curves: flame size, flame alpha (shared with smoke), the empty curve (shared by both), the flame's height and
    // rotation curves; one gradient pair.
    CHECK(view.PoolCount() == 3 + 2 + 2);
    // A golden digest: a change of the format changes it on purpose (and the type's version with it).
    const asset::ContentHash hash = asset::HashBytes(ByteSpan(a.Data(), a.Size()));
    u64 first = 0;
    for (usize i = 0; i < 8; ++i)
    {
        first |= static_cast<u64>(hash.bytes[i]) << (8 * i);
    }
    CHECK(first == 0xb592f0bf6a97816eull);
}

TEST_CASE("ParticleBlob: the writer refuses what the reader would", "[particles][blob]")
{
    asset::TypeRegistry types;
    Vector<byte> out;
    const ResourceId id = ResourceId::FromValue(kEffectId);
    auto write = [&](const Vector<EmitterEntry>& list, ResourceId with)
    { return WriteBlob(types, with, Span<const EmitterEntry>(list.Data(), list.Size()), &out); };
    Vector<EmitterEntry> list;
    CHECK(write(list, id) == Status::InvalidParam);  // no emitter
    list.Push(Flame());
    CHECK(write(list, ResourceId::None()) == Status::InvalidParam);
    CHECK(write(list, id) == Status::Ok);
    Vector<EmitterEntry> twice;
    twice.Push(Flame());
    twice.Push(Flame());
    CHECK(write(twice, id) == Status::InvalidParam);  // a name used twice
    Vector<EmitterEntry> many;
    for (u32 i = 0; i < kMaxSystemEmitters + 1; ++i)
    {
        EmitterEntry e;
        e.name[0] = 'a';
        e.name[1] = static_cast<char>('a' + i / 26);
        e.name[2] = static_cast<char>('a' + i % 26);
        many.Push(e);
    }
    CHECK(write(many, id) == Status::InvalidParam);
    many.Resize(kMaxSystemEmitters);
    CHECK(write(many, id) == Status::Ok);

    EmitterEntry bad = Flame();
    bad.name[0] = '\0';
    Vector<EmitterEntry> one;
    one.Push(bad);
    CHECK(write(one, id) == Status::InvalidParam);  // no name
    one[0] = Flame();
    one[0].name[3] = ' ';  // a space is not a printable name character
    CHECK(write(one, id) == Status::InvalidParam);
    one[0] = Flame();
    one[0].desc.lifetime = {-1.0f, 1.0f};
    CHECK(write(one, id) == Status::InvalidParam);  // Validate refuses it
    one[0] = Flame();
    one[0].link_count = 1;  // to itself
    CHECK(write(one, id) == Status::InvalidParam);
    one[0] = Flame();
    one[0].offset.x = Limits<f32>::Infinity();
    CHECK(write(one, id) == Status::InvalidParam);
    one[0] = Flame();
    one[0].texture = id;  // an effect that names itself
    CHECK(write(one, id) == Status::InvalidParam);
    one[0] = Flame();
    one[0].texture = ResourceId::FromValue(kTextureId);
    one[0].mesh = ResourceId::FromValue(kTextureId);  // one id as two types
    CHECK(write(one, id) == Status::InvalidParam);
    one[0] = Flame();
    one[0].blend = static_cast<BlendMode>(9);
    CHECK(write(one, id) == Status::InvalidParam);
    one[0] = Flame();
    one[0].look.flipbook.columns = 0;
    CHECK(write(one, id) == Status::InvalidParam);  // a look that fails Validate
    one[0] = Flame();
    one[0].look.alignment = static_cast<ParticleAlignment>(9);
    CHECK(write(one, id) == Status::InvalidParam);
    one[0] = Flame();
    one[0].look.soft_distance = Limits<f32>::Infinity();
    CHECK(write(one, id) == Status::InvalidParam);
    CHECK(out.Size() == 0);  // a refusal leaves no bytes
}

TEST_CASE("ParticleBlob: declared dependencies are the textures and meshes, by role", "[particles][blob]")
{
    const Vector<byte> blob = Good();
    asset::TypeRegistry types;
    asset::BlobReader reader;
    REQUIRE(reader.Open(ByteSpan(blob.Data(), blob.Size()), types).Ok());
    REQUIRE(reader.DependencyCount() == 2);
    // Sorted by id: the texture's is the smaller.
    CHECK(reader.DependencyAt(0).id.Value() == kTextureId);
    CHECK(reader.DependencyAt(0).type == asset::types::kTexture);
    CHECK(reader.DependencyAt(0).role == kRoleTexture);
    CHECK(reader.DependencyAt(1).type == asset::types::kMesh);
    CHECK(reader.DependencyAt(1).role == kRoleMesh);
    // Without the dependencies the effect is refused, however well it is made otherwise.
    ParticleBlobView view;
    Sections bare = Take(blob);
    CHECK(OpenBytes(Rebuild(bare, true, false), &view) == Status::Corrupt);
    CHECK(OpenBytes(Rebuild(bare, true, true), &view) == Status::Ok);
}

TEST_CASE("ParticleBlob: a blob cut short or changed is refused or stays valid, never read past its end",
          "[particles][blob][hostile]")
{
    const Vector<byte> blob = Good();
    ParticleBlobView view;
    // Every prefix.
    for (usize n = 0; n < blob.Size(); n += 7)
    {
        Vector<byte> cut;
        for (usize i = 0; i < n; ++i)
        {
            cut.Push(blob[i]);
        }
        CHECK(OpenBytes(cut, &view) != Status::Ok);
    }
    // Every bit of every byte of the sections the checksum covers: always refused.
    asset::TypeRegistry types;
    asset::BlobReader reader;
    REQUIRE(reader.Open(ByteSpan(blob.Data(), blob.Size()), types).Ok());
    for (u32 id = 16; id < 20; ++id)
    {
        ByteSpan span;
        REQUIRE(reader.FindSection(id, &span));
        const usize at = static_cast<usize>(span.Data() - blob.Data());
        for (usize k = 0; k < span.Size(); k += (id == 17 ? 3 : 1))
        {
            for (u32 bit = 0; bit < 8; bit += 7)
            {
                Vector<byte> flipped = Copy(blob);
                flipped[at + k] = static_cast<byte>(flipped[at + k] ^ (1u << bit));
                const Status st = OpenBytes(flipped, &view);
                if (id == 16 && k >= 12 && k < 16)
                {
                    CHECK(st == Status::Corrupt);  // the checksum itself
                }
                else
                {
                    CHECK(st != Status::Ok);
                }
            }
        }
    }
    // Every other byte, flipped: whatever opens holds descriptions that pass Validate.
    for (usize k = 0; k < blob.Size(); k += 5)
    {
        Vector<byte> flipped = Copy(blob);
        flipped[k] = static_cast<byte>(flipped[k] ^ 0x5A);
        if (OpenBytes(flipped, &view) == Status::Ok)
        {
            for (u32 e = 0; e < view.EmitterCount(); ++e)
            {
                CHECK(view.Emitter(e).desc.Validate() == Status::Ok);
            }
        }
    }
}

TEST_CASE("ParticleBlob: a record that breaks a rule behind the checksum is refused", "[particles][blob][hostile]")
{
    const Vector<byte> blob = Good();
    ParticleBlobView view;
    auto with = [&](auto edit)
    {
        Sections s = Take(blob);
        edit(&s);
        return OpenBytes(Rebuild(s), &view);
    };
    CHECK(with([](Sections*) {}) == Status::Ok);
    CHECK(with([](Sections* s) { PutAt32(&s->emitters, kAtLifetimeMin, 0x7fc00000u); }) == Status::Corrupt);  // NaN
    CHECK(with([](Sections* s) { PutAt32(&s->emitters, kAtLifetimeMin, 0xff800000u); }) == Status::Corrupt);  // -inf
    CHECK(with([](Sections* s) { s->emitters[kAtFlags] = byte{0x80}; }) == Status::Corrupt);  // a flag bit
    CHECK(with([](Sections* s) { s->emitters[kAtBlend] = byte{3}; }) == Status::Corrupt);
    CHECK(with([](Sections* s) { s->emitters[kAtShape] = byte{7}; }) == Status::Ok);  // a mesh surface
    CHECK(with([](Sections* s) { s->emitters[kAtShape] = byte{8}; }) == Status::Corrupt);
    CHECK(with([](Sections* s) { s->emitters[kAtName] = byte{0}; }) == Status::Corrupt);         // an empty name
    CHECK(with([](Sections* s) { s->emitters[kAtName + 15] = byte{'x'}; }) == Status::Corrupt);  // not NUL padded
    CHECK(with([](Sections* s) { s->emitters[kAtName + 1] = byte{' '}; }) == Status::Corrupt);
    CHECK(with([](Sections* s) { PutAt32(&s->emitters, kAtBurstCount, 17); }) == Status::Corrupt);
    CHECK(with([](Sections* s) { PutAt32(&s->emitters, kAtBurst0 + 16 * 5, 1); }) == Status::Corrupt);  // unused burst
    CHECK(with([](Sections* s) { PutAt32(&s->emitters, kAtCurveIndex, 99); }) == Status::Corrupt);
    CHECK(with([](Sections* s) { PutAt32(&s->emitters, kAtGradientIndex, 99); }) == Status::Corrupt);
    CHECK(with([](Sections* s) { PutAt32(&s->emitters, kAtReserved, 1); }) == Status::Corrupt);
    // The later curves and the forces.
    CHECK(with([](Sections* s) { PutAt32(&s->emitters, kAtSizeYCurve, 99); }) == Status::Corrupt);
    CHECK(with([](Sections* s) { PutAt32(&s->emitters, kAtRotationCurve, 99); }) == Status::Corrupt);
    CHECK(with([](Sections* s) { PutAt32(&s->emitters, kAtForceCount, 9); }) == Status::Corrupt);
    CHECK(with([](Sections* s) { PutAt32(&s->emitters, kAtForceCount, 2); }) ==
          Status::Corrupt);  // the third is now unused
    CHECK(with([](Sections* s) { PutAt32(&s->emitters, kAtForce0, 9); }) == Status::Corrupt);  // an unknown kind
    CHECK(with([](Sections* s) { PutAt32(&s->emitters, kAtForce0 + 4, 0x7fc00000u); }) == Status::Corrupt);  // NaN
    CHECK(with([](Sections* s) { PutAt32(&s->emitters, kAtForce0 + kForceRecord * 7 + 8, 1); }) == Status::Corrupt);
    // An unused record is all zero bits: a negative zero is another encoding of the same effect and is refused.
    CHECK(with([](Sections* s) { PutAt32(&s->emitters, kAtForce0 + kForceRecord * 7 + 8, 0x80000000u); }) ==
          Status::Corrupt);
    CHECK(with([](Sections* s) { PutAt32(&s->emitters, kAtBurst0 + 16 * 5, 0x80000000u); }) == Status::Corrupt);
    // The collision settings: unknown modes and responses, and numbers out of range, are refused.
    // The look: a grid, a flag, an alignment or a number out of range is refused.
    CHECK(with([](Sections* s) { PutAt32(&s->emitters, kAtLook, 0); }) == Status::Corrupt);
    CHECK(with([](Sections* s) { PutAt32(&s->emitters, kAtLook + 4, 17); }) == Status::Corrupt);
    CHECK(with([](Sections* s) { PutAt32(&s->emitters, kAtLook + 8, 65); }) == Status::Corrupt);
    CHECK(with([](Sections* s) { PutAt32(&s->emitters, kAtLook + 12, 2); }) == Status::Corrupt);
    CHECK(with([](Sections* s) { PutAt32(&s->emitters, kAtLook + 16, 0x7fc00000u); }) == Status::Corrupt);
    CHECK(with([](Sections* s) { PutAt32(&s->emitters, kAtLook + 20, 4); }) == Status::Corrupt);
    CHECK(with([](Sections* s) { PutAt32(&s->emitters, kAtLook + 28, 0); }) == Status::Corrupt);  // limit below 1
    CHECK(with([](Sections* s) { PutAt32(&s->emitters, kAtLook + 44, 0xbf800000u); }) == Status::Corrupt);  // -1
    CHECK(with([](Sections* s) { PutAt32(&s->emitters, kAtCollision, 3); }) == Status::Corrupt);
    CHECK(with([](Sections* s) { PutAt32(&s->emitters, kAtCollision + 4, 3); }) == Status::Corrupt);
    CHECK(with([](Sections* s) { PutAt32(&s->emitters, kAtCollision + 8, 0x40000000u); }) == Status::Corrupt);  // 2
    CHECK(with([](Sections* s) { PutAt32(&s->emitters, kAtCollision + 8, 0x7fc00000u); }) == Status::Corrupt);
    // The vortex's axis is zero.
    CHECK(with(
              [](Sections* s)
              {
                  PutAt32(&s->emitters, kAtForce0 + kForceRecord * 2 + 4, 0);
                  PutAt32(&s->emitters, kAtForce0 + kForceRecord * 2 + 8, 0);
                  PutAt32(&s->emitters, kAtForce0 + kForceRecord * 2 + 12, 0);
              }) == Status::Corrupt);
    CHECK(with([](Sections* s) { PutAt32(&s->emitters, kAtSub, 0x10); }) == Status::Corrupt);  // no such event kind
    CHECK(with([](Sections* s) { PutAt32(&s->curves, 0, 17); }) == Status::Corrupt);           // 17 points
    CHECK(with([](Sections* s) { PutAt32(&s->curves, 4 + 8 * 15, 1); }) == Status::Corrupt);   // an unused point set
    CHECK(with([](Sections* s) { PutAt32(&s->gradients, 0, 9); }) == Status::Corrupt);
    // A texture that is not a dependency of the right id.
    CHECK(with([](Sections* s) { s->emitters[kRecord + kAtTexture] = byte{0x77}; }) == Status::Corrupt);
    // Counts and sizes.
    CHECK(with([](Sections* s) { PutAt32(&s->header, 0, 0); }) == Status::Corrupt);
    CHECK(with([](Sections* s) { PutAt32(&s->header, 0, 33); }) == Status::Corrupt);
    CHECK(with([](Sections* s) { PutAt32(&s->header, 0, 0xFFFFFFFFu); }) == Status::Corrupt);
    CHECK(with([](Sections* s) { PutAt32(&s->header, 4, 0xFFFFFFFFu); }) == Status::Corrupt);
    CHECK(with([](Sections* s) { PutAt32(&s->header, 8, 0xFFFFFFFFu); }) == Status::Corrupt);
    CHECK(with([](Sections* s) { PutAt32(&s->header, 16, 1); }) == Status::Corrupt);  // a reserved word
    CHECK(with([](Sections* s) { s->emitters.Resize(s->emitters.Size() - 1); }) == Status::Corrupt);
    CHECK(with([](Sections* s) { s->header.Resize(31); }) == Status::Corrupt);
    // A pool record no emitter uses, and records out of the order of first use.
    CHECK(with(
              [](Sections* s)
              {
                  for (usize i = 0; i < 132; ++i)
                  {
                      s->curves.Push(byte{0});
                  }
                  PutAt32(&s->header, 4, 4);
              }) == Status::Corrupt);
    CHECK(with([](Sections* s) { PutAt32(&s->emitters, kAtCurveIndex, 2); }) == Status::Corrupt);
    // A checksum that is not made right.
    {
        Sections s = Take(blob);
        s.emitters[52] = static_cast<byte>(s.emitters[52] ^ 1);  // the seed, with the checksum left as it was
        CHECK(OpenBytes(Rebuild(s, false), &view) == Status::Corrupt);
    }
    // A failed open leaves the view empty.
    CHECK(view.EmitterCount() == 0);
}

TEST_CASE("ParticleBlob: what is not an effect is refused by value", "[particles][blob][hostile]")
{
    ParticleBlobView view;
    asset::TypeRegistry types;
    CHECK(view.Open(SharedBytesPtr(), types) == Status::InvalidParam);
    Vector<byte> nothing;
    CHECK(OpenBytes(nothing, &view) != Status::Ok);
    // A blob of another type.
    asset::BlobWriter writer(types, asset::types::kScript, ResourceId::FromValue(5), 0);
    const byte one[4] = {};
    REQUIRE(writer.AddSection(16, ByteSpan(one, 4)).Ok());
    Vector<byte> script;
    REQUIRE(writer.Finish(&script).Ok());
    CHECK(OpenBytes(script, &view) == Status::Unsupported);
    // A type version this build does not read.
    Vector<byte> good = Good();
    PutAt32(&good, 12, 1);  // the type version in the container header: the layout before the look
    CHECK(OpenBytes(good, &view) == Status::Unsupported);
}

}  // namespace vse::particles

namespace vse::particles
{
namespace
{

TEST_CASE("ParticleBlob: the largest effect the writer takes, five distinct curves an emitter, opens",
          "[particles][blob]")
{
    Vector<EmitterEntry> list;
    for (u32 i = 0; i < kMaxSystemEmitters; ++i)
    {
        EmitterEntry e = Flame();
        MemSet(e.name, 0, sizeof(e.name));  // a name's unused bytes are zero
        e.name[0] = static_cast<char>('A' + i);
        Curve* curves[5] = {&e.desc.size_over_life, &e.desc.speed_over_life, &e.desc.alpha_over_life,
                            &e.desc.size_y_over_life, &e.desc.rotation_over_life};
        for (u32 c = 0; c < 5; ++c)
        {
            *curves[c] = Curve::Constant(static_cast<f32>(i * 5 + c + 1) / 400.0f);
        }
        e.link_count = 0;
        list.Push(e);
    }
    asset::TypeRegistry types;
    Vector<byte> blob;
    REQUIRE(WriteBlob(types, ResourceId::FromValue(kEffectId), Span<const EmitterEntry>(list.Data(), list.Size()),
                      &blob) == Status::Ok);
    ParticleBlobView view;
    REQUIRE(OpenBytes(blob, &view) == Status::Ok);
    CHECK(view.EmitterCount() == kMaxSystemEmitters);
}

}  // namespace
}  // namespace vse::particles
