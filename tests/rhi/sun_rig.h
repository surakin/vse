// The scene the sun shadow tests look at: a turned box over a floor, drawn through the scene frame into one of two
// square targets, and where a ray says the sun reaches.
#pragma once

#include <catch2/catch_test_macros.hpp>

#include "gbuffer_rig.h"
#include "lang/initializer_list.h"
#include "renderer/antialiasing.h"
#include "renderer/device_resources.h"
#include "renderer/scene_frame.h"
#include "rhi/device_host.h"

namespace sun_rig
{

using namespace vse;
using namespace vse::renderer;
using namespace gbuffer_rig;

constexpr u32 kSunSize = 192;
constexpr f32 kBoxTurn = 0.4f;
constexpr f32 kFloorHalf = 8.0f;
constexpr f32 kBoxHalf = 1.0f;

// The direction toward a sun `degrees` above the horizon, behind the box as the camera sees it.
inline Vec3 SunAt(f32 degrees)
{
    const f32 up = degrees * 0.017453293f;
    return Vec3(Cos(up) * -0.8f, Sin(up), Cos(up) * -0.6f);
}

struct SunScene
{
    rhi::Device* device = nullptr;
    jobs::Scheduler* scheduler = nullptr;  // set before Create to cull on it
    DeviceResources resources;
    SceneFrame frame;
    GpuMesh cube;
    GpuMesh floor;
    RenderScene scene{RenderSceneDesc{}};
    Camera camera = MakeLookAtCamera(Vec3(1.0f, 7.0f, 6.0f), Vec3(0.5f, 0.3f, 0.5f), Vec3(0, 1, 0));
    rhi::TextureHandle targets[2];
    ObjectId box;
    ObjectId ground;
    LightId sun;
    MaterialId material;

    // With a host and what made its device, settings changes that rebuild pipelines work.
    bool Create(rhi::Device* d, ShadowQuality quality, AntiAliasing method, rhi::DeviceHost* host = nullptr,
                const rhi::DeviceCreateInfo* info = nullptr, DeviceResources* registry = nullptr,
                int gbuffer_layer = -1)
    {
        device = d;
        camera.aspect = 1.0f;
        camera.far_plane = 60.0f;
        RenderSettings settings;
        settings.SetEnum(renderer::settings::kAntiAliasing, static_cast<u32>(method));
        settings.SetEnum(renderer::settings::kShadows, static_cast<u32>(quality));
        SceneFrameSetup setup;
        setup.device = d;
        setup.resources = registry != nullptr ? registry : &resources;  // with a host, the one it tells
        setup.host = host;
        if (info != nullptr)
        {
            setup.create_info = *info;
        }
        setup.scheduler = scheduler;
        setup.max_objects = 16;
        setup.max_lights = 4;
        setup.gbuffer_layer = gbuffer_layer;
        setup.initial_settings = &settings;
        MeshData cube_data;
        MeshData floor_data;
        if (!frame.Create(setup) || MakeCubeMesh(1.0f, &cube_data) != nullptr ||
            MakePlaneMesh(2.0f * kFloorHalf, 2.0f * kFloorHalf, 4, 4, &floor_data) != nullptr ||
            !cube.Create(d, cube_data, "cube") || !floor.Create(d, floor_data, "floor"))
        {
            return false;
        }
        d->BeginFrame();
        rhi::CommandList* list = d->CreateCommandList();
        list->Begin();
        cube.RecordPrepare(list);
        floor.RecordPrepare(list);
        list->End();
        rhi::CommandList* lists[] = {list};
        d->Submit(lists, 1);
        d->EndFrame();
        d->WaitIdle();
        cube.MarkReady();
        floor.MarkReady();
        material = CreateGBufferMaterial(frame.Materials(), frame.Templates(), GBufferOptions{}, "white");
        frame.Materials()->SetFloat(material, "roughness", 1.0f);
        RenderObjectDesc od;
        od.mesh = &floor;
        od.material = material.index;
        ground = scene.AddObject(od);
        od.mesh = &cube;
        od.transform = ModelMatrix(Vec3(0, kBoxHalf, 0), 2.0f * kBoxHalf, kBoxTurn);
        box = scene.AddObject(od);
        Light light;
        light.direction = SunAt(45.0f);
        light.intensity = 0.8f;
        sun = scene.AddLight(light);
        rhi::TextureDesc td;
        td.width = kSunSize;
        td.height = kSunSize;
        td.format = rhi::Format::RGBA8_SRGB;
        td.usage = rhi::TextureUsage::ColorAttachment | rhi::TextureUsage::CopySrc;
        targets[0] = d->CreateTexture(td);
        targets[1] = d->CreateTexture(td);
        return material.IsValid();
    }

    void SetSun(const Vec3& to_light)
    {
        Light light = *scene.FindLight(sun);
        light.direction = to_light;
        scene.SetLight(sun, light);
    }

    ~SunScene()
    {
        for (const rhi::TextureHandle target : targets)
        {
            if (target.IsValid())
            {
                device->DestroyTexture(target);
            }
        }
    }

