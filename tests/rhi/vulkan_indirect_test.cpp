// Indirect draws and dispatches on a real device with validation and synchronization validation: a compute pass writes
// the arguments of the draw and of the dispatch that follows, and the result is read back.
#include "containers/vector.h"

#include <catch2/catch_test_macros.hpp>

#include "fill.comp.spv.inc"
#include "gpu_fixture.h"
#include "image_compare.h"
#include "indirect_args.comp.spv.inc"
#include "render_target.h"
#include "rhi/rhi.h"
#include "rhi/vulkan/vulkan_device.h"
#include "triangle.frag.spv.inc"
#include "triangle.vert.spv.inc"

using namespace vse;
using namespace vse::rhi;
using namespace vse::rhi::vulkan;
using gpu_test::Image;

namespace
{

constexpr u32 kIndirectSize = 16;

struct IndirectVertex
{
    float x, y, r, g, b;
};

struct IndirectScene
{
    gpu_test::GpuFixture fx;
    VulkanDevicePtr device;
    ShaderHandle vs, fs, args_cs, fill_cs;
    PipelineHandle draw, write_args, fill;
    BindGroupLayoutHandle one;
    BufferHandle vb, ib, args, data;
    BindGroupHandle args_group, data_group;

    IndirectScene()
    {
        fx.RequireValidation();
        DeviceCreateInfo info;
        info.validation = ValidationSetting::On;
        info.sync_validation = true;
        info.pipeline_cache = false;
        device = VulkanDevice::Create(info);
        if (device == nullptr)
        {
            SKIP("no suitable Vulkan device");
        }
        ShaderDesc sd;
        sd.stage = ShaderStage::Vertex;
        sd.SetCode(SpirvBlob(shaders::kTriangleVertSpv, shaders::kTriangleVertSpvWordCount));
        vs = device->CreateShader(sd);
        sd.stage = ShaderStage::Fragment;
        sd.SetCode(SpirvBlob(shaders::kTriangleFragSpv, shaders::kTriangleFragSpvWordCount));
        fs = device->CreateShader(sd);
        sd.stage = ShaderStage::Compute;
        sd.SetCode(SpirvBlob(shaders::kIndirectArgsCompSpv, shaders::kIndirectArgsCompSpvWordCount));
        args_cs = device->CreateShader(sd);
        sd.SetCode(SpirvBlob(shaders::kFillCompSpv, shaders::kFillCompSpvWordCount));
        fill_cs = device->CreateShader(sd);

        VertexBindingDesc binding = {sizeof(IndirectVertex), false};
        VertexAttributeDesc attributes[2] = {{0, 0, VertexFormat::Float2, 0}, {1, 0, VertexFormat::Float3, 8}};
        GraphicsPipelineDesc gp;
        gp.vertex_shader = vs;
        gp.fragment_shader = fs;
        gp.vertex_bindings = rhi::Span<VertexBindingDesc>(&binding, 1);
        gp.vertex_attributes = rhi::Span<VertexAttributeDesc>(attributes, 2);
        gp.cull_mode = CullMode::None;
        gp.color_targets[0].format = Format::RGBA8_UNorm;
        gp.color_target_count = 1;
        draw = device->CreateGraphicsPipeline(gp);

        BindingDesc entry = {0, BindingType::StorageBuffer, ShaderStage::Compute, 1};
        BindGroupLayoutDesc ld;
        ld.entries = rhi::Span<BindingDesc>(&entry, 1);
        one = device->CreateBindGroupLayout(ld);
        ComputePipelineDesc cp;
        cp.bind_group_layouts[0] = one;
        cp.bind_group_layout_count = 1;
        cp.shader = args_cs;
        cp.push_constant_bytes = 20;
        write_args = device->CreateComputePipeline(cp);
        cp.shader = fill_cs;
        cp.push_constant_bytes = 8;
        fill = device->CreateComputePipeline(cp);

        // One triangle covering the whole target, as an array and as three indices.
        const IndirectVertex tri[3] = {{-1, -1, 1, 0, 0}, {3, -1, 1, 0, 0}, {-1, 3, 1, 0, 0}};
        const u16 idx[3] = {0, 1, 2};
        BufferDesc bd;
        bd.size = sizeof(tri);
        bd.usage = BufferUsage::Vertex | BufferUsage::CopyDst;
        bd.location = MemoryLocation::GpuOnly;
        vb = device->CreateBuffer(bd);
        REQUIRE(device->UploadBuffer(vb, 0, tri, sizeof(tri)).ok);
        bd.size = sizeof(idx);
        bd.usage = BufferUsage::Index | BufferUsage::CopyDst;
        ib = device->CreateBuffer(bd);
        REQUIRE(device->UploadBuffer(ib, 0, idx, sizeof(idx)).ok);
        bd.size = 256;
        bd.usage = BufferUsage::Storage | BufferUsage::Indirect | BufferUsage::CopySrc | BufferUsage::CopyDst;
        args = device->CreateBuffer(bd);
        bd.size = 4096;
        bd.usage = BufferUsage::Storage | BufferUsage::CopySrc | BufferUsage::CopyDst;
        data = device->CreateBuffer(bd);
        REQUIRE((vs.IsValid() && fs.IsValid() && draw.IsValid() && write_args.IsValid() && fill.IsValid()));
        REQUIRE((vb.IsValid() && ib.IsValid() && args.IsValid() && data.IsValid()));
        BindGroupEntry e;
        e.binding = 0;
        BindGroupDesc gd;
        gd.layout = one;
        gd.entries = rhi::Span<BindGroupEntry>(&e, 1);
        e.buffer = args;
        args_group = device->CreateBindGroup(gd);
        e.buffer = data;
        data_group = device->CreateBindGroup(gd);
    }

