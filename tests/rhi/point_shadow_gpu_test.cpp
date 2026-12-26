// Point lights' shadows on a real device, through the scene frame: a box in each of the six directions against rays,
// with the shadow and the lit wall behind it crossing the seams between the faces; a lamp in a closed room; a lamp
// nearer to a wall than anything casts; and a floor seen at a grazing angle far from a lamp.
#include <catch2/catch_test_macros.hpp>

#include "sun_rig.h"

namespace point_shadow_test
{

using namespace vse;
using namespace vse::renderer;
using namespace gbuffer_rig;
using namespace sun_rig;

constexpr f32 kMargin = 0.12f;  // metres the box may seem out of place

// An axis-aligned block, drawn with the rig's cube.
struct Block
{
    Vec3 center;
    Vec3 half;
};

ObjectId Add(SunScene& s, const Block& block)
{
    RenderObjectDesc od;
    od.mesh = &s.cube;
    od.material = s.material.index;
    od.transform = Mat4::FromColumns(Vec4(2.0f * block.half.x, 0, 0, 0), Vec4(0, 2.0f * block.half.y, 0, 0),
                                     Vec4(0, 0, 2.0f * block.half.z, 0), Vec4(block.center, 1.0f));
    return s.scene.AddObject(od);
}

// The rig without its sun, box and floor.
bool CreateEmpty(SunScene& s, rhi::Device* device, ShadowQuality quality)
{
    if (!s.Create(device, quality, AntiAliasing::Off))
    {
        return false;
    }
    s.scene.RemoveLight(s.sun);
    s.scene.RemoveObject(s.box);
    s.scene.RemoveObject(s.ground);
    return true;
}

LightId AddLamp(SunScene& s, const Vec3& position, f32 radius, f32 intensity)
{
    Light light;
    light.type = LightType::Point;
    light.position = position;
    light.radius = radius;
    light.intensity = intensity;
    return s.scene.AddLight(light);
}

void SetCasts(SunScene& s, LightId id, bool casts)
{
    Light light = *s.scene.FindLight(id);
    light.casts_shadows = casts;
    s.scene.SetLight(id, light);
}

struct Pictures
{
    Vector<u8> without;
    Vector<u8> with;
};

Pictures DrawBoth(SunScene& s, LightId id)
{
    Pictures out;
    SetCasts(s, id, false);
    out.without = s.Draw();
    SetCasts(s, id, true);
    out.with = s.Draw();
    return out;
}

// Where a ray enters the block grown by `grow`; negative when it misses. `normal` gets the face's.
f32 Hit(const Block& block, const Vec3& origin, const Vec3& direction, f32 grow, Vec3* normal)
{
    const f32 o[3] = {origin.x - block.center.x, origin.y - block.center.y, origin.z - block.center.z};
    const f32 d[3] = {direction.x, direction.y, direction.z};
    const f32 h[3] = {block.half.x + grow, block.half.y + grow, block.half.z + grow};
    f32 enter = -1e30f;
    f32 leave = 1e30f;
    for (u32 a = 0; a < 3; ++a)
    {
        if (Abs(d[a]) < 1e-7f)
        {
            if (Abs(o[a]) > h[a])
            {
                return -1.0f;
            }
            continue;
        }
        const f32 sign = d[a] > 0.0f ? 1.0f : -1.0f;
        const f32 near = (-h[a] * sign - o[a]) / d[a];
        if (near > enter)
        {
            enter = near;
            *normal = Vec3(a == 0 ? -sign : 0.0f, a == 1 ? -sign : 0.0f, a == 2 ? -sign : 0.0f);
        }
        leave = FMin(leave, (h[a] * sign - o[a]) / d[a]);
    }
    return enter < leave && leave > 0.0f ? FMax(enter, 0.0f) : -1.0f;
}

TEST_CASE("A point light's shadows in all six directions are where rays say, across the faces' seams",
          "[rhi][gpu][shadows]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        gpu_test::BackendValidation validation(backend);
        rhi::DevicePtr device = MakeDevice(backend);
        if (!HasShadowShaders(device->Caps().shader_format))
        {
            continue;
        }
        const Vec3 lamp(0.0f, 0.0f, 0.0f);
        for (const ShadowQuality quality : {ShadowQuality::Low, ShadowQuality::Medium, ShadowQuality::High})
        {
            for (u32 face = 0; face < 6; ++face)
            {
                INFO("quality " << static_cast<u32>(quality) << " face " << face);
                const u32 axis = face / 2;
                const f32 sign = (face & 1) == 0 ? 1.0f : -1.0f;
                const Vec3 d(axis == 0 ? sign : 0.0f, axis == 1 ? sign : 0.0f, axis == 2 ? sign : 0.0f);
                const Vec3 t = axis == 0 ? Vec3(0, 0, 1) : Vec3(1, 0, 0);
                const Vec3 u = axis == 1 ? Vec3(0, 0, 1) : Vec3(0, 1, 0);
                // A wall 16 across, 3.8 from the lamp: it reaches 64 degrees from the face's axis, past the seams
                // at 45.
                const Block wall{lamp + d * 4.0f,
                                 Vec3(axis == 0 ? 0.2f : 8.0f, axis == 1 ? 0.2f : 8.0f, axis == 2 ? 0.2f : 8.0f)};
                // Off the axis, so that its shadow lies across a seam.
                const Block box{lamp + d * 2.0f + t * 1.9f, Vec3(0.5f, 0.5f, 0.5f)};
                SunScene s;
                REQUIRE(CreateEmpty(s, device.Get(), quality));
                Add(s, wall);
                Add(s, box);
                const Vec3 eye = lamp - d * 3.0f - t * 3.0f + u * 4.0f;
                s.camera = MakeLookAtCamera(eye, lamp + d * 4.0f + t * 1.5f, u);
                s.camera.aspect = 1.0f;
                s.camera.far_plane = 60.0f;
                const LightId id = AddLamp(s, lamp, 20.0f, 60.0f);
                const Pictures p = DrawBoth(s, id);
                CHECK(s.frame.Shadows().atlas_lights == 1);

                Vector<Reach> reach;
                const f32 size = static_cast<f32>(kSunSize);
                for (u32 i = 0; i < kSunSize * kSunSize; ++i)
                {
                    const f32 x = static_cast<f32>(i % kSunSize) + 0.5f;
                    const f32 y = static_cast<f32>(i / kSunSize) + 0.5f;
                    const Vec4 far = s.camera.InverseViewProjection() *
                                     Vec4(2.0f * x / size - 1.0f, 2.0f * y / size - 1.0f, 1.0f, 1.0f);
                    const Vec3 ray = (Vec3(far.x / far.w, far.y / far.w, far.z / far.w) - eye).Normalized();
                    Vec3 n_box;
                    Vec3 n_wall;
                    const f32 on_box = Hit(box, eye, ray, 0.0f, &n_box);
                    const f32 on_wall = Hit(wall, eye, ray, 0.0f, &n_wall);
                    if (on_box >= 0.0f && (on_wall < 0.0f || on_box < on_wall))
                    {
                        const Vec3 q = eye + ray * on_box;
                        reach.Push(n_box.Dot((lamp - q).Normalized()) > 0.05f ? Reach::Lit : Reach::Edge);
                        continue;
                    }
                    if (on_wall < 0.0f)
                    {
                        reach.Push(Reach::Nothing);
                        continue;
                    }
                    const Vec3 q = eye + ray * on_wall;
                    if (n_wall.Dot(d) > -0.5f)  // a side of the slab
                    {
                        reach.Push(Reach::Edge);
                        continue;
                    }
                    const Vec3 to = (lamp - q).Normalized();
                    Vec3 unused;
                    const bool grown = Hit(box, q, to, kMargin, &unused) >= 0.0f;
                    const bool shrunk = Hit(box, q, to, -kMargin, &unused) >= 0.0f;
                    reach.Push(grown != shrunk ? Reach::Edge : shrunk ? Reach::Shadowed : Reach::Lit);
                }
                u32 lit = 0;
                u32 shadowed = 0;
                u32 wrong = 0;
                for (u32 y = 2; y + 2 < kSunSize; ++y)
                {
                    for (u32 x = 2; x + 2 < kSunSize; ++x)
                    {
                        const usize at = static_cast<usize>(y) * kSunSize + x;
                        bool same = reach[at] != Reach::Edge;
                        for (usize i = 0; i < 25; ++i)
                        {
                            same = same && reach[at + (i / 5) * kSunSize + i % 5 - 2 * kSunSize - 2] == reach[at];
                        }
                        if (!same || p.without[at] < 10)
                        {
                            continue;
                        }
                        if (reach[at] == Reach::Shadowed)
                        {
                            ++shadowed;
                            wrong += p.with[at] > 1 ? 1u : 0u;
                            continue;
                        }
                        lit += reach[at] == Reach::Lit ? 1u : 0u;
                        wrong += Abs(static_cast<i32>(p.with[at]) - static_cast<i32>(p.without[at])) > 1 ? 1u : 0u;
                    }
                }
                INFO("lit " << lit << " shadowed " << shadowed << " wrong " << wrong);
                CHECK(wrong == 0);
                CHECK(shadowed > 100);
                CHECK(lit > 2000);
            }
        }
    }
}

