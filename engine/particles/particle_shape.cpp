#include "particles/particle_shape.h"

#include "lang/scalar.h"
#include "lang/utility.h"
#include "log/assert.h"
#include "particles/particle_random.h"

namespace vse::particles
{

namespace
{

constexpr u32 kParticleSineSteps = 128;

// sin(i * pi / 256) for i = 0 to 128, rounded to f32 (made once by a script, the values are the table).
const f32 kParticleSine[kParticleSineSteps + 1] = {
    0.0f,
    0.012271538376808167f,
    0.024541229009628296f,
    0.03680722415447235f,
    0.049067676067352295f,
    0.06132073700428009f,
    0.0735645666718483f,
    0.08579730987548828f,
    0.0980171412229538f,
    0.11022220551967621f,
    0.12241067737340927f,
    0.13458070158958435f,
    0.1467304676771164f,
    0.15885815024375916f,
    0.1709618866443634f,
    0.18303988873958588f,
    0.19509032368659973f,
    0.20711137354373932f,
    0.21910123527050018f,
    0.23105810582637787f,
    0.24298018217086792f,
    0.2548656463623047f,
    0.2667127549648285f,
    0.2785196900367737f,
    0.290284663438797f,
    0.30200594663619995f,
    0.3136817514896393f,
    0.32531028985977173f,
    0.3368898630142212f,
    0.3484186828136444f,
    0.3598950505256653f,
    0.37131720781326294f,
    0.3826834261417389f,
    0.39399203658103943f,
    0.40524131059646606f,
    0.4164295494556427f,
    0.4275550842285156f,
    0.43861624598503113f,
    0.4496113359928131f,
    0.46053871512413025f,
    0.4713967442512512f,
    0.4821837842464447f,
    0.49289819598197937f,
    0.5035383701324463f,
    0.5141027569770813f,
    0.5245896577835083f,
    0.5349976420402527f,
    0.545324981212616f,
    0.5555702447891235f,
    0.5657318234443665f,
    0.5758081674575806f,
    0.5857978463172913f,
    0.5956993103027344f,
    0.6055110692977905f,
    0.6152315735816956f,
    0.6248595118522644f,
    0.6343932747840881f,
    0.6438315510749817f,
    0.6531728506088257f,
    0.6624158024787903f,
    0.6715589761734009f,
    0.6806010007858276f,
    0.6895405650138855f,
    0.6983762383460999f,
    0.7071067690849304f,
    0.7157308459281921f,
    0.7242470979690552f,
    0.7326542735099792f,
    0.7409511208534241f,
    0.7491363883018494f,
    0.7572088241577148f,
    0.765167236328125f,
    0.7730104327201843f,
    0.7807372212409973f,
    0.7883464097976685f,
    0.7958369255065918f,
    0.803207516670227f,
    0.810457170009613f,
    0.8175848126411438f,
    0.8245893120765686f,
    0.8314695954322815f,
    0.8382247090339661f,
    0.8448535799980164f,
    0.8513551950454712f,
    0.8577286005020142f,
    0.8639728426933289f,
    0.8700869679450989f,
    0.8760700821876526f,
    0.8819212913513184f,
    0.8876396417617798f,
    0.89322429895401f,
    0.898674488067627f,
    0.903989315032959f,
    0.909168004989624f,
    0.91420978307724f,
    0.9191138744354248f,
    0.9238795042037964f,
    0.928506076335907f,
    0.9329928159713745f,
    0.9373390078544617f,
    0.9415440559387207f,
    0.9456073045730591f,
    0.949528157711029f,
    0.9533060193061829f,
    0.9569403529167175f,
    0.9604305028915405f,
    0.9637760519981384f,
    0.9669764637947083f,
    0.9700312614440918f,
    0.9729399681091309f,
    0.9757021069526672f,
    0.978317379951477f,
    0.9807852506637573f,
    0.983105480670929f,
    0.9852776527404785f,
    0.9873014092445374f,
    0.9891765117645264f,
    0.9909026622772217f,
    0.9924795627593994f,
    0.9939069747924805f,
    0.9951847195625305f,
    0.9963126182556152f,
    0.9972904324531555f,
    0.9981181025505066f,
    0.9987954497337341f,
    0.9993223547935486f,
    0.99969881772995f,
    0.9999247193336487f,
    1.0f,
};

constexpr f32 kParticleTurnPerRadian = 0.15915494f;

Vec3 ParticleUnit(f32 x, f32 y, f32 z)
{
    return Vec3(x, y, z);
}

}  // namespace

void SinCosTurn(f32 turn, f32* sine, f32* cosine)
{
    ENGINE_ASSERT(sine != nullptr && cosine != nullptr, "SinCosTurn: null output");
    f32 t = turn;
    if (!(t > -1.0e6f && t < 1.0e6f))
    {
        t = 0.0f;  // a NaN and an absurd value count as 0 turns
    }
    t = t - static_cast<f32>(static_cast<i32>(t));  // drops the whole turns, towards zero
    if (t < 0.0f)
    {
        t = t + 1.0f;
    }
    if (t >= 1.0f)
    {
        t = 0.0f;
    }
    const f32 x = t * 4.0f;
    u32 quadrant = static_cast<u32>(x);
    if (quadrant > 3)
    {
        quadrant = 3;
    }
    const f32 along = (x - static_cast<f32>(quadrant)) * static_cast<f32>(kParticleSineSteps);
    u32 i = static_cast<u32>(along);
    if (i >= kParticleSineSteps)
    {
        i = kParticleSineSteps - 1;
    }
    const f32 w = along - static_cast<f32>(i);
    const f32 s = kParticleSine[i] * (1.0f - w) + kParticleSine[i + 1] * w;
    const f32 c = kParticleSine[kParticleSineSteps - i] * (1.0f - w) + kParticleSine[kParticleSineSteps - i - 1] * w;
    switch (quadrant)
    {
    case 0:
        *sine = s;
        *cosine = c;
        break;
    case 1:
        *sine = c;
        *cosine = -s;
        break;
    case 2:
        *sine = -s;
        *cosine = -c;
        break;
    default:
        *sine = -c;
        *cosine = s;
        break;
    }
}

Status SurfaceSampler::Build(const f32* positions, u32 position_count, const u32* indices, u32 index_count,
                             SurfaceSampler* out)
{
    ENGINE_ASSERT(out != nullptr, "SurfaceSampler::Build: null out");
    *out = SurfaceSampler();
    if (positions == nullptr || indices == nullptr || position_count == 0 || position_count % 3 != 0 ||
        index_count == 0 || index_count % 3 != 0)
    {
        return Status::InvalidParam;
    }
    if (index_count / 3 > kMaxTriangles)
    {
        return Status::Budget;
    }
    const u32 vertices = position_count / 3;
    for (u32 i = 0; i < position_count; ++i)
    {
        if (!(positions[i] > -kMaxMetres && positions[i] < kMaxMetres))
        {
            return Status::InvalidParam;
        }
    }
    for (u32 i = 0; i < index_count; ++i)
    {
        if (indices[i] >= vertices)
        {
            return Status::InvalidParam;
        }
    }
    SurfaceSampler s;
    const u32 triangles = index_count / 3;
    if (!s.positions_.TryResize(position_count) || !s.indices_.TryResize(index_count) ||
        !s.cumulative_.TryResize(triangles))
    {
        return Status::Budget;
    }
    for (u32 i = 0; i < position_count; ++i)
    {
        s.positions_[i] = positions[i];
    }
    for (u32 i = 0; i < index_count; ++i)
    {
        s.indices_[i] = indices[i];
    }
    f32 total = 0.0f;
    for (u32 t = 0; t < triangles; ++t)
    {
        const f32* a = &s.positions_[s.indices_[t * 3] * 3];
        const f32* b = &s.positions_[s.indices_[t * 3 + 1] * 3];
        const f32* c = &s.positions_[s.indices_[t * 3 + 2] * 3];
        const Vec3 ab(b[0] - a[0], b[1] - a[1], b[2] - a[2]);
        const Vec3 ac(c[0] - a[0], c[1] - a[1], c[2] - a[2]);
        const Vec3 n = ab.Cross(ac);
        total += Sqrt(n.Dot(n)) * 0.5f;
        s.cumulative_[t] = total;
    }
    if (!(total > 0.0f) || !(total < 3.0e38f))
    {
        return Status::InvalidParam;
    }
    for (u32 t = 0; t < triangles; ++t)
    {
        s.cumulative_[t] = s.cumulative_[t] / total;
    }
    s.cumulative_[triangles - 1] = 1.0f;
    *out = Move(s);
    return Status::Ok;
}

void SurfaceSampler::Sample(f32 pick, f32 u, f32 v, Vec3* position, Vec3* normal) const
{
    ENGINE_ASSERT(position != nullptr && normal != nullptr, "SurfaceSampler::Sample: null output");
    ENGINE_ASSERT(!Empty(), "SurfaceSampler::Sample: empty table");
    u32 lo = 0;
    u32 hi = static_cast<u32>(cumulative_.Size()) - 1;
    while (lo < hi)
    {
        const u32 mid = lo + (hi - lo) / 2;
        if (cumulative_[mid] > pick)
        {
            hi = mid;
        }
        else
        {
            lo = mid + 1;
        }
    }
    // A triangle with no area has the same cumulative value as the one before it and is never the first above `pick`.
    const f32* a = &positions_[indices_[lo * 3] * 3];
    const f32* b = &positions_[indices_[lo * 3 + 1] * 3];
    const f32* c = &positions_[indices_[lo * 3 + 2] * 3];
    if (u + v > 1.0f)
    {
        u = 1.0f - u;
        v = 1.0f - v;
    }
    const Vec3 ab(b[0] - a[0], b[1] - a[1], b[2] - a[2]);
    const Vec3 ac(c[0] - a[0], c[1] - a[1], c[2] - a[2]);
    *position = Vec3(a[0] + ab.x * u + ac.x * v, a[1] + ab.y * u + ac.y * v, a[2] + ab.z * u + ac.z * v);
    const Vec3 n = ab.Cross(ac);
    const f32 length = Sqrt(n.Dot(n));
    *normal = length > 0.0f ? Vec3(n.x / length, n.y / length, n.z / length) : Vec3(0.0f, 1.0f, 0.0f);
}

ShapeSample SampleShape(const EmitterDesc& desc, u32 index, const SurfaceSampler* surface)
{
    const u32 seed = desc.seed;
    const ShapeDesc& shape = desc.shape;
    const f32 a = Random::Unit(seed, index, kStreamShapeA);
    const f32 b = Random::Unit(seed, index, kStreamShapeB);
    const f32 c = Random::Unit(seed, index, kStreamShapeC);
    const f32 d = Random::Unit(seed, index, kStreamShapeD);
    const f32 e = Random::Unit(seed, index, kStreamShapeE);
    ShapeSample out;
    f32 s = 0.0f;
    f32 co = 0.0f;
    switch (shape.kind)
    {
    case ShapeKind::Point: break;
    case ShapeKind::Sphere:
    case ShapeKind::Hemisphere:
    {
        const f32 y = shape.kind == ShapeKind::Sphere ? 2.0f * a - 1.0f : a;
        const f32 ring = Sqrt(1.0f - y * y);
        SinCosTurn(b, &s, &co);
        out.direction = ParticleUnit(ring * co, y, ring * s);
        // The radius of a point uniform in a ball is the largest of three uniform numbers.
        f32 r = c > d ? c : d;
        r = r > e ? r : e;
        const f32 radius = shape.surface_only ? shape.radius : shape.radius * r;
        out.position = out.direction * radius;
        break;
    }
    case ShapeKind::Box:
    {
        const f32 ex = shape.extent.x;
        const f32 ey = shape.extent.y;
        const f32 ez = shape.extent.z;
        if (!shape.surface_only)
        {
            out.position = Vec3((2.0f * a - 1.0f) * ex, (2.0f * b - 1.0f) * ey, (2.0f * c - 1.0f) * ez);
        }
        else
        {
            // A face in proportion to its area, then a point on it.
            const f32 ax = ey * ez;
            const f32 ay = ex * ez;
            const f32 az = ex * ey;
            const f32 pick = c * (ax + ay + az);
            const f32 side = d < 0.5f ? -1.0f : 1.0f;
            if (pick < ax)
            {
                out.position = Vec3(side * ex, (2.0f * a - 1.0f) * ey, (2.0f * b - 1.0f) * ez);
            }
            else if (pick < ax + ay)
            {
                out.position = Vec3((2.0f * a - 1.0f) * ex, side * ey, (2.0f * b - 1.0f) * ez);
            }
            else
            {
                out.position = Vec3((2.0f * a - 1.0f) * ex, (2.0f * b - 1.0f) * ey, side * ez);
            }
        }
        break;
    }
    case ShapeKind::Disc:
    {
        SinCosTurn(a * shape.arc * kParticleTurnPerRadian, &s, &co);
        const f32 r = shape.surface_only ? shape.radius : shape.radius * Sqrt(b);
        out.position = Vec3(r * co, 0.0f, r * s);
        break;
    }
    case ShapeKind::Cone:
    {
        SinCosTurn(shape.angle * kParticleTurnPerRadian, &s, &co);
        const f32 cosine = 1.0f - a * (1.0f - co);
        const f32 sine = Sqrt(1.0f - cosine * cosine);
        SinCosTurn(b, &s, &co);
        out.direction = ParticleUnit(sine * co, cosine, sine * s);
        out.position = out.direction * (shape.surface_only ? shape.radius : shape.radius * c);
        break;
    }
    case ShapeKind::Edge:
        out.position = Vec3(shape.surface_only ? (a < 0.5f ? -shape.extent.x : shape.extent.x)
                                               : (2.0f * a - 1.0f) * shape.extent.x,
                            0.0f, 0.0f);
        break;
    case ShapeKind::Surface:
        if (surface != nullptr && !surface->Empty())
        {
            surface->Sample(Random::Unit(seed, index, kStreamSurfaceTriangle), a, b, &out.position, &out.direction);
        }
        break;
    }

    if (desc.spread > 0.0f)
    {
        // Deviate within a cone of half angle `spread` around the direction, uniformly over its solid angle.
        SinCosTurn(desc.spread * kParticleTurnPerRadian, &s, &co);
        const f32 cosine = 1.0f - Random::Unit(seed, index, kStreamSpreadCos) * (1.0f - co);
        const f32 sine = Sqrt(1.0f - cosine * cosine);
        const Vec3 dir = out.direction;
        const Vec3 helper = (dir.y < 0.999f && dir.y > -0.999f) ? Vec3(0.0f, 1.0f, 0.0f) : Vec3(1.0f, 0.0f, 0.0f);
        const Vec3 cross = helper.Cross(dir);
        const f32 length = Sqrt(cross.Dot(cross));
        const Vec3 t1(cross.x / length, cross.y / length, cross.z / length);
        const Vec3 t2 = dir.Cross(t1);
        SinCosTurn(Random::Unit(seed, index, kStreamSpreadTurn), &s, &co);
        out.direction = dir * cosine + (t1 * co + t2 * s) * sine;
    }
    return out;
}

}  // namespace vse::particles
