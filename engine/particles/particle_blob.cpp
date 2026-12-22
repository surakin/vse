#include "particles/particle_blob.h"

#include "asset/blob.h"
#include "cstr/cstr.h"
#include "cstr/mem_ops.h"
#include "lang/scalar.h"
#include "lang/utility.h"
#include "log/assert.h"

namespace vse::particles
{

namespace
{

constexpr u32 kSectionHeader = 16;
constexpr u32 kSectionEmitters = 17;
constexpr u32 kSectionCurves = 18;
constexpr u32 kSectionGradients = 19;
constexpr usize kHeaderBytes = 32;
constexpr usize kForceBytes = 48;
constexpr usize kLookBytes = 56;
constexpr usize kTrailBytes = 8;
constexpr usize kLinkBytes = 24;
constexpr usize kEmitterBytes = 456 + 12 + kForceBytes * kMaxForces + 24 + kLookBytes + kTrailBytes +
                                kLinkBytes * kMaxSubEmitterLinks;
constexpr usize kCurveBytes = 4 + kMaxCurvePoints * 8;
constexpr u32 kCurvesPerEmitter = 5;  // size, speed, alpha, height and rotation over the life
constexpr usize kGradientBytes = 4 + kMaxGradientStops * 20;
constexpr u8 kFlagLooping = 1;
constexpr u8 kFlagPrewarm = 2;
constexpr u8 kFlagSurface = 4;
constexpr u8 kFlagLit = 8;

void Put32(Vector<byte>* v, u32 x)
{
    v->Push(static_cast<byte>(x & 0xFF));
    v->Push(static_cast<byte>((x >> 8) & 0xFF));
    v->Push(static_cast<byte>((x >> 16) & 0xFF));
    v->Push(static_cast<byte>((x >> 24) & 0xFF));
}

void Put64(Vector<byte>* v, u64 x)
{
    Put32(v, static_cast<u32>(x & 0xFFFFFFFFu));
    Put32(v, static_cast<u32>(x >> 32));
}

void PutF(Vector<byte>* v, f32 f)
{
    u32 bits = 0;
    MemCopy(&bits, &f, sizeof(bits));
    Put32(v, bits);
}

u32 Checksum(ByteSpan a, ByteSpan b, ByteSpan c)
{
    u32 h = 2166136261u;
    const ByteSpan parts[3] = {a, b, c};
    for (const ByteSpan& part : parts)
    {
        for (usize i = 0; i < part.Size(); ++i)
        {
            h = (h ^ part.Data()[i]) * 16777619u;
        }
    }
    return h;
}

bool NegativeZero(f32 f)
{
    u32 bits = 0;
    MemCopy(&bits, &f, sizeof(bits));
    return bits == 0x80000000u;
}

f32 BitsToFloat(u32 bits)
{
    f32 f = 0.0f;
    MemCopy(&f, &bits, sizeof(f));
    return f;
}

// Reads little-endian values from a bounded record; a read past the end sets `bad` and returns zero.
class Cursor
{
public:
    Cursor(const byte* data, usize size) : data_(data), size_(size) {}