    // Draws one frame into target `view` and returns its red channel, or another one.
    Vector<u8> Draw(u32 view = 0, u32 channel = 0)
    {
        FrameTarget ft;
        ft.texture = targets[view];
        ft.width = kSunSize;
        ft.height = kSunSize;
        ft.format = rhi::Format::RGBA8_SRGB;
        ft.initial = rhi::ResourceState::Undefined;
        ft.final_state = rhi::ResourceState::CopySrc;
        REQUIRE(frame.Render(&scene, &camera, &ft) == FrameStatus::Ok);
        device->WaitIdle();
        Vector<byte> pixels;
        pixels.Resize(static_cast<usize>(kSunSize) * kSunSize * 4);
        REQUIRE(
            device->ReadbackTexture(targets[view], 0, 0, pixels.Data(), pixels.Size(), rhi::ResourceState::CopySrc));
        Vector<u8> red;
        for (usize i = 0; i < pixels.Size(); i += 4)
        {
            red.Push(static_cast<u8>(pixels[i + channel]));
        }
        return red;
    }
};

// Where a ray enters the box grown by `grow` on every side; negative when it misses. `face` gets the face's normal.
inline f32 HitBox(const Vec3& origin, const Vec3& direction, f32 grow, Vec3* face)
{
    const Mat4 to_world = ModelMatrix(Vec3(0, 0, 0), 1.0f, kBoxTurn);
    f32 enter = -1e30f;
    f32 leave = 1e30f;
    for (u32 a = 0; a < 3; ++a)
    {
        const Vec3 axis(to_world.col[a].x, to_world.col[a].y, to_world.col[a].z);
        const f32 o = (origin - Vec3(0, kBoxHalf, 0)).Dot(axis);
        const f32 d = direction.Dot(axis);
        const f32 half = kBoxHalf + grow;
        if (Abs(d) < 1e-7f)
        {
            if (Abs(o) > half)
            {
                return -1.0f;
            }
            continue;
        }
        const f32 near = (-half * (d > 0.0f ? 1.0f : -1.0f) - o) / d;
        const f32 far = (half * (d > 0.0f ? 1.0f : -1.0f) - o) / d;
        if (near > enter)
        {
            enter = near;
            *face = axis * (d > 0.0f ? -1.0f : 1.0f);
        }
        leave = FMin(leave, far);
    }
    return enter < leave && leave > 0.0f ? FMax(enter, 0.0f) : -1.0f;
}

enum class Reach
{
    Nothing,   // no surface
    Away,      // the surface faces away from the sun
    Shadowed,  // the box is between
    Lit,
    Edge,  // too near the shadow's edge to say
};

// What the sun does to the surface seen at a point of the picture, in pixels. `margin`: how far in metres the box may
// be out of place.
inline Reach ReachAt(const Camera& camera, const Vec3& to_light, f32 x, f32 y, f32 margin)
{
    const f32 size = static_cast<f32>(kSunSize);
    const Vec4 far = camera.InverseViewProjection() * Vec4(2.0f * x / size - 1.0f, 2.0f * y / size - 1.0f, 1.0f, 1.0f);
    const Vec3 ray = (Vec3(far.x / far.w, far.y / far.w, far.z / far.w) - camera.position).Normalized();
    Vec3 face;
    if (HitBox(camera.position, ray, 0.0f, &face) >= 0.0f)  // nothing is between the box and the sun
    {
        return face.Dot(to_light) > 0.02f ? Reach::Lit : face.Dot(to_light) < 0.0f ? Reach::Away : Reach::Edge;
    }
    if (ray.y >= 0.0f)
    {
        return Reach::Nothing;
    }
    const Vec3 p = camera.position + ray * (-camera.position.y / ray.y);
    if (Abs(p.x) > kFloorHalf || Abs(p.z) > kFloorHalf)
    {
        return Reach::Nothing;
    }
    const bool grown = HitBox(p, to_light, margin, &face) >= 0.0f;
    const bool shrunk = HitBox(p, to_light, -margin, &face) >= 0.0f;
    return grown != shrunk ? Reach::Edge : shrunk ? Reach::Shadowed : Reach::Lit;
}

struct Agreement
{
    u32 lit = 0;
    u32 shadowed = 0;
    u32 skipped = 0;
    u32 wrong = 0;
};

// Compares a picture with shadows with the same one without: black where the ray meets the box, unchanged where not.
// A pixel is skipped when another answer is within 2 pixels.
inline Agreement CompareWithRays(const Camera& camera, const Vec3& to_light, const Vector<u8>& with,
                                 const Vector<u8>& without, f32 margin)
{
    Agreement out;
    Vector<Reach> reach;
    for (u32 i = 0; i < kSunSize * kSunSize; ++i)
    {
        reach.Push(ReachAt(camera, to_light, static_cast<f32>(i % kSunSize) + 0.5f,
                           static_cast<f32>(i / kSunSize) + 0.5f, margin));
    }
    for (u32 y = 2; y + 2 < kSunSize; ++y)
    {
        for (u32 x = 2; x + 2 < kSunSize; ++x)
        {
            const usize at = static_cast<usize>(y) * kSunSize + x;
            const Reach here = reach[at];
            bool same = here != Reach::Edge;
            for (usize i = 0; i < 25; ++i)
            {
                same = same && reach[at + (i / 5) * kSunSize + i % 5 - 2 * kSunSize - 2] == here;
            }
            if (!same)
            {
                ++out.skipped;
                continue;
            }
            if (here == Reach::Shadowed)
            {
                ++out.shadowed;
                out.wrong += with[at] > 1 || without[at] < 20 ? 1u : 0u;
                continue;
            }
            out.lit += here == Reach::Lit ? 1u : 0u;
            out.wrong += Abs(static_cast<i32>(with[at]) - static_cast<i32>(without[at])) > 1 ? 1u : 0u;
        }
    }
    return out;
}

}  // namespace sun_rig
