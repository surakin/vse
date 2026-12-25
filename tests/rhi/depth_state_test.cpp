// Depth bias and depth clamp: what the null backend refuses, and on every GPU backend which of two surfaces at one
// depth passes the test, and what becomes of geometry outside the near and far planes.
#include <catch2/catch_test_macros.hpp>

#include "backend_fixture.h"
#include "containers/array.h"
#include "cube.frag.dxil.inc"
#include "cube.vert.dxil.inc"
#include "gpu_fixture.h"
#include "math/matrix.h"
#include "render_target.h"
#include "rhi/null/null_device.h"
#include "rhi/rhi.h"
#include "rhi/rhi_log.h"

using namespace vse;
using namespace vse::rhi;

namespace
{

constexpr u32 kDepthSize = 16;

struct DepthVertex
{
    f32 position[3];
    f32 normal[3];
    f32 uv[2];
};

// A quad over the whole target whose depth goes from `left` to `right`.
struct Quad
{
    f32 left;
    f32 right;
};

struct State
{
    CompareOp compare = CompareOp::Less;
    i32 bias = 0;
    f32 slope = 0.0f;
    bool clamp = false;
};

struct Step
{
    Quad quad;
    State state;
};

GraphicsPipelineDesc PipelineOf(const State& state, const VertexBindingDesc* binding, const VertexAttributeDesc* attrs)
{
    GraphicsPipelineDesc d;
    d.vertex_bindings = rhi::Span<VertexBindingDesc>(binding, 1);
    d.vertex_attributes = rhi::Span<VertexAttributeDesc>(attrs, 3);
    d.cull_mode = CullMode::None;
    d.depth_test = true;
    d.depth_write = true;
    d.depth_compare = state.compare;
    d.depth_bias = state.bias;
    d.depth_bias_slope = state.slope;
    d.depth_clamp = state.clamp;
    d.color_targets[0].format = Format::RGBA8_UNorm;
    d.color_target_count = 1;
    return d;
}

// Draws the steps in order over depth 1 and black, and returns how many pixels the last one covered: it alone is white.
u32 PixelsOfLast(Device* device, vse::Span<const Step> steps)
{
    gpu_test::RenderTarget target(device, kDepthSize, kDepthSize);
    REQUIRE(target.Valid());
    TextureDesc td;
    td.width = kDepthSize;
    td.height = kDepthSize;
    td.format = device->Caps().depth_format;
    td.usage = TextureUsage::DepthAttachment;
    const TextureHandle depth = device->CreateTexture(td);
    REQUIRE(depth.IsValid());

    const ShaderHandle vs = CreateShaderFromSet(*device, shaders::kCubeVertShader, ShaderStage::Vertex);
    const ShaderHandle fs = CreateShaderFromSet(*device, shaders::kCubeFragShader, ShaderStage::Fragment);
    BindingDesc uniform{0, BindingType::UniformBuffer, ShaderStage::Vertex, 1};
    BindGroupLayoutDesc ld;
    ld.entries = rhi::Span<BindingDesc>(&uniform, 1);
    const BindGroupLayoutHandle layout = device->CreateBindGroupLayout(ld);

    BufferDesc bd;
    bd.size = 256;
    bd.usage = BufferUsage::Uniform;
    bd.location = MemoryLocation::CpuToGpu;
    const BufferHandle params = device->CreateBuffer(bd);
    const Mat4 identity = Mat4::Identity();
    MemCopy(device->MapBuffer(params), &identity, sizeof(identity));
    device->FlushMappedBuffer(params, 0, sizeof(identity));
    device->UnmapBuffer(params);
    BindGroupEntry entry;
    entry.binding = 0;
    entry.buffer = params;
    entry.size = sizeof(identity);
    BindGroupDesc gd;
    gd.layout = layout;
    gd.entries = rhi::Span<BindGroupEntry>(&entry, 1);
    const BindGroupHandle group = device->CreateBindGroup(gd);
    REQUIRE(group.IsValid());

    bd.size = steps.Size() * 6 * sizeof(DepthVertex);
    bd.usage = BufferUsage::Vertex;
    const BufferHandle vertices = device->CreateBuffer(bd);
    DepthVertex* v = static_cast<DepthVertex*>(device->MapBuffer(vertices));
    Vector<PipelineHandle> pipelines;
    const VertexBindingDesc binding{sizeof(DepthVertex), false};
    const VertexAttributeDesc attrs[3] = {
        {0, 0, VertexFormat::Float3, 0}, {1, 0, VertexFormat::Float3, 12}, {2, 0, VertexFormat::Float2, 24}};
    for (usize i = 0; i < steps.Size(); ++i)
    {
        const Quad& q = steps[i].quad;
        const f32 n = i + 1 == steps.Size() ? 1.0f : -1.0f;  // white, or black
        const f32 x[6] = {-1, 1, -1, -1, 1, 1};
        const f32 y[6] = {-1, -1, 1, 1, -1, 1};
        for (u32 k = 0; k < 6; ++k)
        {
            *v++ = DepthVertex{{x[k], y[k], x[k] < 0 ? q.left : q.right}, {n, n, n}, {0, 0}};
        }
        GraphicsPipelineDesc d = PipelineOf(steps[i].state, &binding, attrs);
        d.vertex_shader = vs;
        d.fragment_shader = fs;
        d.depth_format = td.format;
        d.bind_group_layouts[0] = layout;
        d.bind_group_layout_count = 1;
        pipelines.Push(device->CreateGraphicsPipeline(d));
        REQUIRE(pipelines[i].IsValid());
    }
    device->FlushMappedBuffer(vertices, 0, bd.size);
    device->UnmapBuffer(vertices);

    device->BeginFrame();
    CommandList* list = device->CreateCommandList();
    list->Begin();
    list->Barrier(target.Texture(), ResourceState::Undefined, ResourceState::ColorAttachment);
    list->Barrier(depth, ResourceState::Undefined, ResourceState::DepthAttachment);
    RenderingDesc rd;
    rd.color_count = 1;
    rd.color[0].texture = target.Texture();
    rd.color[0].load = LoadOp::Clear;
    rd.depth.texture = depth;
    rd.depth.load = LoadOp::Clear;
    rd.depth.clear_depth = 1.0f;
    list->BeginRendering(rd);
    list->SetViewport(Viewport{0, 0, kDepthSize, kDepthSize, 0.0f, 1.0f});
    list->SetScissor(ScissorRect{0, 0, kDepthSize, kDepthSize});
    for (usize i = 0; i < steps.Size(); ++i)
    {
        list->SetPipeline(pipelines[i]);
        list->SetBindGroup(0, group);
        list->SetVertexBuffer(0, vertices, i * 6 * sizeof(DepthVertex));
        list->Draw(6, 1, 0, 0);
    }
    list->EndRendering();
    list->End();
    device->Submit(&list, 1);
    device->EndFrame();
    device->WaitIdle();
    gpu_test::Image image;
    REQUIRE(target.Readback(&image));
    u32 count = 0;
    for (usize i = 0; i < image.rgba.Size(); i += 4)
    {
        count += image.rgba[i] > 200 ? 1 : 0;
    }
    for (const PipelineHandle p : pipelines)
    {
        device->DestroyPipeline(p);
    }
    device->DestroyBuffer(vertices);
    device->DestroyBindGroup(group);
    device->DestroyBuffer(params);
    device->DestroyBindGroupLayout(layout);
    device->DestroyShader(fs);
    device->DestroyShader(vs);
    device->DestroyTexture(depth);
    return count;
}

u32 PixelsOfLast(Device* device, InitializerList<Step> steps)
{
    Vector<Step> list;
    for (const Step& s : steps)
    {
        list.Push(s);
    }
    return PixelsOfLast(device, vse::Span<const Step>(list.Data(), list.Size()));
}

}  // namespace

