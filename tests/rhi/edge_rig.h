// The scene the anti-aliasing tests look at: a turned white cube on black, so every edge is slanted, drawn through the
// scene frame into one of two 64 x 64 targets.
#pragma once

#include <catch2/catch_test_macros.hpp>

#include "gbuffer_rig.h"
#include "renderer/antialiasing.h"
#include "renderer/device_resources.h"
#include "renderer/scene_frame.h"
#include "rhi/device_host.h"

namespace edge_rig
{

using namespace vse;
using namespace vse::renderer;
using namespace gbuffer_rig;

constexpr u32 kEdgeSize = 64;

// A turned white cube on black: slanted edges.
struct EdgeScene
{
    rhi::Device* device = nullptr;
    DeviceResources resources;
    SceneFrame frame;
    GpuMesh cube;
    RenderScene scene{RenderSceneDesc{}};
    Camera camera = MakeLookAtCamera(Vec3(0, 0, 3), Vec3(0, 0, 0), Vec3(0, 1, 0));
    rhi::TextureHandle targets[2];
    ObjectId object;
    MaterialId material;

    // With a host and what made its device, settings changes that rebuild pipelines work.
    bool Create(rhi::Device* d, AntiAliasing method, rhi::DeviceHost* host = nullptr,
                const rhi::DeviceCreateInfo* info = nullptr, DeviceResources* registry = nullptr)
    {
        device = d;
        RenderSettings settings;
        settings.SetEnum(renderer::settings::kAntiAliasing, static_cast<u32>(method));
        SceneFrameSetup setup;
        setup.device = d;
        setup.resources = registry != nullptr ? registry : &resources;  // with a host, the one it tells
        setup.host = host;
        if (info != nullptr)
        {
            setup.create_info = *info;
        }
        setup.max_objects = 16;
        setup.max_lights = 4;
        setup.initial_settings = &settings;
        if (!frame.Create(setup))
        {
            return false;
        }
        MeshData data;
        if (MakeCubeMesh(1.0f, &data) != nullptr || !cube.Create(d, data, "cube"))
        {
            return false;
        }
        d->BeginFrame();
        rhi::CommandList* list = d->CreateCommandList();
        list->Begin();
        cube.RecordPrepare(list);
        list->End();
        rhi::CommandList* lists[] = {list};
        d->Submit(lists, 1);
        d->EndFrame();
        d->WaitIdle();
        cube.MarkReady();
        material = CreateGBufferMaterial(frame.Materials(), frame.Templates(), GBufferOptions{}, "cube");
        frame.Materials()->SetVec4(material, "emissive_color", Vec4(1.0f, 1.0f, 1.0f, 1.0f));
        RenderObjectDesc od;
        od.mesh = &cube;
        od.material = material.index;
        od.transform = ModelMatrix(Vec3(0, 0, 0), 1.0f, 0.4f);
        object = scene.AddObject(od);
        rhi::TextureDesc td;
        td.width = kEdgeSize;
        td.height = kEdgeSize;
        td.format = rhi::Format::RGBA8_SRGB;
        td.usage = rhi::TextureUsage::ColorAttachment | rhi::TextureUsage::CopySrc;
        targets[0] = d->CreateTexture(td);
        targets[1] = d->CreateTexture(td);
        return material.IsValid();
    }

    ~EdgeScene()
    {
        for (const rhi::TextureHandle target : targets)
        {
            if (target.IsValid())
            {
                device->DestroyTexture(target);
            }
        }
    }

    // Draws one frame into target `view` and returns its red channel.
    Vector<u8> Draw(u32 view = 0)
    {
        FrameTarget ft;
        ft.texture = targets[view];
        ft.width = kEdgeSize;
        ft.height = kEdgeSize;
        ft.format = rhi::Format::RGBA8_SRGB;
        ft.initial = rhi::ResourceState::Undefined;
        ft.final_state = rhi::ResourceState::CopySrc;
        REQUIRE(frame.Render(&scene, &camera, &ft) == FrameStatus::Ok);
        device->WaitIdle();
        Vector<byte> pixels;
        pixels.Resize(static_cast<usize>(kEdgeSize) * kEdgeSize * 4);
        REQUIRE(
            device->ReadbackTexture(targets[view], 0, 0, pixels.Data(), pixels.Size(), rhi::ResourceState::CopySrc));
        Vector<u8> red;
        for (usize i = 0; i < pixels.Size(); i += 4)
        {
            red.Push(static_cast<u8>(pixels[i]));
        }
        return red;
    }
};

}  // namespace edge_rig
