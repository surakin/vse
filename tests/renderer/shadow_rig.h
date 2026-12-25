#pragma once
// Shared by the shadow pass's tests on the null and on a real device: a scene of rigid casters, a depth texture, one
// call that gathers and draws, and the depths a small rasterizer on the CPU gives for the same triangles.
#include <catch2/catch_test_macros.hpp>

#include "gbuffer.frag.perm.inc"
#include "gbuffer.vert.perm.inc"

#include "algorithm.h"
#include "containers/span.h"
#include "containers/unique_ptr.h"
#include "containers/vector.h"
#include "cstr/mem_ops.h"
#include "lang/initializer_list.h"
#include "lang/scalar.h"
#include "mem/arena_allocator.h"
#include "renderer/camera.h"
#include "renderer/device_resources.h"
#include "renderer/frame_data.h"
#include "renderer/gbuffer.h"
#include "renderer/gpu_timer.h"
#include "renderer/material.h"
#include "renderer/mesh.h"
#include "renderer/render_graph.h"
#include "renderer/render_scene.h"
#include "renderer/shadow_casters.h"
#include "renderer/shadow_pass.h"
#include "renderer/shadow_views.h"
#include "renderer/transient_pool.h"
#include "rhi/rhi.h"

namespace shadow_rig
{

using namespace vse;
using namespace vse::renderer;

constexpr u32 kMapW = 256;
constexpr u32 kMapH = 128;

struct ShadowRig
{
    rhi::Device* device = nullptr;
    rhi::Format format = rhi::Format::D16_UNorm;
    rhi::TextureHandle map;
    rhi::ResourceState map_state = rhi::ResourceState::Undefined;
    UniquePtr<MaterialSystem> sys;
    UniquePtr<FrameResources> frame;
    UniquePtr<TransientPool> pool;
    UniquePtr<ShadowCasters> casters;
    UniquePtr<ShadowPass> pass;
    UniquePtr<GpuTimer> timer;
    MaterialId plain;
    MaterialId colored;
    MaterialId two_sided;
    i32 bias = 0;
    f32 slope = 0.0f;
    u32 width = kMapW;  // set before Create
    u32 height = kMapH;
    u64 number = 0;