    ~IndirectScene()
    {
        if (device == nullptr)
        {
            return;
        }
        device->WaitIdle();
        device->DestroyBindGroup(args_group);
        device->DestroyBindGroup(data_group);
        device->DestroyBuffer(vb);
        device->DestroyBuffer(ib);
        device->DestroyBuffer(args);
        device->DestroyBuffer(data);
        device->DestroyPipeline(draw);
        device->DestroyPipeline(write_args);
        device->DestroyPipeline(fill);
        device->DestroyBindGroupLayout(one);
        device->DestroyShader(vs);
        device->DestroyShader(fs);
        device->DestroyShader(args_cs);
        device->DestroyShader(fill_cs);
        device.Reset();
    }

    // A compute pass writes `words` into the argument buffer, then the buffer moves to IndirectArgument.
    void WriteArgs(CommandList* list, ResourceState from, const u32 (&words)[5])
    {
        list->Barrier(args, from, ResourceState::ShaderWrite);
        list->SetPipeline(write_args);
        list->SetBindGroup(0, args_group);
        list->SetPushConstants(0, words, sizeof(words));
        list->Dispatch(1, 1, 1);
        list->Barrier(args, ResourceState::ShaderWrite, ResourceState::IndirectArgument);
    }

    // Draws with arguments the GPU wrote: `words` are the draw's, `indexed` picks the call, `count` the draw count.
    Image DrawWith(const u32 (&words)[5], bool indexed, u32 count)
    {
        gpu_test::RenderTarget target(device.Get(), kIndirectSize, kIndirectSize);
        REQUIRE(target.Valid());
        device->BeginFrame();
        CommandList* list = device->CreateCommandList();
        list->Begin();
        list->Barrier(vb, ResourceState::CopyDst, ResourceState::VertexBuffer);
        list->Barrier(ib, ResourceState::CopyDst, ResourceState::IndexBuffer);
        WriteArgs(list, ResourceState::Undefined, words);
        list->Barrier(target.Texture(), ResourceState::Undefined, ResourceState::ColorAttachment);
        RenderingDesc pass;
        pass.color_count = 1;
        pass.color[0].texture = target.Texture();
        pass.color[0].clear_color[0] = pass.color[0].clear_color[1] = pass.color[0].clear_color[2] = 0.2f;
        pass.color[0].clear_color[3] = 1.0f;
        list->BeginRendering(pass);
        list->SetPipeline(draw);
        list->SetViewport(Viewport{0, 0, static_cast<f32>(kIndirectSize), static_cast<f32>(kIndirectSize), 0.0f, 1.0f});
        list->SetScissor(ScissorRect{0, 0, kIndirectSize, kIndirectSize});
        list->SetVertexBuffer(0, vb, 0);
        if (indexed)
        {
            list->SetIndexBuffer(ib, 0, IndexType::UInt16);
            list->DrawIndexedIndirect(args, 0, count, sizeof(IndirectDrawIndexedArgs));
        }
        else
        {
            list->DrawIndirect(args, 0, count, sizeof(IndirectDrawArgs));
        }
        list->EndRendering();
        list->End();
        CommandList* lists[] = {list};
        REQUIRE(device->Submit(lists, 1) != 0);
        device->EndFrame();
        device->WaitIdle();
        Image image;
        REQUIRE(target.Readback(&image));
        return image;
    }
};

bool IndirectIsRed(const Image& image, u32 x, u32 y)
{
    const vse::byte* p = image.Pixel(x, y);
    return p[0] > 200 && p[1] < 50 && p[2] < 50;
}

bool IndirectIsBackground(const Image& image, u32 x, u32 y)
{
    const vse::byte* p = image.Pixel(x, y);
    return p[0] > 40 && p[0] < 70 && p[1] > 40 && p[1] < 70;
}

}  // namespace