    u32 U32()
    {
        if (size_ - at_ < 4)
        {
            bad_ = true;
            return 0;
        }
        const byte* p = data_ + at_;
        at_ += 4;
        return static_cast<u32>(p[0]) | (static_cast<u32>(p[1]) << 8) | (static_cast<u32>(p[2]) << 16) |
               (static_cast<u32>(p[3]) << 24);
    }
    u64 U64()
    {
        const u64 lo = U32();
        const u64 hi = U32();
        return lo | (hi << 32);
    }
    f32 F()
    {
        const u32 bits = U32();
        f32 f = 0.0f;
        MemCopy(&f, &bits, sizeof(f));
        return f;
    }
    u8 U8()
    {
        if (size_ - at_ < 1)
        {
            bad_ = true;
            return 0;
        }
        return data_[at_++];
    }
    const byte* Take(usize n)
    {
        if (size_ - at_ < n)
        {
            bad_ = true;
            return nullptr;
        }
        const byte* p = data_ + at_;
        at_ += n;
        return p;
    }
    bool Bad() const { return bad_; }

private:
    const byte* data_;
    usize size_;
    usize at_ = 0;
    bool bad_ = false;
};

bool NameOk(const char (&name)[kMaxEmitterNameLength + 1])
{
    usize length = 0;
    while (length <= kMaxEmitterNameLength && name[length] != 0)
    {
        if (name[length] < 0x21 || name[length] > 0x7E)
        {
            return false;
        }
        ++length;
    }
    if (length == 0 || length > kMaxEmitterNameLength)
    {
        return false;
    }
    for (usize i = length; i <= kMaxEmitterNameLength; ++i)
    {
        if (name[i] != 0)
        {
            return false;
        }
    }
    return true;
}

bool SameName(const char (&a)[kMaxEmitterNameLength + 1], const char (&b)[kMaxEmitterNameLength + 1])
{
    return MemCompare(a, b, sizeof(a)) == 0;
}

bool OffsetOk(const Vec3& v)
{
    return IsFinite(v.x) && IsFinite(v.y) && IsFinite(v.z) && Abs(v.x) <= kMaxMetres && Abs(v.y) <= kMaxMetres &&
           Abs(v.z) <= kMaxMetres;
}

void EncodeCurve(const Curve& c, Vector<byte>* out)
{
    Put32(out, c.count);
    for (u32 i = 0; i < kMaxCurvePoints; ++i)
    {
        PutF(out, i < c.count ? c.points[i].t : 0.0f);
        PutF(out, i < c.count ? c.points[i].value : 0.0f);
    }
}

void EncodeGradient(const Gradient& g, Vector<byte>* out)
{
    Put32(out, g.count);
    for (u32 i = 0; i < kMaxGradientStops; ++i)
    {
        const bool used = i < g.count;
        PutF(out, used ? g.stops[i].t : 0.0f);
        PutF(out, used ? g.stops[i].colour.r : 0.0f);
        PutF(out, used ? g.stops[i].colour.g : 0.0f);
        PutF(out, used ? g.stops[i].colour.b : 0.0f);
        PutF(out, used ? g.stops[i].colour.a : 0.0f);
    }
}

// Adds a record to a pool unless an equal one is there; returns its index.
u32 PoolIndex(Vector<byte>* pool, usize record_bytes, const Vector<byte>& record)
{
    const usize count = pool->Size() / record_bytes;
    for (usize i = 0; i < count; ++i)
    {
        if (MemCompare(pool->Data() + i * record_bytes, record.Data(), record_bytes) == 0)
        {
            return static_cast<u32>(i);
        }
    }
    for (usize i = 0; i < record.Size(); ++i)
    {
        pool->Push(record[i]);
    }
    return static_cast<u32>(count);
}

Status FromAsset(const asset::Status& s)
{
    if (s.Ok())
    {
        return Status::Ok;
    }
    return (s.Code() == asset::ErrorCode::UnsupportedVersion || s.Code() == asset::ErrorCode::TypeMismatch)
               ? Status::Unsupported
               : Status::Corrupt;
}

bool AddDependency(asset::BlobWriter* writer, const asset::TypeRegistry& types, Vector<asset::Dependency>* seen,
                   asset::ResourceId id, asset::ResourceType type, u32 role)
{
    if (id.IsNone())
    {
        return true;
    }
    for (const asset::Dependency& d : *seen)
    {
        if (d.id == id)
        {
            return d.type == type;  // the same id with two types cannot both be right
        }
    }
    asset::TypeInfo info;
    if (!types.Find(type, &info))
    {
        return false;
    }
    asset::Dependency d;
    d.id = id;
    d.type = type;
    d.type_version = info.current_version;
    d.role = role;
    seen->Push(d);
    writer->AddDependency(d);
    return true;
}

}  // namespace

Status WriteBlob(const asset::TypeRegistry& types, asset::ResourceId id, Span<const EmitterEntry> emitters,
                 Vector<byte>* out, u32 target)
{
    out->Clear();
    if (id.IsNone() || emitters.Size() == 0 || emitters.Size() > kMaxSystemEmitters)
    {
        return Status::InvalidParam;
    }
    for (usize i = 0; i < emitters.Size(); ++i)
    {
        const EmitterEntry& e = emitters[i];
        if (!NameOk(e.name) || !OffsetOk(e.offset) || static_cast<u32>(e.blend) > 2 ||
            e.look.Validate() != Status::Ok || (e.desc.trail.points != 0 && !e.mesh.IsNone()) || e.texture == id ||
            e.mesh == id || e.desc.Validate() != Status::Ok)
        {
            return Status::InvalidParam;
        }
        for (usize k = 0; k < i; ++k)
        {
            if (SameName(emitters[k].name, e.name))
            {
                return Status::InvalidParam;
            }
        }
    }
    if (!ValidateSubEmitters(emitters))
    {
        return Status::InvalidParam;
    }
    asset::BlobWriter writer(types, asset::types::kParticles, id, target);
    Vector<asset::Dependency> seen;
    Vector<byte> table;
    Vector<byte> curves;
    Vector<byte> gradients;
    for (const EmitterEntry& e : emitters)
    {
        const EmitterDesc& d = e.desc;
        if (!AddDependency(&writer, types, &seen, e.texture, asset::types::kTexture, kRoleTexture) ||
            !AddDependency(&writer, types, &seen, e.mesh, asset::types::kMesh, kRoleMesh))
        {
            return Status::InvalidParam;
        }
        for (usize k = 0; k <= kMaxEmitterNameLength; ++k)
        {
            table.Push(static_cast<byte>(e.name[k]));
        }
        PutF(&table, e.offset.x);
        PutF(&table, e.offset.y);
        PutF(&table, e.offset.z);
        Put64(&table, e.texture.Value());
        Put64(&table, e.mesh.Value());
        table.Push(static_cast<byte>(e.blend));
        table.Push(static_cast<byte>((d.spawn.looping ? kFlagLooping : 0) | (d.spawn.prewarm ? kFlagPrewarm : 0) |
                                     (d.shape.surface_only ? kFlagSurface : 0) | (e.look.lit ? kFlagLit : 0)));
        table.Push(static_cast<byte>(d.space));
        table.Push(static_cast<byte>(d.shape.kind));
        Put32(&table, d.capacity);
        Put32(&table, d.seed);
        PutF(&table, d.lifetime.min);
        PutF(&table, d.lifetime.max);
        PutF(&table, d.speed.min);
        PutF(&table, d.speed.max);
        PutF(&table, d.spread);
        PutF(&table, d.angular_velocity.min);
        PutF(&table, d.angular_velocity.max);
        PutF(&table, d.size.min);
        PutF(&table, d.size.max);
        PutF(&table, d.start_rotation.min);
        PutF(&table, d.start_rotation.max);
        for (const ParticleColour* c : {&d.colour_min, &d.colour_max})
        {
            PutF(&table, c->r);
            PutF(&table, c->g);
            PutF(&table, c->b);
            PutF(&table, c->a);
        }
        PutF(&table, d.inherit_velocity);
        PutF(&table, d.spawn.rate);
        PutF(&table, d.spawn.duration);
        PutF(&table, d.spawn.start_delay);
        Put32(&table, d.spawn.burst_count);
        for (u32 b = 0; b < kMaxBursts; ++b)
        {
            const bool used = b < d.spawn.burst_count;
            PutF(&table, used ? d.spawn.bursts[b].time : 0.0f);
            Put32(&table, used ? d.spawn.bursts[b].count : 0);
            PutF(&table, used ? d.spawn.bursts[b].interval : 0.0f);
            Put32(&table, used ? d.spawn.bursts[b].repeats : 0);
        }
        PutF(&table, d.shape.extent.x);
        PutF(&table, d.shape.extent.y);
        PutF(&table, d.shape.extent.z);
        PutF(&table, d.shape.radius);
        PutF(&table, d.shape.angle);
        PutF(&table, d.shape.arc);
        for (const Curve* c : {&d.size_over_life, &d.speed_over_life, &d.alpha_over_life})
        {
            Vector<byte> record;
            EncodeCurve(*c, &record);
            Put32(&table, PoolIndex(&curves, kCurveBytes, record));
        }
        Vector<byte> grad;
        EncodeGradient(d.colour_over_life, &grad);
        Put32(&table, PoolIndex(&gradients, kGradientBytes, grad));
        Put32(&table, e.events);
        Put32(&table, e.link_count);
        // The two later curves, then the forces; the unused force records are zero.
        for (const Curve* c : {&d.size_y_over_life, &d.rotation_over_life})
        {
            Vector<byte> record;
            EncodeCurve(*c, &record);
            Put32(&table, PoolIndex(&curves, kCurveBytes, record));
        }
        Put32(&table, d.force_count);
        for (u32 k = 0; k < kMaxForces; ++k)
        {
            const bool used = k < d.force_count;
            const ForceDesc f = used ? d.forces[k] : ForceDesc();
            Put32(&table, used ? static_cast<u32>(f.kind) : 0u);
            PutF(&table, used ? f.vector.x : 0.0f);
            PutF(&table, used ? f.vector.y : 0.0f);
            PutF(&table, used ? f.vector.z : 0.0f);
            PutF(&table, used ? f.origin.x : 0.0f);
            PutF(&table, used ? f.origin.y : 0.0f);
            PutF(&table, used ? f.origin.z : 0.0f);
            PutF(&table, used ? f.strength : 0.0f);
            PutF(&table, used ? f.quadratic : 0.0f);
            PutF(&table, used ? f.radius : 0.0f);
            PutF(&table, used ? f.rate : 0.0f);
            PutF(&table, used ? f.frequency : 0.0f);
        }
        Put32(&table, static_cast<u32>(d.collision.mode));
        Put32(&table, static_cast<u32>(d.collision.response));
        PutF(&table, d.collision.restitution);
        PutF(&table, d.collision.friction);
        PutF(&table, d.collision.radius);
        PutF(&table, d.collision.lifetime_loss);
        Put32(&table, e.look.flipbook.columns);
        Put32(&table, e.look.flipbook.rows);
        Put32(&table, e.look.flipbook.cycles);
        Put32(&table, e.look.flipbook.blend ? 1u : 0u);
        PutF(&table, e.look.soft_distance);
        Put32(&table, static_cast<u32>(e.look.alignment));
        PutF(&table, e.look.stretch);
        PutF(&table, e.look.stretch_limit);
        PutF(&table, e.look.tint.x);
        PutF(&table, e.look.tint.y);
        PutF(&table, e.look.tint.z);
        PutF(&table, e.look.intensity);
        PutF(&table, e.look.trail_tail_width);
        PutF(&table, e.look.trail_tail_alpha);
        Put32(&table, d.trail.points);
        PutF(&table, d.trail.step);
        for (u32 k = 0; k < kMaxSubEmitterLinks; ++k)
        {
            const bool used = k < e.link_count;
            const SubEmitterLink& link = e.links[k];
            Put32(&table, used ? static_cast<u32>(link.kind) : 0);
            Put32(&table, used ? link.emitter : 0);
            Put32(&table, used ? link.count : 0);
            PutF(&table, used ? link.probability : 0.0f);
            PutF(&table, used ? link.inherit : 0.0f);
            Put32(&table, used && link.inherit_colour ? 1 : 0);
        }
    }
    ENGINE_ASSERT(table.Size() == kEmitterBytes * emitters.Size(), "an emitter record has the size the layout says");
    Vector<byte> header;
    Put32(&header, static_cast<u32>(emitters.Size()));
    Put32(&header, static_cast<u32>(curves.Size() / kCurveBytes));
    Put32(&header, static_cast<u32>(gradients.Size() / kGradientBytes));
    Put32(&header, Checksum(ByteSpan(table.Data(), table.Size()), ByteSpan(curves.Data(), curves.Size()),
                            ByteSpan(gradients.Data(), gradients.Size())));
    for (u32 k = 0; k < 4; ++k)
    {
        Put32(&header, 0);
    }
    asset::Status s = writer.AddSection(kSectionHeader, ByteSpan(header.Data(), header.Size()));
    if (s.Ok())
    {
        s = writer.AddSection(kSectionEmitters, ByteSpan(table.Data(), table.Size()));
    }
    if (s.Ok())
    {
        s = writer.AddSection(kSectionCurves, ByteSpan(curves.Data(), curves.Size()));
    }
    if (s.Ok())
    {
        s = writer.AddSection(kSectionGradients, ByteSpan(gradients.Data(), gradients.Size()));
    }
    if (s.Ok())
    {
        s = writer.Finish(out);
    }
    if (!s.Ok())
    {
        out->Clear();
        return (s.Code() == asset::ErrorCode::TooLarge || s.Code() == asset::ErrorCode::LimitExceeded)
                   ? Status::Budget
                   : Status::InvalidParam;
    }
    return Status::Ok;
}

namespace
{

// Reads a pool record into a curve; false for a record that is not as the layout says.
bool DecodeCurve(const byte* record, Curve* out)
{
    Cursor c(record, kCurveBytes);
    const u32 count = c.U32();
    if (count > kMaxCurvePoints)
    {
        return false;
    }
    *out = Curve();
    for (u32 i = 0; i < kMaxCurvePoints; ++i)
    {
        const f32 t = c.F();
        const f32 value = c.F();
        if (i < count)
        {
            out->points[i].t = t;
            out->points[i].value = value;
        }
        else if (t != 0.0f || value != 0.0f || IsNaN(t) || IsNaN(value))
        {
            return false;
        }
    }
    out->count = count;
    return out->Validate() == Status::Ok;
}

bool DecodeGradient(const byte* record, Gradient* out)
{
    Cursor c(record, kGradientBytes);
    const u32 count = c.U32();
    if (count > kMaxGradientStops)
    {
        return false;
    }
    *out = Gradient();
    for (u32 i = 0; i < kMaxGradientStops; ++i)
    {
        const f32 v[5] = {c.F(), c.F(), c.F(), c.F(), c.F()};
        if (i < count)
        {
            out->stops[i].t = v[0];
            out->stops[i].colour = ParticleColour{v[1], v[2], v[3], v[4]};
        }
        else
        {
            for (f32 x : v)
            {
                if (x != 0.0f || IsNaN(x))
                {
                    return false;
                }
            }
        }
    }
    out->count = count;
    return out->Validate() == Status::Ok;
}

}  // namespace

Status ParticleBlobView::Open(const SharedBytesPtr& bytes, const asset::TypeRegistry& types)
{
    *this = ParticleBlobView();
    if (!bytes)
    {
        return Status::InvalidParam;
    }
    asset::BlobReader blob;
    Status st = FromAsset(blob.Open(bytes->Bytes(), types));
    if (st != Status::Ok)
    {
        return st;
    }
    if (blob.Type() != asset::types::kParticles)
    {
        return Status::Unsupported;
    }
    ByteSpan head;
    ByteSpan table;
    ByteSpan curve_pool;
    ByteSpan gradient_pool;
    if (!blob.FindSection(kSectionHeader, &head) || head.Size() != kHeaderBytes ||
        !blob.FindSection(kSectionEmitters, &table) || !blob.FindSection(kSectionCurves, &curve_pool) ||
        !blob.FindSection(kSectionGradients, &gradient_pool))
    {
        return Status::Corrupt;
    }
    Cursor h(head.Data(), head.Size());
    const u32 emitter_count = h.U32();
    const u32 curve_count = h.U32();
    const u32 gradient_count = h.U32();
    const u32 checksum = h.U32();
    for (u32 k = 0; k < 4; ++k)
    {
        if (h.U32() != 0)
        {
            return Status::Corrupt;
        }
    }
    // The counts are bounded before they size anything; the sections' sizes must match them exactly.
    if (emitter_count == 0 || emitter_count > kMaxSystemEmitters ||
        curve_count > kCurvesPerEmitter * kMaxSystemEmitters || gradient_count > kMaxSystemEmitters ||
        table.Size() != kEmitterBytes * emitter_count || curve_pool.Size() != kCurveBytes * curve_count ||
        gradient_pool.Size() != kGradientBytes * gradient_count ||
        Checksum(table, curve_pool, gradient_pool) != checksum)
    {
        return Status::Corrupt;
    }
    Vector<Curve> curves;
    for (u32 i = 0; i < curve_count; ++i)
    {
        Curve c;
        if (!DecodeCurve(curve_pool.Data() + i * kCurveBytes, &c))
        {
            return Status::Corrupt;
        }
        curves.Push(c);
    }
    Vector<Gradient> gradients;
    for (u32 i = 0; i < gradient_count; ++i)
    {
        Gradient g;
        if (!DecodeGradient(gradient_pool.Data() + i * kGradientBytes, &g))
        {
            return Status::Corrupt;
        }
        gradients.Push(g);
    }
    Vector<EmitterEntry> entries;
    // The pools are in the order of first use and every record is used, as the writer lays them out.
    u32 curves_used = 0;
    u32 gradients_used = 0;
    for (u32 n = 0; n < emitter_count; ++n)
    {
        Cursor c(table.Data() + n * kEmitterBytes, kEmitterBytes);
        EmitterEntry e;
        const byte* name = c.Take(kMaxEmitterNameLength + 1);
        if (name == nullptr)
        {
            return Status::Corrupt;
        }
        MemCopy(e.name, name, kMaxEmitterNameLength + 1);
        if (!NameOk(e.name))
        {
            return Status::Corrupt;
        }
        for (u32 k = 0; k < n; ++k)
        {
            if (SameName(entries[k].name, e.name))
            {
                return Status::Corrupt;
            }
        }
        e.offset.x = c.F();
        e.offset.y = c.F();
        e.offset.z = c.F();
        e.texture = asset::ResourceId::FromValue(c.U64());
        e.mesh = asset::ResourceId::FromValue(c.U64());
        const u8 blend = c.U8();
        const u8 flags = c.U8();
        const u8 space = c.U8();
        const u8 shape = c.U8();
        if (blend > 2 || (flags & ~(kFlagLooping | kFlagPrewarm | kFlagSurface | kFlagLit)) != 0 || space > 1 ||
            shape > 7 || !OffsetOk(e.offset) || e.texture == blob.Id() || e.mesh == blob.Id())
        {
            return Status::Corrupt;
        }
        e.blend = static_cast<BlendMode>(blend);
        EmitterDesc& d = e.desc;
        d.spawn.looping = (flags & kFlagLooping) != 0;
        d.spawn.prewarm = (flags & kFlagPrewarm) != 0;
        d.shape.surface_only = (flags & kFlagSurface) != 0;
        e.look.lit = (flags & kFlagLit) != 0;
        d.space = static_cast<SimulationSpace>(space);
        d.shape.kind = static_cast<ShapeKind>(shape);
        d.capacity = c.U32();
        d.seed = c.U32();
        d.lifetime.min = c.F();
        d.lifetime.max = c.F();
        d.speed.min = c.F();
        d.speed.max = c.F();
        d.spread = c.F();
        d.angular_velocity.min = c.F();
        d.angular_velocity.max = c.F();
        d.size.min = c.F();
        d.size.max = c.F();
        d.start_rotation.min = c.F();
        d.start_rotation.max = c.F();
        for (ParticleColour* col : {&d.colour_min, &d.colour_max})
        {
            col->r = c.F();
            col->g = c.F();
            col->b = c.F();
            col->a = c.F();
        }
        d.inherit_velocity = c.F();
        d.spawn.rate = c.F();
        d.spawn.duration = c.F();
        d.spawn.start_delay = c.F();
        d.spawn.burst_count = c.U32();
        if (d.spawn.burst_count > kMaxBursts)
        {
            return Status::Corrupt;
        }
        for (u32 b = 0; b < kMaxBursts; ++b)
        {
            const u32 time_bits = c.U32();
            const u32 count = c.U32();
            const u32 interval_bits = c.U32();
            const u32 repeats = c.U32();
            if (b < d.spawn.burst_count)
            {
                d.spawn.bursts[b].time = BitsToFloat(time_bits);
                d.spawn.bursts[b].count = count;
                d.spawn.bursts[b].interval = BitsToFloat(interval_bits);
                d.spawn.bursts[b].repeats = repeats;
            }
            else if (time_bits != 0 || count != 0 || interval_bits != 0 || repeats != 0)
            {
                return Status::Corrupt;  // an unused record is all zero bits, a negative zero included
            }
        }
        d.shape.extent.x = c.F();
        d.shape.extent.y = c.F();
        d.shape.extent.z = c.F();
        d.shape.radius = c.F();
        d.shape.angle = c.F();
        d.shape.arc = c.F();
        Curve* targets[3] = {&d.size_over_life, &d.speed_over_life, &d.alpha_over_life};
        for (Curve* target : targets)
        {
            const u32 index = c.U32();
            if (index >= curve_count || index > curves_used)
            {
                return Status::Corrupt;
            }
            curves_used += index == curves_used ? 1 : 0;
            *target = curves[index];
        }
        const u32 gradient = c.U32();
        if (gradient >= gradient_count || gradient > gradients_used)
        {
            return Status::Corrupt;
        }
        gradients_used += gradient == gradients_used ? 1 : 0;
        d.colour_over_life = gradients[gradient];
        const u32 events = c.U32();
        e.link_count = c.U32();
        if (c.Bad() || events > kAllParticleEvents || e.link_count > kMaxSubEmitterLinks)
        {
            return Status::Corrupt;
        }
        e.events = static_cast<u8>(events);
        Curve* later[2] = {&d.size_y_over_life, &d.rotation_over_life};
        for (Curve* target : later)
        {
            const u32 index = c.U32();
            if (index >= curve_count || index > curves_used)
            {
                return Status::Corrupt;
            }
            curves_used += index == curves_used ? 1 : 0;
            *target = curves[index];
        }
        d.force_count = c.U32();
        if (d.force_count > kMaxForces)
        {
            return Status::Corrupt;
        }
        for (u32 k = 0; k < kMaxForces; ++k)
        {
            const u32 kind = c.U32();
            u32 bits[11];
            f32 v[11];
            for (u32 i = 0; i < 11; ++i)
            {
                bits[i] = c.U32();
                v[i] = BitsToFloat(bits[i]);
            }
            if (k < d.force_count)
            {
                ForceDesc& f = d.forces[k];
                f.kind = static_cast<ForceKind>(kind > 255 ? 255 : kind);
                f.vector = Vec3(v[0], v[1], v[2]);
                f.origin = Vec3(v[3], v[4], v[5]);
                f.strength = v[6];
                f.quadratic = v[7];
                f.radius = v[8];
                f.rate = v[9];
                f.frequency = v[10];
            }
            else
            {
                bool zero = kind == 0;
                for (const u32 x : bits)
                {
                    zero = zero && x == 0;
                }
                if (!zero)
                {
                    return Status::Corrupt;
                }
            }
        }
        const u32 collide_mode = c.U32();
        const u32 collide_response = c.U32();
        if (collide_mode > 2 || collide_response > 2)
        {
            return Status::Corrupt;
        }
        d.collision.mode = static_cast<CollisionMode>(collide_mode);
        d.collision.response = static_cast<CollisionResponse>(collide_response);
        d.collision.restitution = c.F();
        d.collision.friction = c.F();
        d.collision.radius = c.F();
        d.collision.lifetime_loss = c.F();
        e.look.flipbook.columns = c.U32();
        e.look.flipbook.rows = c.U32();
        e.look.flipbook.cycles = c.U32();
        const u32 flip_blend = c.U32();
        e.look.soft_distance = c.F();
        const u32 alignment = c.U32();
        e.look.stretch = c.F();
        e.look.stretch_limit = c.F();
        e.look.tint.x = c.F();
        e.look.tint.y = c.F();
        e.look.tint.z = c.F();
        e.look.intensity = c.F();
        e.look.trail_tail_width = c.F();
        e.look.trail_tail_alpha = c.F();
        d.trail.points = c.U32();
        d.trail.step = c.F();
        for (u32 k = 0; k < kMaxSubEmitterLinks; ++k)
        {
            const u32 kind = c.U32();
            const u32 child = c.U32();
            const u32 count = c.U32();
            const f32 probability = c.F();
            const f32 inherit = c.F();
            const u32 colour = c.U32();
            if (k < e.link_count)
            {
                if (kind > static_cast<u32>(ParticleEventKind::Finished) || colour > 1)
                {
                    return Status::Corrupt;
                }
                e.links[k] = {static_cast<ParticleEventKind>(kind), child, count, probability, inherit, colour == 1};
            }
            else if (kind != 0 || child != 0 || count != 0 || probability != 0.0f || inherit != 0.0f || colour != 0 ||
                     NegativeZero(probability) || NegativeZero(inherit))
            {
                return Status::Corrupt;  // another encoding of the same effect
            }
        }
        if (d.trail.points != 0 && !e.mesh.IsNone())
        {
            return Status::Corrupt;  // a trail replaces the quad: there is no mesh to draw with it
        }
        if (flip_blend > 1 || alignment > static_cast<u32>(ParticleAlignment::Velocity))
        {
            return Status::Corrupt;
        }
        e.look.flipbook.blend = flip_blend == 1;
        e.look.alignment = static_cast<ParticleAlignment>(alignment);
        if (c.Bad() || e.look.Validate() != Status::Ok)
        {
            return Status::Corrupt;
        }
        if (d.Validate() != Status::Ok)
        {
            return Status::Corrupt;
        }
        entries.Push(e);
    }
    if (curves_used != curve_count || gradients_used != gradient_count ||
        !ValidateSubEmitters(Span<const EmitterEntry>(entries.Data(), entries.Size())))
    {
        return Status::Corrupt;
    }
    // Every texture and mesh an emitter names is a declared dependency of the right type, and every dependency is
    // named.
    usize named = 0;
    for (const EmitterEntry& e : entries)
    {
        for (u32 k = 0; k < 2; ++k)
        {
            const asset::ResourceId ref = k == 0 ? e.texture : e.mesh;
            if (ref.IsNone())
            {
                continue;
            }
            bool found = false;
            for (usize i = 0; i < blob.DependencyCount() && !found; ++i)
            {
                const asset::Dependency d = blob.DependencyAt(i);
                found = d.id == ref && d.type == (k == 0 ? asset::types::kTexture : asset::types::kMesh) &&
                        d.role == (k == 0 ? kRoleTexture : kRoleMesh);
            }
            if (!found)
            {
                return Status::Corrupt;
            }
        }
    }
    for (usize i = 0; i < blob.DependencyCount(); ++i)
    {
        const asset::Dependency d = blob.DependencyAt(i);
        bool used = false;
        for (const EmitterEntry& e : entries)
        {
            used = used || (d.role == kRoleTexture && e.texture == d.id) || (d.role == kRoleMesh && e.mesh == d.id);
        }
        named += used ? 1 : 0;
    }
    if (named != blob.DependencyCount())
    {
        return Status::Corrupt;
    }
    id_ = blob.Id();
    bytes_ = bytes;
    entries_ = Move(entries);
    curves_ = curve_count;
    gradients_ = gradient_count;
    return Status::Ok;
}

const EmitterEntry& ParticleBlobView::Emitter(u32 index) const
{
    ENGINE_ASSERT(index < entries_.Size(), "an emitter index is below EmitterCount");
    return entries_[index];
}

u32 ParticleBlobView::FindEmitter(StringView name) const
{
    for (usize i = 0; i < entries_.Size(); ++i)
    {
        if (StringView(entries_[i].name, CStrLength(entries_[i].name)) == name)
        {
            return static_cast<u32>(i);
        }
    }
    return kMaxSystemEmitters;
}

bool ValidateSubEmitters(Span<const EmitterEntry> emitters)
{
    const usize n = emitters.Size();
    Vector<u32> parent;
    for (usize i = 0; i < n; ++i)
    {
        parent.Push(0xFFFFFFFFu);
    }
    for (usize i = 0; i < n; ++i)
    {
        const EmitterEntry& e = emitters[i];
        if (e.events > kAllParticleEvents || e.link_count > kMaxSubEmitterLinks)
        {
            return false;
        }
        for (u32 k = 0; k < e.link_count; ++k)
        {
            const SubEmitterLink& link = e.links[k];
            if (!link.Valid() || link.emitter >= n || link.emitter == i || parent[link.emitter] != 0xFFFFFFFFu)
            {
                return false;
            }
            const SpawnDesc& spawn = emitters[link.emitter].desc.spawn;
            if (spawn.rate > 0.0f || spawn.burst_count != 0)
            {
                return false;
            }
            parent[link.emitter] = static_cast<u32>(i);
        }
    }
    // Walking up from any emitter ends within the depth; a cycle never does.
    for (usize i = 0; i < n; ++i)
    {
        u32 depth = 1;
        for (u32 at = parent[i]; at != 0xFFFFFFFFu; at = parent[at])
        {
            if (++depth > kMaxSubEmitterDepth)
            {
                return false;
            }
        }
    }
    return true;
}

}  // namespace vse::particles