TEST_CASE("The null backend refuses depth clamp where it is missing", "[rhi][null][depth]")
{
    const bool logging = LogRhi.Enabled();
    LogRhi.SetEnabled(false);
    for (const bool supported : {true, false})
    {
        NullDeviceOptions options;
        CHECK(options.caps.depth_clamp);
        options.caps.depth_clamp = supported;
        NullDevice device(options);
        GraphicsPipelineDesc d;
        d.vertex_shader = CreateShaderFromSet(device, shaders::kCubeVertShader, ShaderStage::Vertex);
        d.depth_format = Format::D32_Float;
        d.depth_test = true;
        d.depth_bias = 4;
        d.depth_bias_slope = 1.5f;
        CHECK(device.CreateGraphicsPipeline(d).IsValid());  // bias is always there
        d.depth_clamp = true;
        CHECK(device.CreateGraphicsPipeline(d).IsValid() == supported);
    }
    LogRhi.SetEnabled(logging);
}

TEST_CASE("Depth bias decides between two surfaces at one depth", "[rhi][gpu][depth]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        gpu_test::BackendValidation validation(backend);
        DevicePtr device = gpu_test::CreateTestDevice(backend);
        Device* d = device.Get();
        constexpr u32 kAll = kDepthSize * kDepthSize;
        const Quad flat{0.5f, 0.5f};
        const Quad tilted{0.4f, 0.6f};
        const State plain;
        CHECK(PixelsOfLast(d, {{flat, plain}, {flat, plain}}) == 0);  // equal is not less
        CHECK(PixelsOfLast(d, {{flat, plain}, {flat, {.bias = -16}}}) == kAll);
        CHECK(PixelsOfLast(d, {{flat, plain}, {flat, {.compare = CompareOp::Greater, .bias = 16}}}) == kAll);
        CHECK(PixelsOfLast(d, {{flat, plain}, {flat, {.compare = CompareOp::Greater, .bias = -16}}}) == 0);
        // The bias is written, not only tested.
        CHECK(PixelsOfLast(d, {{flat, {.bias = 16}}, {flat, plain}}) == kAll);
        // The slope part does nothing to a surface that faces the viewer and moves a tilted one.
        CHECK(PixelsOfLast(d, {{flat, plain}, {flat, {.slope = -2.0f}}}) == 0);
        CHECK(PixelsOfLast(d, {{tilted, plain}, {tilted, plain}}) == 0);
        CHECK(PixelsOfLast(d, {{tilted, plain}, {tilted, {.slope = -2.0f}}}) == kAll);
        CHECK(PixelsOfLast(d, {{tilted, plain}, {tilted, {.compare = CompareOp::Greater, .slope = 2.0f}}}) == kAll);
        // Two pixels' worth of a depth that changes by 0.2 over 16 pixels: more than one pixel's, less than three.
        const Quad nearer{0.4f - 0.0125f, 0.6f - 0.0125f};
        const Quad nearest{0.4f - 0.0375f, 0.6f - 0.0375f};
        CHECK(PixelsOfLast(d, {{nearer, plain}, {tilted, {.slope = -2.0f}}}) == kAll);
        CHECK(PixelsOfLast(d, {{nearest, plain}, {tilted, {.slope = -2.0f}}}) == 0);
    }
}