TEST_CASE("The Vulkan device reports indirect work", "[rhi][vulkan][gpu][indirect]")
{
    IndirectScene s;
    const DeviceCaps& caps = s.device->Caps();
    CHECK(caps.indirect_draw);
    CHECK(caps.indirect_dispatch);
    CHECK(caps.max_draw_indirect_count >= 1);
    CHECK((caps.multi_draw_indirect || caps.max_draw_indirect_count == 1));
}

TEST_CASE("A compute pass decides how much an indirect draw draws", "[rhi][vulkan][gpu][indirect]")
{
    IndirectScene s;
    s.fx.ExpectErrors(0);
    // vertex_count, instance_count, first_vertex, first_instance
    const Image drawn = s.DrawWith({3, 1, 0, 0, 0}, false, 1);
    CHECK(IndirectIsRed(drawn, 8, 8));
    CHECK(IndirectIsRed(drawn, 2, 2));
    // The GPU wrote zero instances: nothing is drawn.
    const Image none = s.DrawWith({3, 0, 0, 0, 0}, false, 1);
    CHECK(IndirectIsBackground(none, 8, 8));
    // A draw count of zero draws nothing whatever the arguments say.
    const Image zero = s.DrawWith({3, 1, 0, 0, 0}, false, 0);
    CHECK(IndirectIsBackground(zero, 8, 8));
}

TEST_CASE("A compute pass decides how much an indirect indexed draw draws", "[rhi][vulkan][gpu][indirect]")
{
    IndirectScene s;
    s.fx.ExpectErrors(0);
    // index_count, instance_count, first_index, vertex_offset, first_instance
    const Image drawn = s.DrawWith({3, 1, 0, 0, 0}, true, 1);
    CHECK(IndirectIsRed(drawn, 8, 8));
    const Image none = s.DrawWith({0, 1, 0, 0, 0}, true, 1);
    CHECK(IndirectIsBackground(none, 8, 8));
}

TEST_CASE("An indirect dispatch runs the group count an earlier dispatch computed", "[rhi][vulkan][gpu][indirect]")
{
    IndirectScene s;
    s.fx.ExpectErrors(0);
    constexpr u32 kWords = 1024;
    Vector<u32> zeros;
    zeros.Resize(kWords);
    for (u32 i = 0; i < kWords; ++i)
    {
        zeros[i] = 0;
    }
    REQUIRE(s.device->UploadBuffer(s.data, 0, zeros.Data(), kWords * 4).ok);
    s.device->BeginFrame();
    CommandList* list = s.device->CreateCommandList();
    list->Begin();
    s.WriteArgs(list, ResourceState::Undefined, {4, 1, 1, 0, 0});  // four workgroups of 64
    list->Barrier(s.data, ResourceState::CopyDst, ResourceState::ShaderWrite);
    list->SetPipeline(s.fill);
    list->SetBindGroup(0, s.data_group);
    const u32 push[2] = {3, kWords};  // out[i] = 3 * i, for every i the dispatch reaches
    list->SetPushConstants(0, push, sizeof(push));
    list->DispatchIndirect(s.args, 0);
    list->Barrier(s.data, ResourceState::ShaderWrite, ResourceState::CopySrc);
    list->End();
    CommandList* lists[] = {list};
    REQUIRE(s.device->Submit(lists, 1) != 0);
    s.device->EndFrame();
    s.device->WaitIdle();
    Vector<u32> got;
    got.Resize(kWords);
    REQUIRE(s.device->ReadbackBuffer(s.data, 0, got.Data(), kWords * 4));
    for (u32 i = 0; i < 256; ++i)
    {
        REQUIRE(got[i] == 3 * i);
    }
    for (u32 i = 256; i < kWords; ++i)
    {
        REQUIRE(got[i] == 0);  // the fifth workgroup never ran
    }
}