u32 CountAbove(const Vector<u8>& picture, u8 level)
{
    u32 n = 0;
    for (const u8 v : picture)
    {
        n += v > level ? 1u : 0u;
    }
    return n;
}

u32 CountDifferent(const Pictures& p)
{
    u32 n = 0;
    for (usize i = 0; i < p.with.Size(); ++i)
    {
        n += Abs(static_cast<i32>(p.with[i]) - static_cast<i32>(p.without[i])) > 1 ? 1u : 0u;
    }
    return n;
}

TEST_CASE("A lamp in a closed room lights nothing outside it", "[rhi][gpu][shadows]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        gpu_test::BackendValidation validation(backend);
        rhi::DevicePtr device = MakeDevice(backend);
        if (!HasShadowShaders(device->Caps().shader_format))
        {
            continue;
        }
        for (const ShadowQuality quality : {ShadowQuality::Low, ShadowQuality::Medium, ShadowQuality::High})
        {
            INFO("quality " << static_cast<u32>(quality));
            SunScene s;
            REQUIRE(CreateEmpty(s, device.Get(), quality));
            // Walls, floor and ceiling around a room of 4, overlapping at its edges; a ground outside below it.
            Vector<ObjectId> walls;
            for (u32 face = 0; face < 6; ++face)
            {
                const u32 axis = face / 2;
                const f32 at = (face & 1) == 0 ? 2.25f : -2.25f;
                walls.Push(
                    Add(s, Block{Vec3(axis == 0 ? at : 0.0f, axis == 1 ? at : 0.0f, axis == 2 ? at : 0.0f),
                                 Vec3(axis == 0 ? 0.25f : 2.5f, axis == 1 ? 0.25f : 2.5f, axis == 2 ? 0.25f : 2.5f)}));
            }
            Add(s, Block{Vec3(0.0f, -4.0f, 0.0f), Vec3(10.0f, 0.25f, 10.0f)});
            s.camera = MakeLookAtCamera(Vec3(9.0f, 5.0f, 9.0f), Vec3(0, -2.0f, 0), Vec3(0, 1, 0));
            s.camera.aspect = 1.0f;
            s.camera.far_plane = 60.0f;
            const LightId id = AddLamp(s, Vec3(0.3f, 0.4f, -0.2f), 30.0f, 200.0f);
            const Pictures p = DrawBoth(s, id);
            CHECK(CountAbove(p.without, 20) > 2000);
            CHECK(CountAbove(p.with, 1) == 0);
            s.scene.RemoveObject(walls[3]);  // the floor of the room: now the ground below is lit
            CHECK(CountAbove(s.Draw(), 20) > 500);
        }
    }
}

