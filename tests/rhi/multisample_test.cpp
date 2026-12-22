// Multisampled textures and pipelines: what each backend refuses, a pass whose sample counts differ, and a 4x target
// drawn with a triangle over half a pixel and read sample by sample.
#include <catch2/catch_test_macros.hpp>

#include "backend_fixture.h"
#include "gpu_fixture.h"
#include "msaa_read.comp.dxil.inc"
#include "msaa_test.frag.dxil.inc"
#include "msaa_test.vert.dxil.inc"
#include "rhi/null/null_device.h"
#include "rhi/rhi.h"
#include "rhi/rhi_log.h"
#include "rhi/vulkan/vulkan_device.h"

using namespace vse;
using namespace vse::rhi;

namespace
{

TextureDesc Target(u32 samples, TextureUsage usage = TextureUsage::ColorAttachment | TextureUsage::Sampled)
{
    TextureDesc d;
    d.width = 1;
    d.height = 1;
    d.format = Format::RGBA8_UNorm;
    d.usage = usage;
    d.samples = samples;
    return d;
}

}  // namespace

TEST_CASE("The null backend refuses what does not agree on a sample count", "[rhi][null][multisample]")
{
    NullDeviceOptions options;
    options.caps.sample_counts = 1 | 4;
    NullDevice device(options);
    const bool logging = LogRhi.Enabled();
    LogRhi.SetEnabled(false);
    CHECK_FALSE(device.CreateTexture(Target(2)).IsValid());  // not a count of this device
    const TextureHandle four = device.CreateTexture(Target(4));
    const TextureHandle one = device.CreateTexture(Target(1));
    REQUIRE(four.IsValid());
    REQUIRE(one.IsValid());

    BindingDesc binding{0, BindingType::SampledTexture, ShaderStage::Compute, 1};
    BindGroupLayoutDesc ld;
    ld.entries = rhi::Span<BindingDesc>(&binding, 1);
    const BindGroupLayoutHandle plain = device.CreateBindGroupLayout(ld);
    binding.multisampled = true;
    const BindGroupLayoutHandle multi = device.CreateBindGroupLayout(ld);
    BindGroupEntry entry;
    entry.binding = 0;
    BindGroupDesc gd;
    gd.entries = rhi::Span<BindGroupEntry>(&entry, 1);
    gd.layout = plain;
    entry.texture = four;
    CHECK_FALSE(device.CreateBindGroup(gd).IsValid());
    gd.layout = multi;
    CHECK(device.CreateBindGroup(gd).IsValid());
    entry.texture = one;
    CHECK_FALSE(device.CreateBindGroup(gd).IsValid());

    const u64 errors = device.ErrorCount();
    device.BeginFrame();
    CommandList* list = device.CreateCommandList();
    REQUIRE(list != nullptr);
    list->Begin();
    list->Barrier(four, ResourceState::Undefined, ResourceState::ColorAttachment);
    list->Barrier(one, ResourceState::Undefined, ResourceState::ColorAttachment);
    RenderingDesc rd;
    rd.color_count = 2;
    rd.color[0].texture = four;
    rd.color[1].texture = one;
    list->BeginRendering(rd);
    list->End();
    device.EndFrame();
    CHECK(device.ErrorCount() > errors);
    LogRhi.SetEnabled(logging);
}

