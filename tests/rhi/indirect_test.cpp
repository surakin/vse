// Indirect draws and dispatches on every GPU backend that has them, with validation on: a compute pass writes the
// arguments of the draw and of the dispatch that follows, and the result is read back.
#include "containers/vector.h"

#include <catch2/catch_test_macros.hpp>

#include "backend_fixture.h"
#include "fill.comp.dxil.inc"
#include "image_compare.h"
#include "indirect_args.comp.dxil.inc"
#include "render_target.h"
#include "rhi/rhi.h"
#include "triangle.frag.dxil.inc"
#include "triangle.vert.dxil.inc"

using namespace vse;
using namespace vse::rhi;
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
    DevicePtr device;
    ShaderHandle vs, fs, args_cs, fill_cs;
    PipelineHandle draw, write_args, fill;
    BindGroupLayoutHandle one;
    BufferHandle vb, ib, args, data;
    BindGroupHandle args_group, data_group;

    explicit IndirectScene(Backend backend) : device(gpu_test::CreateTestDevice(backend))
    {
        if (!device->Caps().indirect_draw || !device->Caps().indirect_dispatch)
        {
            SKIP("no indirect work on this backend");
        }
        const ShaderFormat format = device->Caps().shader_format;
        ShaderDesc sd;
        sd.stage = ShaderStage::Vertex;
        sd.SetCode(shaders::kTriangleVertShader.For(format));
        vs = device->CreateShader(sd);
        sd.stage = ShaderStage::Fragment;
        sd.SetCode(shaders::kTriangleFragShader.For(format));
        fs = device->CreateShader(sd);
        sd.stage = ShaderStage::Compute;
        sd.SetCode(shaders::kIndirectArgsCompShader.For(format));
        args_cs = device->CreateShader(sd);
        sd.SetCode(shaders::kFillCompShader.For(format));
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

        BindingDesc entry = {0, BindingType::StorageBuffer, ShaderStage::Compute, 1, 4};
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
    // With `own` valid, the records come from that buffer (uploaded by the CPU, `stride` apart) instead.
    Image DrawWith(const u32 (&words)[5], bool indexed, u32 count, BufferHandle own = BufferHandle(), u32 stride = 0)
    {
        gpu_test::RenderTarget target(device.Get(), kIndirectSize, kIndirectSize);
        REQUIRE(target.Valid());
        device->BeginFrame();
        CommandList* list = device->CreateCommandList();
        list->Begin();
        list->Barrier(vb, ResourceState::CopyDst, ResourceState::VertexBuffer);
        list->Barrier(ib, ResourceState::CopyDst, ResourceState::IndexBuffer);
        if (own.IsValid())
        {
            list->Barrier(own, ResourceState::CopyDst, ResourceState::IndirectArgument);
        }
        else
        {
            WriteArgs(list, ResourceState::Undefined, words);
        }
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
            list->DrawIndexedIndirect(own.IsValid() ? own : args, 0, count,
                                      own.IsValid() ? stride : static_cast<u32>(sizeof(IndirectDrawIndexedArgs)));
        }
        else
        {
            list->DrawIndirect(own.IsValid() ? own : args, 0, count,
                               own.IsValid() ? stride : static_cast<u32>(sizeof(IndirectDrawArgs)));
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

TEST_CASE("A device that draws indirectly says how much", "[rhi][gpu][indirect]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        gpu_test::BackendValidation validation(backend);
        IndirectScene s(backend);
        const DeviceCaps& caps = s.device->Caps();
        CHECK(caps.indirect_draw);
        CHECK(caps.indirect_dispatch);
        CHECK(caps.max_draw_indirect_count >= 1);
        CHECK((caps.multi_draw_indirect || caps.max_draw_indirect_count == 1));
    }
}

TEST_CASE("A compute pass decides how much an indirect draw draws", "[rhi][gpu][indirect]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        gpu_test::BackendValidation validation(backend);
        IndirectScene s(backend);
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
}

TEST_CASE("A compute pass decides how much an indirect indexed draw draws", "[rhi][gpu][indirect]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        gpu_test::BackendValidation validation(backend);
        IndirectScene s(backend);
        // index_count, instance_count, first_index, vertex_offset, first_instance
        const Image drawn = s.DrawWith({3, 1, 0, 0, 0}, true, 1);
        CHECK(IndirectIsRed(drawn, 8, 8));
        const Image none = s.DrawWith({0, 1, 0, 0, 0}, true, 1);
        CHECK(IndirectIsBackground(none, 8, 8));
    }
}

TEST_CASE("Each record of a multi-draw is read a stride after the one before", "[rhi][gpu][indirect]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        gpu_test::BackendValidation validation(backend);
        IndirectScene s(backend);
        if (!s.device->Caps().multi_draw_indirect)
        {
            SKIP("one draw per call on this device");
        }
        for (const bool indexed : {false, true})
        {
            // Two records 32 bytes apart, wider than either kind: the first draws nothing, the second the triangle.
            const u32 records[16] = {3, 0, 0, 0, 0, 0, 0, 0, 3, 1, 0, 0, 0, 0, 0, 0};
            BufferDesc bd;
            bd.size = sizeof(records);
            bd.usage = BufferUsage::Indirect | BufferUsage::CopyDst;
            const BufferHandle own = s.device->CreateBuffer(bd);
            REQUIRE(s.device->UploadBuffer(own, 0, records, sizeof(records)).ok);
            const Image image = s.DrawWith({0, 0, 0, 0, 0}, indexed, 2, own, 32);
            CHECK(IndirectIsRed(image, 8, 8));
            s.device->DestroyBuffer(own);
        }
    }
}

TEST_CASE("An indirect dispatch runs the group count an earlier dispatch computed", "[rhi][gpu][indirect]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        gpu_test::BackendValidation validation(backend);
        IndirectScene s(backend);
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
}
