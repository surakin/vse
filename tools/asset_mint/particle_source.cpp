#include "particle_source.h"

#include "cstr/cstr.h"
#include "cstr/format.h"
#include "cstr/mem_ops.h"
#include "lang/status_try.h"
#include "source_text.h"

namespace vse::asset
{
namespace
{

Status ParticleFail(ParticleSourceError* error, u32 line, const char* message)
{
    error->line = line;
    FormatTo(error->message.Data(), error->message.Size(), "%s", message);
    return Status::Make(ErrorCode::Invalid, "the particle source is invalid");
}

// The keys that may appear once in a block, as bits of a mask.
enum ParticleKey : u32
{
    kCapacity,
    kSeed,
    kLifetime,
    kRate,
    kLoop,
    kDuration,
    kDelay,
    kPrewarm,
    kShape,
    kSpeed,
    kSpread,
    kSpin,
    kSize,
    kRotation,
    kColour,
    kSpace,
    kInherit,
    kOffset,
    kTexture,
    kMesh,
    kBlend,
    kCollide,
    kFlipbook,
    kSoft,
    kAlign,
    kStretch,
    kTint,
    kIntensity,
    kTrail,
    kLit,
};

struct ParticleKeyName
{
    const char* name;
    ParticleKey key;
};

constexpr ParticleKeyName kParticleKeys[] = {
    {"capacity", kCapacity}, {"seed", kSeed},         {"lifetime", kLifetime}, {"rate", kRate},
    {"loop", kLoop},         {"duration", kDuration}, {"delay", kDelay},       {"prewarm", kPrewarm},
    {"shape", kShape},       {"speed", kSpeed},       {"spread", kSpread},     {"spin", kSpin},
    {"size", kSize},         {"rotation", kRotation}, {"colour", kColour},     {"space", kSpace},
    {"inherit", kInherit},   {"offset", kOffset},     {"texture", kTexture},   {"mesh", kMesh},
    {"blend", kBlend},       {"collide", kCollide},   {"flipbook", kFlipbook}, {"soft", kSoft},
    {"align", kAlign},       {"stretch", kStretch},   {"tint", kTint},         {"intensity", kIntensity},
    {"trail", kTrail},       {"lit", kLit},
};

bool ParticleNum(StringView t, f32* out)
{
    return srctext::ParseFloat(t, out);
}

bool ParticleOnOff(StringView t, bool* out)
{
    if (t == StringView("on"))
    {
        *out = true;
        return true;
    }
    if (t == StringView("off"))
    {
        *out = false;
        return true;
    }
    return false;
}

bool ParticleRange(const srctext::LineTokens& t, particles::RangeF* out)
{
    return t.count == 3 && ParticleNum(t.tokens[1], &out->min) && ParticleNum(t.tokens[2], &out->max);
}

bool ParticleColourAt(const srctext::LineTokens& t, usize at, particles::ParticleColour* out)
{
    return ParticleNum(t.tokens[at], &out->r) && ParticleNum(t.tokens[at + 1], &out->g) &&
           ParticleNum(t.tokens[at + 2], &out->b) && ParticleNum(t.tokens[at + 3], &out->a);
}

bool ParticleNameChars(StringView name)
{
    if (name.Length() == 0 || name.Length() > particles::kMaxEmitterNameLength)
    {
        return false;
    }
    for (usize i = 0; i < name.Length(); ++i)
    {
        const char c = name[i];
        if (c < 0x21 || c > 0x7E)
        {
            return false;
        }
    }
    return true;
}

// Parses `force KIND numbers...` into the next force of the emitter; returns the message of a refusal or null.
const char* ParticleForceLine(const srctext::LineTokens& t, particles::EmitterDesc* d)
{
    if (d->force_count >= particles::kMaxForces)
    {
        return "more than 8 forces";
    }
    if (t.count < 2)
    {
        return "force needs a kind: gravity, drag, wind, attractor, vortex, radial or noise";
    }
    particles::ForceDesc f;
    f32 v[9] = {};
    const StringView k = t.tokens[1];
    usize want_min = 0;
    usize want_max = 0;
    if (k == StringView("gravity"))
    {
        f.kind = particles::ForceKind::Gravity;
        want_min = want_max = 3;
    }
    else if (k == StringView("drag"))
    {
        f.kind = particles::ForceKind::Drag;
        want_min = 1;
        want_max = 2;
    }
    else if (k == StringView("wind"))
    {
        f.kind = particles::ForceKind::Wind;
        want_min = 4;
        want_max = 6;
    }
    else if (k == StringView("attractor"))
    {
        f.kind = particles::ForceKind::Attractor;
        want_min = want_max = 5;
    }
    else if (k == StringView("vortex"))
    {
        f.kind = particles::ForceKind::Vortex;
        want_min = want_max = 9;
    }
    else if (k == StringView("radial"))
    {
        f.kind = particles::ForceKind::Radial;
        want_min = want_max = 5;
    }
    else if (k == StringView("noise"))
    {
        f.kind = particles::ForceKind::Noise;
        want_min = 2;
        want_max = 5;
    }
    else
    {
        return "force is gravity, drag, wind, attractor, vortex, radial or noise";
    }
    const usize n = t.count - 2;
    if (n < want_min || n > want_max || (f.kind == particles::ForceKind::Noise && (n == 3 || n == 4)))
    {
        return "the force has the wrong number of numbers";
    }
    for (usize i = 0; i < n; ++i)
    {
        if (!ParticleNum(t.tokens[2 + i], &v[i]))
        {
            return "a force number does not parse as a finite number";
        }
    }
    switch (f.kind)
    {
    case particles::ForceKind::Gravity: f.vector = Vec3(v[0], v[1], v[2]); break;
    case particles::ForceKind::Drag:
        f.strength = v[0];
        f.quadratic = v[1];
        break;
    case particles::ForceKind::Wind:
        f.vector = Vec3(v[0], v[1], v[2]);
        f.strength = v[3];
        f.rate = v[4];
        f.frequency = n > 5 ? v[5] : 1.0f;
        break;
    case particles::ForceKind::Attractor:
    case particles::ForceKind::Radial:
        f.origin = Vec3(v[0], v[1], v[2]);
        f.strength = v[3];
        f.radius = v[4];
        break;
    case particles::ForceKind::Vortex:
        f.vector = Vec3(v[0], v[1], v[2]);
        f.origin = Vec3(v[3], v[4], v[5]);
        f.strength = v[6];
        f.radius = v[7];
        f.rate = v[8];
        break;
    case particles::ForceKind::Noise:
        f.strength = v[0];
        f.frequency = v[1];
        f.vector = n >= 5 ? Vec3(v[2], v[3], v[4]) : Vec3(0.0f, 0.0f, 0.0f);
        break;
    }
    d->forces[d->force_count++] = f;
    return nullptr;
}

// A `sub` line's child, named before it may have been read.
struct ParticleSubRef
{
    StringView child;
    u32 line;
    u32 parent;
    u32 link;
};

// Applies one line of a block to an emitter; returns the message of a refusal or null.
const char* ApplyParticleLine(const srctext::LineTokens& t, particles::EmitterEntry* e, u32* seen,
                              Vector<ParticleSubRef>* children, u32 line, u32 emitter_index)
{
    const StringView kind = t.tokens[0];
    particles::EmitterDesc& d = e->desc;
    for (const ParticleKeyName& k : kParticleKeys)
    {
        if (kind == StringView(k.name))
        {
            if ((*seen & (1u << k.key)) != 0)
            {
                return "this line is given twice in the emitter";
            }
            *seen |= 1u << k.key;
            break;
        }
    }
    if (kind == StringView("capacity") || kind == StringView("seed"))
    {
        u32 v = 0;
        if (t.count != 2 || !srctext::ParseUnsigned(t.tokens[1], &v))
        {
            return "needs one unsigned number";
        }
        (kind == StringView("capacity") ? d.capacity : d.seed) = v;
    }
    else if (kind == StringView("lifetime"))
    {
        return ParticleRange(t, &d.lifetime) ? nullptr : "lifetime needs two numbers";
    }
    else if (kind == StringView("speed"))
    {
        return ParticleRange(t, &d.speed) ? nullptr : "speed needs two numbers";
    }
    else if (kind == StringView("spin"))
    {
        return ParticleRange(t, &d.angular_velocity) ? nullptr : "spin needs two numbers";
    }
    else if (kind == StringView("size"))
    {
        return ParticleRange(t, &d.size) ? nullptr : "size needs two numbers";
    }
    else if (kind == StringView("rotation"))
    {
        return ParticleRange(t, &d.start_rotation) ? nullptr : "rotation needs two numbers";
    }
    else if (kind == StringView("rate") || kind == StringView("duration") || kind == StringView("delay") ||
             kind == StringView("spread") || kind == StringView("inherit"))
    {
        f32* field = kind == StringView("rate")       ? &d.spawn.rate
                     : kind == StringView("duration") ? &d.spawn.duration
                     : kind == StringView("delay")    ? &d.spawn.start_delay
                     : kind == StringView("spread")   ? &d.spread
                                                      : &d.inherit_velocity;
        return (t.count == 2 && ParticleNum(t.tokens[1], field)) ? nullptr : "needs one number";
    }
    else if (kind == StringView("loop") || kind == StringView("prewarm"))
    {
        return (t.count == 2 &&
                ParticleOnOff(t.tokens[1], kind == StringView("loop") ? &d.spawn.looping : &d.spawn.prewarm))
                   ? nullptr
                   : "needs on or off";
    }
    else if (kind == StringView("burst"))
    {
        if (d.spawn.burst_count >= particles::kMaxBursts)
        {
            return "more than 16 bursts";
        }
        particles::BurstDesc b;
        if ((t.count != 3 && t.count != 5) || !ParticleNum(t.tokens[1], &b.time) ||
            !srctext::ParseUnsigned(t.tokens[2], &b.count) ||
            (t.count == 5 &&
             (!ParticleNum(t.tokens[3], &b.interval) || !srctext::ParseUnsigned(t.tokens[4], &b.repeats))))
        {
            return "burst needs a time, a count and optionally an interval and a repeat count";
        }
        d.spawn.bursts[d.spawn.burst_count++] = b;
    }
    else if (kind == StringView("shape"))
    {
        usize n = t.count;
        if (n >= 2 && t.tokens[n - 1] == StringView("surface"))
        {
            d.shape.surface_only = true;
            --n;
        }
        const StringView s = n >= 2 ? t.tokens[1] : StringView();
        particles::ShapeDesc& sh = d.shape;
        if (s == StringView("point") && n == 2)
        {
            sh.kind = particles::ShapeKind::Point;
        }
        else if ((s == StringView("sphere") || s == StringView("hemisphere")) && n == 3 &&
                 ParticleNum(t.tokens[2], &sh.radius))
        {
            sh.kind = s == StringView("sphere") ? particles::ShapeKind::Sphere : particles::ShapeKind::Hemisphere;
        }
        else if (s == StringView("box") && n == 5 && ParticleNum(t.tokens[2], &sh.extent.x) &&
                 ParticleNum(t.tokens[3], &sh.extent.y) && ParticleNum(t.tokens[4], &sh.extent.z))
        {
            sh.kind = particles::ShapeKind::Box;
        }
        else if (s == StringView("disc") && (n == 3 || n == 4) && ParticleNum(t.tokens[2], &sh.radius) &&
                 (n == 3 || ParticleNum(t.tokens[3], &sh.arc)))
        {
            sh.kind = particles::ShapeKind::Disc;
        }
        else if (s == StringView("cone") && n == 4 && ParticleNum(t.tokens[2], &sh.angle) &&
                 ParticleNum(t.tokens[3], &sh.radius))
        {
            sh.kind = particles::ShapeKind::Cone;
        }
        else if (s == StringView("edge") && n == 3 && ParticleNum(t.tokens[2], &sh.extent.x))
        {
            sh.kind = particles::ShapeKind::Edge;
        }
        else if (s == StringView("mesh") && n == 2)
        {
            sh.kind = particles::ShapeKind::Surface;
        }
        else
        {
            return "shape: point, sphere R, box X Y Z, disc R [ARC], cone ANGLE R, edge HALF, hemisphere R, mesh";
        }
    }
    else if (kind == StringView("colour"))
    {
        if (t.count != 5 && t.count != 9)
        {
            return "colour needs four numbers, or eight for a low and a high end";
        }
        if (!ParticleColourAt(t, 1, &d.colour_min) ||
            !(t.count == 5 ? (d.colour_max = d.colour_min, true) : ParticleColourAt(t, 5, &d.colour_max)))
        {
            return "a colour component does not parse as a finite number";
        }
    }
    else if (kind == StringView("space"))
    {
        if (t.count != 2 || (t.tokens[1] != StringView("world") && t.tokens[1] != StringView("local")))
        {
            return "space is world or local";
        }
        d.space = t.tokens[1] == StringView("world") ? particles::SimulationSpace::World
                                                     : particles::SimulationSpace::Local;
    }
    else if (kind == StringView("offset"))
    {
        return (t.count == 4 && ParticleNum(t.tokens[1], &e->offset.x) && ParticleNum(t.tokens[2], &e->offset.y) &&
                ParticleNum(t.tokens[3], &e->offset.z))
                   ? nullptr
                   : "offset needs three numbers";
    }
    else if (kind == StringView("collide"))
    {
        particles::CollisionDesc& c = d.collision;
        if (t.count < 3 || t.count > 7)
        {
            return "collide needs a mode (off, planes, world), a response (kill, bounce, stick) and up to four "
                   "numbers";
        }
        const StringView m = t.tokens[1];
        const StringView r = t.tokens[2];
        if (m == StringView("off"))
        {
            c.mode = particles::CollisionMode::Off;
        }
        else if (m == StringView("planes"))
        {
            c.mode = particles::CollisionMode::Planes;
        }
        else if (m == StringView("world"))
        {
            c.mode = particles::CollisionMode::World;
        }
        else
        {
            return "collide mode is off, planes or world";
        }
        if (r == StringView("kill"))
        {
            c.response = particles::CollisionResponse::Kill;
        }
        else if (r == StringView("bounce"))
        {
            c.response = particles::CollisionResponse::Bounce;
        }
        else if (r == StringView("stick"))
        {
            c.response = particles::CollisionResponse::Stick;
        }
        else
        {
            return "collide response is kill, bounce or stick";
        }
        f32* fields[4] = {&c.restitution, &c.friction, &c.radius, &c.lifetime_loss};
        for (usize i = 3; i < t.count; ++i)
        {
            if (!ParticleNum(t.tokens[i], fields[i - 3]))
            {
                return "a collide number does not parse as a finite number";
            }
        }
    }
    else if (kind == StringView("force"))
    {
        return ParticleForceLine(t, &d);
    }
    else if (kind == StringView("size_curve") || kind == StringView("speed_curve") ||
             kind == StringView("alpha_curve") || kind == StringView("size_y_curve") ||
             kind == StringView("rotation_curve"))
    {
        particles::Curve& c = kind == StringView("size_curve")       ? d.size_over_life
                              : kind == StringView("speed_curve")    ? d.speed_over_life
                              : kind == StringView("size_y_curve")   ? d.size_y_over_life
                              : kind == StringView("rotation_curve") ? d.rotation_over_life
                                                                     : d.alpha_over_life;
        f32 age = 0.0f;
        f32 value = 0.0f;
        if (t.count != 3 || !ParticleNum(t.tokens[1], &age) || !ParticleNum(t.tokens[2], &value))
        {
            return "a curve point needs an age and a value";
        }
        if (c.Add(age, value) != particles::Status::Ok)
        {
            return "a curve point is out of order, outside its limits, or one more than 16";
        }
    }
    else if (kind == StringView("stop"))
    {
        f32 age = 0.0f;
        particles::ParticleColour colour;
        if (t.count != 6 || !ParticleNum(t.tokens[1], &age) || !ParticleColourAt(t, 2, &colour))
        {
            return "a stop needs an age and four colour components";
        }
        if (d.colour_over_life.Add(age, colour) != particles::Status::Ok)
        {
            return "a stop is out of order, outside its limits (not negative), or one more than 8";
        }
    }
    else if (kind == StringView("texture") || kind == StringView("mesh"))
    {
        ResourceId id;
        if (t.count != 2 || ParseResourceId(t.tokens[1], &id).Failed() || id.IsNone())
        {
            return "needs one 16-digit hex resource id";
        }
        (kind == StringView("texture") ? e->texture : e->mesh) = id;
    }
    else if (kind == StringView("blend"))
    {
        if (t.count != 2)
        {
            return "blend is alpha, additive or premultiplied";
        }
        if (t.tokens[1] == StringView("alpha"))
        {
            e->blend = particles::BlendMode::Alpha;
        }
        else if (t.tokens[1] == StringView("additive"))
        {
            e->blend = particles::BlendMode::Additive;
        }
        else if (t.tokens[1] == StringView("premultiplied"))
        {
            e->blend = particles::BlendMode::Premultiplied;
        }
        else
        {
            return "blend is alpha, additive or premultiplied";
        }
    }
    else if (kind == StringView("flipbook"))
    {
        u32 columns = 0;
        u32 rows = 0;
        u32 cycles = 1;
        bool blend = false;
        u32 next = 3;
        if (t.count < 3 || !srctext::ParseUnsigned(t.tokens[1], &columns) ||
            !srctext::ParseUnsigned(t.tokens[2], &rows))
        {
            return "flipbook needs columns and rows, then optionally a cycle count and blend";
        }
        if (next < t.count && t.tokens[next] != StringView("blend"))
        {
            if (!srctext::ParseUnsigned(t.tokens[next], &cycles))
            {
                return "the flipbook's cycles are an unsigned number";
            }
            ++next;
        }
        if (next < t.count)
        {
            if (t.tokens[next] != StringView("blend") || next + 1 != t.count)
            {
                return "flipbook ends with the word blend or nothing";
            }
            blend = true;
        }
        e->look.flipbook = {columns, rows, cycles, blend};
    }
    else if (kind == StringView("soft"))
    {
        return (t.count == 2 && ParticleNum(t.tokens[1], &e->look.soft_distance)) ? nullptr : "needs one number";
    }
    else if (kind == StringView("intensity"))
    {
        return (t.count == 2 && ParticleNum(t.tokens[1], &e->look.intensity)) ? nullptr : "needs one number";
    }
    else if (kind == StringView("lit"))
    {
        return (t.count == 2 && ParticleOnOff(t.tokens[1], &e->look.lit)) ? nullptr : "lit is on or off";
    }
    else if (kind == StringView("trail"))
    {
        if ((t.count != 3 && t.count != 5) || !srctext::ParseUnsigned(t.tokens[1], &e->desc.trail.points) ||
            !ParticleNum(t.tokens[2], &e->desc.trail.step) ||
            (t.count == 5 && (!ParticleNum(t.tokens[3], &e->look.trail_tail_width) ||
                              !ParticleNum(t.tokens[4], &e->look.trail_tail_alpha))))
        {
            return "trail needs points and seconds, then optionally the tail's width and alpha";
        }
    }
    else if (kind == StringView("align"))
    {
        if (t.count != 2)
        {
            return "align is camera, horizontal, vertical or velocity";
        }
        if (t.tokens[1] == StringView("camera"))
        {
            e->look.alignment = particles::ParticleAlignment::Camera;
        }
        else if (t.tokens[1] == StringView("horizontal"))
        {
            e->look.alignment = particles::ParticleAlignment::Horizontal;
        }
        else if (t.tokens[1] == StringView("vertical"))
        {
            e->look.alignment = particles::ParticleAlignment::Vertical;
        }
        else if (t.tokens[1] == StringView("velocity"))
        {
            e->look.alignment = particles::ParticleAlignment::Velocity;
        }
        else
        {
            return "align is camera, horizontal, vertical or velocity";
        }
    }
    else if (kind == StringView("stretch"))
    {
        if (t.count < 2 || t.count > 3 || !ParticleNum(t.tokens[1], &e->look.stretch) ||
            (t.count == 3 && !ParticleNum(t.tokens[2], &e->look.stretch_limit)))
        {
            return "stretch needs a factor and optionally a limit";
        }
    }
    else if (kind == StringView("tint"))
    {
        if (t.count != 4 || !ParticleNum(t.tokens[1], &e->look.tint.x) || !ParticleNum(t.tokens[2], &e->look.tint.y) ||
            !ParticleNum(t.tokens[3], &e->look.tint.z))
        {
            return "tint needs three numbers";
        }
    }
    else if (kind == StringView("events"))
    {
        if (t.count < 2)
        {
            return "events lists birth, death, collision or finished";
        }
        for (u32 i = 1; i < t.count; ++i)
        {
            u8 bit = 0;
            if (t.tokens[i] == StringView("birth"))
            {
                bit = particles::ParticleEventBit(particles::ParticleEventKind::Birth);
            }
            else if (t.tokens[i] == StringView("death"))
            {
                bit = particles::ParticleEventBit(particles::ParticleEventKind::Death);
            }
            else if (t.tokens[i] == StringView("collision"))
            {
                bit = particles::ParticleEventBit(particles::ParticleEventKind::Collision);
            }
            else if (t.tokens[i] == StringView("finished"))
            {
                bit = particles::ParticleEventBit(particles::ParticleEventKind::Finished);
            }
            if (bit == 0 || (e->events & bit) != 0)
            {
                return "events lists birth, death, collision or finished, each once";
            }
            e->events = static_cast<u8>(e->events | bit);
        }
    }
    else if (kind == StringView("sub"))
    {
        particles::SubEmitterLink link;
        if (t.count < 4 || t.count > 7 || !ParticleNameChars(t.tokens[2]) ||
            !srctext::ParseUnsigned(t.tokens[3], &link.count) ||
            (t.count > 4 && !ParticleNum(t.tokens[4], &link.probability)) ||
            (t.count > 5 && !ParticleNum(t.tokens[5], &link.inherit)) ||
            (t.count > 6 && t.tokens[6] != StringView("colour")))
        {
            return "sub is: death or collision, the child's name, a count, then a probability, inherit and colour";
        }
        if (t.tokens[1] == StringView("death"))
        {
            link.kind = particles::ParticleEventKind::Death;
        }
        else if (t.tokens[1] == StringView("collision"))
        {
            link.kind = particles::ParticleEventKind::Collision;
        }
        else
        {
            return "sub links a death or a collision";
        }
        link.inherit_colour = t.count > 6;
        if (!link.Valid())
        {
            return "sub's count, probability or inherit is outside its limits";
        }
        if (e->link_count == particles::kMaxSubEmitterLinks)
        {
            return "an emitter has at most 2 sub lines";
        }
        // The child may come later in the file: its name is kept and resolved at the end.
        children->Push({t.tokens[2], line, emitter_index, e->link_count});
        e->links[e->link_count++] = link;
    }
    else
    {
        return "an unknown line";
    }
    return nullptr;
}

}  // namespace

Status ParseParticleSource(StringView text, ParticleSource* out, ParticleSourceError* error)
{
    *out = ParticleSource();
    *error = ParticleSourceError();
    bool have_id = false;
    u32 seen = 0;
    u32 block_line = 0;
    u32 line_number = 0;
    usize pos = 0;
    Vector<ParticleSubRef> children;
    // Checks the block just finished.
    auto finish = [&]() -> Status
    {
        if (out->emitters.Size() == 0)
        {
            return Status::Success();
        }
        particles::EmitterEntry& e = out->emitters[out->emitters.Size() - 1];
        if (e.desc.Validate() != particles::Status::Ok)
        {
            return ParticleFail(error, block_line, "the emitter's values are outside their limits");
        }
        if (e.desc.trail.points != 0 && !e.mesh.IsNone())
        {
            return ParticleFail(error, block_line, "an emitter has a trail or a mesh, not both");
        }
        if (e.look.Validate() != particles::Status::Ok)
        {
            return ParticleFail(error, block_line, "the emitter's look values are outside their limits");
        }
        if (!(Abs(e.offset.x) <= particles::kMaxMetres && Abs(e.offset.y) <= particles::kMaxMetres &&
              Abs(e.offset.z) <= particles::kMaxMetres))
        {
            return ParticleFail(error, block_line, "the emitter's offset is farther than 100000 metres");
        }
        if (e.texture == out->id || e.mesh == out->id)
        {
            return ParticleFail(error, block_line, "an emitter names the effect itself as its texture or mesh");
        }
        return Status::Success();
    };
    while (pos < text.Length())
    {
        usize end = pos;
        while (end < text.Length() && text[end] != '\n')
        {
            ++end;
        }
        ++line_number;
        const srctext::LineTokens t = srctext::Tokenize(text.Substring(pos, end - pos));
        pos = end + 1;
        if (t.count == 0 && !t.overflow)
        {
            continue;
        }
        if (t.overflow)
        {
            return ParticleFail(error, line_number, "too many fields on the line");
        }
        const StringView kind = t.tokens[0];
        if (kind == StringView("id"))
        {
            if (have_id)
            {
                return ParticleFail(error, line_number, "the id is given twice");
            }
            if (t.count != 2 || ParseResourceId(t.tokens[1], &out->id).Failed() || out->id.IsNone())
            {
                return ParticleFail(error, line_number, "id needs one 16-digit hex resource id");
            }
            have_id = true;
            continue;
        }
        if (!have_id)
        {
            return ParticleFail(error, line_number, "the id line must come first (asset_mint adopt writes it)");
        }
        if (kind == StringView("emitter"))
        {
            ENGINE_TRY(finish());
            if (t.count != 2 || !ParticleNameChars(t.tokens[1]))
            {
                return ParticleFail(error, line_number, "emitter needs a name of 1 to 15 printable characters");
            }
            if (out->emitters.Size() == particles::kMaxSystemEmitters)
            {
                return ParticleFail(error, line_number, "more than 32 emitters");
            }
            for (const particles::EmitterEntry& o : out->emitters)
            {
                if (StringView(o.name, CStrLength(o.name)) == t.tokens[1])
                {
                    return ParticleFail(error, line_number, "an emitter name is used twice");
                }
            }
            particles::EmitterEntry e;
            MemCopy(e.name, t.tokens[1].Data(), t.tokens[1].Length());
            out->emitters.Push(e);
            seen = 0;
            block_line = line_number;
            continue;
        }
        if (out->emitters.Size() == 0)
        {
            return ParticleFail(error, line_number, "a line before the first emitter line");
        }
        const u32 index = static_cast<u32>(out->emitters.Size() - 1);
        const char* why = ApplyParticleLine(t, &out->emitters[index], &seen, &children, line_number, index);
        if (why != nullptr)
        {
            return ParticleFail(error, line_number, why);
        }
    }
    ENGINE_TRY(finish());
    for (const ParticleSubRef& ref : children)
    {
        bool found = false;
        for (usize k = 0; k < out->emitters.Size() && !found; ++k)
        {
            const char* name = out->emitters[k].name;
            if (StringView(name, CStrLength(name)) == ref.child)
            {
                out->emitters[ref.parent].links[ref.link].emitter = static_cast<u32>(k);
                found = true;
            }
        }
        if (!found)
        {
            return ParticleFail(error, ref.line, "sub names an emitter the file does not have");
        }
        // Checked link by link, so the line that breaks a rule is the one named.
        Vector<particles::EmitterEntry> upto;
        for (const particles::EmitterEntry& e : out->emitters)
        {
            upto.Push(e);
        }
        for (const ParticleSubRef& later : children)
        {
            if (later.line > ref.line && upto[later.parent].link_count > later.link)
            {
                upto[later.parent].link_count = later.link;
            }
        }
        if (!particles::ValidateSubEmitters(Span<const particles::EmitterEntry>(upto.Data(), upto.Size())))
        {
            return ParticleFail(error, ref.line,
                                "sub breaks a rule: a child with a rate or bursts, a second parent, a cycle or a chain "
                                "of more than 3");
        }
    }
    if (!have_id)
    {
        return ParticleFail(error, 0, "the source has no id line");
    }
    if (out->emitters.Size() == 0)
    {
        return ParticleFail(error, 0, "the source has no emitter");
    }
    return Status::Success();
}

Status MintParticles(StringView text, const TypeRegistry& types, Vector<byte>* out, ParticleSourceError* error,
                     u32 target)
{
    out->Clear();
    ParticleSource source;
    ENGINE_TRY(ParseParticleSource(text, &source, error));
    const particles::Status written = particles::WriteBlob(
        types, source.id, Span<const particles::EmitterEntry>(source.emitters.Data(), source.emitters.Size()), out,
        target);
    if (written != particles::Status::Ok)
    {
        return ParticleFail(
            error, 0, written == particles::Status::Budget ? "the blob would be too large" : "the effect is refused");
    }
    return Status::Success();
}

}  // namespace vse::asset