TEST_CASE("A 4x target keeps each sample's own colour", "[rhi][gpu][multisample]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        if (backend == Backend::Metal)
        {
            continue;  // the Metal libraries are not minted yet
        }
        gpu_test::BackendValidation validation(backend);
        DevicePtr device = gpu_test::CreateTestDevice(backend);
        if ((device->Caps().sample_counts & 4) == 0)
        {
            continue;
        }
        const TextureHandle target = device->CreateTexture(Target(4));
        REQUIRE(target.IsValid());

        const ShaderHandle vs = CreateShaderFromSet(*device, shaders::kMsaaTestVertShader, ShaderStage::Vertex);
        const ShaderHandle fs = CreateShaderFromSet(*device, shaders::kMsaaTestFragShader, ShaderStage::Fragment);
        const ShaderHandle cs = CreateShaderFromSet(*device, shaders::kMsaaReadCompShader, ShaderStage::Compute);

        GraphicsPipelineDesc gp;
        gp.vertex_shader = vs;
        gp.fragment_shader = fs;
        gp.cull_mode = CullMode::None;
        gp.color_targets[0].format = Format::RGBA8_UNorm;
        gp.color_target_count = 1;
        gp.samples = 4;
        const PipelineHandle draw = device->CreateGraphicsPipeline(gp);
        REQUIRE(draw.IsValid());

        BindingDesc bindings[2] = {{0, BindingType::StorageBuffer, ShaderStage::Compute, 1, 4},
                                   {1, BindingType::SampledTexture, ShaderStage::Compute, 1}};
        bindings[1].multisampled = true;
        BindGroupLayoutDesc ld;
        ld.entries = rhi::Span<BindingDesc>(bindings, 2);
        const BindGroupLayoutHandle layout = device->CreateBindGroupLayout(ld);
        ComputePipelineDesc cp;
        cp.shader = cs;
        cp.bind_group_layouts[0] = layout;
        cp.bind_group_layout_count = 1;
        const PipelineHandle read = device->CreateComputePipeline(cp);
        REQUIRE(read.IsValid());

        BufferDesc bd;
        bd.size = 16;
        bd.usage = BufferUsage::Storage | BufferUsage::CopySrc;
        const BufferHandle out = device->CreateBuffer(bd);
        BindGroupEntry entries[2];
        entries[0].binding = 0;
        entries[0].buffer = out;
        entries[1].binding = 1;
        entries[1].texture = target;
        BindGroupDesc gd;
        gd.layout = layout;
        gd.entries = rhi::Span<BindGroupEntry>(entries, 2);
        const BindGroupHandle group = device->CreateBindGroup(gd);
        REQUIRE(group.IsValid());

        device->BeginFrame();
        CommandList* list = device->CreateCommandList();
        list->Begin();
        list->Barrier(target, ResourceState::Undefined, ResourceState::ColorAttachment);
        list->Barrier(out, ResourceState::Undefined, ResourceState::ShaderWrite);
        RenderingDesc rd;
        rd.color_count = 1;
        rd.color[0].texture = target;
        rd.color[0].load = LoadOp::Clear;
        list->BeginRendering(rd);
        list->SetPipeline(draw);
        list->SetViewport(Viewport{0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 1.0f});
        list->SetScissor(ScissorRect{0, 0, 1, 1});
        list->Draw(3, 1, 0, 0);
        list->EndRendering();
        list->Barrier(target, ResourceState::ColorAttachment, ResourceState::ShaderRead);
        list->SetPipeline(read);
        list->SetBindGroup(0, group);
        list->Dispatch(1, 1, 1);
        list->Barrier(out, ResourceState::ShaderWrite, ResourceState::CopySrc);
        list->End();
        device->Submit(&list, 1);
        device->EndFrame();
        device->WaitIdle();

        u32 samples[4] = {};
        REQUIRE(device->ReadbackBuffer(out, 0, samples, sizeof(samples)));
        // The standard positions have x = 0.375, 0.875, 0.125, 0.625: samples 0 and 2 are left of the middle.
        CHECK(samples[0] == 32);
        CHECK(samples[1] == 0);
        CHECK(samples[2] == 96);
        CHECK(samples[3] == 0);

        device->DestroyBindGroup(group);
        device->DestroyBuffer(out);
        device->DestroyPipeline(read);
        device->DestroyPipeline(draw);
        device->DestroyBindGroupLayout(layout);
        device->DestroyShader(cs);
        device->DestroyShader(fs);
        device->DestroyShader(vs);
        device->DestroyTexture(target);
    }
}