TEST_CASE("A lamp nearer to a wall than anything casts, and a floor far from a lamp, shadow nothing of themselves",
          "[rhi][gpu][shadows]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        gpu_test::BackendValidation validation(backend);
        rhi::DevicePtr device = MakeDevice(backend);
        if (!HasShadowShaders(device->Caps().shader_format))
        {
            continue;
        }
        for (const ShadowQuality quality : {ShadowQuality::Low, ShadowQuality::Medium, ShadowQuality::High})
        {
            INFO("quality " << static_cast<u32>(quality));
            {
                SunScene s;
                REQUIRE(CreateEmpty(s, device.Get(), quality));
                Add(s, Block{Vec3(0.0f, 0.0f, -0.5f), Vec3(5.0f, 5.0f, 0.5f)});  // its face is z = 0
                s.camera = MakeLookAtCamera(Vec3(3.0f, 2.0f, 6.0f), Vec3(0, 0, 0), Vec3(0, 1, 0));
                s.camera.aspect = 1.0f;
                const Pictures p = DrawBoth(s, AddLamp(s, Vec3(0.0f, 0.0f, 0.02f), 10.0f, 4.0f));
                CHECK(CountAbove(p.without, 20) > 2000);
                CHECK(CountDifferent(p) == 0);
            }
            {
                // 14 m from the lamp the floor meets the light at 4 degrees: the worst case for a 16-bit map.
                SunScene s;
                REQUIRE(CreateEmpty(s, device.Get(), quality));
                Add(s, Block{Vec3(0.0f, -0.25f, -8.0f), Vec3(6.0f, 0.25f, 10.0f)});
                s.camera = MakeLookAtCamera(Vec3(0.0f, 8.0f, -2.0f), Vec3(0.0f, 0.0f, -10.0f), Vec3(0, 1, 0));
                s.camera.aspect = 1.0f;
                s.camera.far_plane = 60.0f;
                const Pictures p = DrawBoth(s, AddLamp(s, Vec3(0.0f, 1.0f, 0.0f), 30.0f, 400.0f));
                CHECK(CountAbove(p.without, 10) > 5000);
                CHECK(CountDifferent(p) == 0);
            }
        }
    }
}

}  // namespace point_shadow_test