TEST_CASE("Depth clamp keeps what the near and far planes would cut", "[rhi][gpu][depth]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        gpu_test::BackendValidation validation(backend);
        DevicePtr device = gpu_test::CreateTestDevice(backend);
        if (!device->Caps().depth_clamp)
        {
            SKIP("the device has no depth clamp");
        }
        Device* d = device.Get();
        constexpr u32 kAll = kDepthSize * kDepthSize;
        const Quad before{-0.5f, -0.5f};
        const Quad behind{1.5f, 1.5f};
        const Quad crossing{-0.5f, 0.5f};
        const State plain;
        const State clamp{.clamp = true};
        CHECK(PixelsOfLast(d, {{before, plain}}) == 0);
        CHECK(PixelsOfLast(d, {{before, clamp}}) == kAll);
        CHECK(PixelsOfLast(d, {{crossing, plain}}) == kAll / 2);
        CHECK(PixelsOfLast(d, {{crossing, clamp}}) == kAll);
        CHECK(PixelsOfLast(d, {{behind, {.compare = CompareOp::LessEqual}}}) == 0);
        CHECK(PixelsOfLast(d, {{behind, {.compare = CompareOp::LessEqual, .clamp = true}}}) == kAll);
        // What is written is the plane's own depth: 0 in front of the near one.
        CHECK(PixelsOfLast(d, {{before, clamp}, {{0.0f, 0.0f}, {.compare = CompareOp::Equal}}}) == kAll);
    }
}