    void Create(rhi::Device* d, rhi::Format map_format, DeviceResources* resources = nullptr)
    {
        device = d;
        format = map_format;
        MaterialSystemDesc md;
        md.resources = resources;
        sys = MakeUnique<MaterialSystem>(device, md);
        frame = MakeUnique<FrameResources>(device, 16u, 4u, 4u, kDefaultFrameInstances, 32u, 4u);
        pool = MakeUnique<TransientPool>(device, TransientPoolDesc{});
        casters = MakeUnique<ShadowCasters>(sys.Get(), frame.Get());
        pass = MakeUnique<ShadowPass>(device, sys.Get(), frame.Get());
        timer = MakeUnique<GpuTimer>(device);
        REQUIRE(frame->RegisterWith(resources));
        REQUIRE(pool->RegisterWith(resources));
        REQUIRE(pass->RegisterWith(resources));
        REQUIRE(timer->RegisterWith(resources));
        const GBufferTemplates templates = CreateGBufferTemplates(sys.Get());
        plain = CreateGBufferMaterial(sys.Get(), templates, GBufferOptions{}, "plain");
        GBufferOptions color;
        color.vertex_color = true;
        colored = CreateGBufferMaterial(sys.Get(), templates, color, "colored");
        MaterialTemplateDesc both;
        both.name = "two sided";
        ReflectionError error;
        PermutationKey key;
        REQUIRE(MakePermutationKey(shaders::kGbufferVertPermutations, nullptr, 0, &key, &error));
        both.vertex = *FindPermutation(shaders::kGbufferVertPermutations, key, &error);
        both.fragment_permutations = &shaders::kGbufferFragPermutations;
        both.state.cull = rhi::CullMode::None;
        two_sided = sys->CreateMaterial(sys->CreateTemplate(both), PermutationKey{}, "two sided");
        REQUIRE(plain.IsValid());
        REQUIRE(colored.IsValid());
        REQUIRE(two_sided.IsValid());
        MakeMap();
    }
    ~ShadowRig()
    {
        DropMap();
        timer.Reset();
        pass.Reset();
        casters.Reset();
        pool.Reset();
        frame.Reset();
        sys.Reset();
    }
    void MakeMap()
    {
        rhi::TextureDesc td;
        td.width = width;
        td.height = height;
        td.format = format;
        td.usage = rhi::TextureUsage::DepthAttachment | rhi::TextureUsage::Sampled | rhi::TextureUsage::CopySrc;
        map = device->CreateTexture(td);
        map_state = rhi::ResourceState::Undefined;
        REQUIRE(map.IsValid());
    }
    void DropMap()
    {
        if (map.IsValid())
        {
            device->DestroyTexture(map);
        }
        map = {};
    }
    // Makes the meshes drawable, also after a reset.
    void Ready(InitializerList<GpuMesh*> meshes)
    {
        device->BeginFrame();
        rhi::CommandList* list = device->CreateCommandList();
        list->Begin();
        for (GpuMesh* mesh : meshes)
        {
            mesh->RecordPrepare(list);
        }
        list->End();
        rhi::CommandList* lists[] = {list};
        REQUIRE(device->Submit(lists, 1) != 0);
        device->EndFrame();
        for (GpuMesh* mesh : meshes)
        {
            mesh->MarkReady();
        }
    }
    // One frame that draws `tiles` into the map.
    void Draw(const RenderScene& scene, vse::Span<const ShadowView> views, vse::Span<const ShadowTile> tiles, bool keep)
    {
        device->BeginFrame();
        sys->BeginFrame(number);
        sys->FlushMaterials();
        frame->BeginFrame(number);
        pool->BeginFrame(number);
        casters->Gather(scene, views, nullptr);
        frame->Flush();
        ArenaAllocator arena(1u << 20);
        RenderGraph graph(&arena, RenderGraphDesc{});
        ShadowTarget target;
        target.depth = graph.ImportTexture("map", map, map_state, rhi::ResourceState::ShaderRead, false);
        target.format = format;
        target.width = width;
        target.height = height;
        target.keep_contents = keep;
        target.depth_bias = bias;
        target.depth_bias_slope = slope;
        pass->AddToGraph(&graph, target, scene, *casters, nullptr, views, tiles);
        rhi::CommandList* list = device->CreateCommandList();
        list->Begin();
        timer->BeginFrame(&graph, number);
        REQUIRE(graph.Execute(pool.Get(), list));
        timer->EndFrame(graph, number);
        list->End();
        rhi::CommandList* lists[] = {list};
        REQUIRE(device->Submit(lists, 1) != 0);
        pool->EndFrame();
        device->EndFrame();
        map_state = rhi::ResourceState::ShaderRead;
        ++number;
    }
    // The map's texels as depths from 0 to 1.
    Vector<f32> Read()
    {
        device->WaitIdle();
        const usize texels = static_cast<usize>(width) * height;
        Vector<f32> out;
        out.Resize(texels);
        if (format == rhi::Format::D16_UNorm)
        {
            Vector<u16> raw;
            raw.Resize(texels);
            REQUIRE(
                device->ReadbackTexture(map, 0, 0, raw.Data(), texels * sizeof(u16), rhi::ResourceState::ShaderRead));
            for (usize i = 0; i < texels; ++i)
            {
                out[i] = static_cast<f32>(raw[i]) / 65535.0f;
            }
            return out;
        }
        REQUIRE(device->ReadbackTexture(map, 0, 0, out.Data(), texels * sizeof(f32), rhi::ResourceState::ShaderRead));
        return out;
    }
};

inline Vec3 PositionOf(const MeshData& mesh, u32 index)
{
    const byte* indices = static_cast<const byte*>(mesh.Indices());
    u32 vertex = 0;
    if (mesh.IndexFormat() == rhi::IndexType::UInt16)
    {
        u16 narrow = 0;
        MemCopy(&narrow, indices + static_cast<usize>(index) * 2, 2);
        vertex = narrow;
    }
    else
    {
        MemCopy(&vertex, indices + static_cast<usize>(index) * 4, 4);
    }
    f32 p[3];  // the standard layouts start with the position
    MemCopy(p, static_cast<const byte*>(mesh.Vertices()) + static_cast<usize>(vertex) * mesh.Layout().stride, 12);
    return Vec3(p[0], p[1], p[2]);
}

// What the reference draws: the triangles of a triangle-list mesh, or of a part of it, where they stand.
struct Shape
{
    Vector<Vec3> corners;  // three a triangle

    explicit Shape(const MeshData& mesh, const Mat4& transform = Mat4::Identity(), u32 first_index = 0,
                   u32 index_count = 0)  // 0: all
    {
        const u32 count = index_count != 0 ? index_count : mesh.IndexCount();
        for (u32 i = first_index; i < first_index + count; ++i)
        {
            const Vec3 p = PositionOf(mesh, i);
            const Vec4 at = transform * Vec4(p.x, p.y, p.z, 1.0f);
            corners.Push(Vec3(at.x, at.y, at.z));
        }
    }
};

// The nearest depth of the shapes at a point of a tile, in texels from its corner; 1 where there is none. Both sides of
// a triangle count. `slope` receives how much the depth changes over one texel there.
inline f32 DepthAt(vse::Span<const Shape> shapes, const ShadowView& view, const rhi::ScissorRect& tile, f32 x, f32 y,
                   f32* slope)
{
    f32 nearest = 1.0f;
    *slope = 0.0f;
    for (const Shape& shape : shapes)
    {
        for (usize i = 0; i < shape.corners.Size(); i += 3)
        {
            f32 px[3], py[3], pz[3];
            for (u32 k = 0; k < 3; ++k)
            {
                const Vec3 p = shape.corners[i + k];
                const Vec4 c = view.view_projection * Vec4(p.x, p.y, p.z, 1.0f);
                px[k] = (c.x / c.w * 0.5f + 0.5f) * static_cast<f32>(tile.width);
                py[k] = (c.y / c.w * 0.5f + 0.5f) * static_cast<f32>(tile.height);
                pz[k] = c.z / c.w;
            }
            const f32 area = (px[1] - px[0]) * (py[2] - py[0]) - (px[2] - px[0]) * (py[1] - py[0]);
            if (Abs(area) < 1e-3f)
            {
                continue;  // seen from its edge
            }
            const f32 b1 = ((x - px[0]) * (py[2] - py[0]) - (px[2] - px[0]) * (y - py[0])) / area;
            const f32 b2 = ((px[1] - px[0]) * (y - py[0]) - (x - px[0]) * (py[1] - py[0])) / area;
            if (b1 < 0.0f || b2 < 0.0f || b1 + b2 > 1.0f)
            {
                continue;
            }
            const f32 z1 = pz[1] - pz[0];
            const f32 z2 = pz[2] - pz[0];
            const f32 z = pz[0] + b1 * z1 + b2 * z2;
            if (z < nearest)
            {
                nearest = z;
                const f32 dx = (z1 * (py[2] - py[0]) - z2 * (py[1] - py[0])) / area;
                const f32 dy = (z2 * (px[1] - px[0]) - z1 * (px[2] - px[0])) / area;
                *slope = Max(Abs(dx), Abs(dy));
            }
        }
    }
    return nearest;
}

struct Difference
{
    u32 compared = 0;
    u32 covered = 0;  // of those, the texels something was drawn into
    u32 skipped = 0;  // at an edge, where the GPU's rounding of positions decides
    u32 wrong = 0;
    f32 worst = 0.0f;
};

// Compares a tile of the map with the reference.
inline Difference Compare(const Vector<f32>& map, vse::Span<const Shape> shapes, const ShadowView& view,
                          const rhi::ScissorRect& tile)
{
    Difference out;
    for (u32 y = 0; y < tile.height; ++y)
    {
        for (u32 x = 0; x < tile.width; ++x)
        {
            const f32 cx = static_cast<f32>(x) + 0.5f;
            const f32 cy = static_cast<f32>(y) + 0.5f;
            f32 slope = 0.0f;
            const f32 want = DepthAt(shapes, view, tile, cx, cy, &slope);
            const f32 tolerance = 2.0f / 65535.0f + slope / 64.0f;
            bool edge = false;
            for (const f32 d : {-0.03f, 0.03f})
            {
                f32 unused = 0.0f;
                edge = edge || Abs(DepthAt(shapes, view, tile, cx + d, cy + d, &unused) - want) > 0.06f * slope + 1e-4f;
                edge = edge || Abs(DepthAt(shapes, view, tile, cx - d, cy + d, &unused) - want) > 0.06f * slope + 1e-4f;
            }
            if (edge)
            {
                ++out.skipped;
                continue;
            }
            const usize at = (static_cast<usize>(tile.y) + y) * kMapW + static_cast<usize>(tile.x) + x;
            const f32 error = Abs(map[at] - want);
            ++out.compared;
            out.covered += want < 1.0f ? 1u : 0u;
            out.wrong += error > tolerance ? 1u : 0u;
            out.worst = Max(out.worst, error);
        }
    }
    return out;
}

inline ShadowView SunOver(const Vec3& to_light, f32 radius)
{
    SunViewDesc d;
    d.to_light = to_light;
    d.sphere.center = Vec3(0, 0, 0);
    d.sphere.radius = radius;
    d.tile_size = 128;
    return SunShadowView(d);
}

inline RenderObjectDesc Object(const GpuMesh& mesh, MaterialId material, const Mat4& transform)
{
    RenderObjectDesc od;
    od.mesh = &mesh;
    od.material = material.index;
    od.transform = transform;
    return od;
}

template <typename T, usize N> vse::Span<const T> Of(const T (&items)[N])
{
    return vse::Span<const T>(items, N);
}

}  // namespace shadow_rig
