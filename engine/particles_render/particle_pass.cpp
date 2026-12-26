#include "particles_render/particle_pass.h"

#include "cstr/mem_ops.h"
#include "log/assert.h"
#include "particle.frag.dxil.inc"
#include "particle_debug.frag.dxil.inc"
#include "particle_debug.vert.dxil.inc"
#include "particle_lit_msaa.frag.dxil.inc"
#include "renderer/antialiasing.h"
#include "particle_lit_reactive.frag.dxil.inc"
#include "particle_msaa.frag.dxil.inc"
#include "particle_reactive.frag.dxil.inc"
#include "particle_lit.frag.dxil.inc"
#include "particle_lit.vert.refl.inc"
#include "particle_lit.vert.dxil.inc"
#include "particle.vert.refl.inc"
#include "particle.vert.dxil.inc"
#include "particle_trail.vert.refl.inc"
#include "particle_trail.vert.dxil.inc"
#include "particle_mesh.vert.refl.inc"
#include "particle_mesh.vert.dxil.inc"
#include "renderer/lighting.h"
#include "renderer/renderer_log.h"
#include "renderer/shadow_pass.h"
#include "renderer/shadows.h"

namespace vse::particles_render
{

namespace
{

struct DrawPush
{
    f32 view_projection[16];
    f32 right[4];
    f32 up[4];
    u32 stride;
    u32 capacity;
    u32 window_first;
    u32 mode;
    f32 eye_z;
    f32 near_plane;
    f32 far_plane;
    f32 unused;
};

static_assert(sizeof(DrawPush) == shaders::kParticleVertPushSize, "the push block of particle.vert");
static_assert(sizeof(DrawPush) == shaders::kParticleMeshVertPushSize, "the push block of particle_mesh.vert");
static_assert(sizeof(DrawPush) == shaders::kParticleTrailVertPushSize, "the push block of particle_trail.vert");
static_assert(sizeof(Mat4) == 64, "a matrix is sixteen floats");

constexpr u32 kModeSorted = 256;

// `gp` drawing into the light accumulation alone becomes one that also writes the reactive mask, with `fragment`. Both
// targets take the same blend state (a device without independent blending allows no other).
rhi::PipelineHandle MakeMasked(rhi::Device* device, rhi::GraphicsPipelineDesc gp, rhi::ShaderHandle fragment)
{
    gp.fragment_shader = fragment;
    gp.color_targets[1].format = renderer::kGBufferReactiveFormat;
    gp.color_targets[1].blend = gp.color_targets[0].blend;
    gp.color_target_count = 2;
    return device->CreateGraphicsPipeline(gp);
}

// particle.frag's Lighting block.
struct LightingBlock
{
    f32 ambient[4];  // w: the number of point lights
    f32 sun_direction[4];
    f32 sun_radiance[4];
    struct
    {
        f32 position_radius[4];
        f32 radiance[4];
    } points[kParticlePointLights];
    f32 forward[4];  // the camera's forward
    u32 sun_views[4];
    u32 point_views[4];
};
static_assert(kParticlePointLights == 4 && sizeof(LightingBlock) == 96 + 32 * kParticlePointLights,
              "the shader's lighting block");

// The block as the lit shaders declare it: those not yet minted with shadows end before `forward`.
u32 LightingStride(bool shadows)
{
    return static_cast<u32>(shadows ? sizeof(LightingBlock) : offsetof(LightingBlock, forward));
}

void Put3(f32 (&out)[4], const Vec3& v)
{
    out[0] = v.x;
    out[1] = v.y;
    out[2] = v.z;
}

u64 Gcd(u64 a, u64 b)
{
    while (b != 0)
    {
        const u64 t = a % b;
        a = b;
        b = t;
    }
    return a;
}

u64 Lcm(u64 a, u64 b)
{
    return a / Gcd(a, b) * b;
}

u32 BitsOf(f32 v)
{
    u32 bits = 0;
    MemCopy(&bits, &v, sizeof(bits));
    return bits;
}

rhi::BlendState BlendFor(particles::BlendMode mode)
{
    rhi::BlendState b;
    b.enable = true;
    b.color_op = rhi::BlendOp::Add;
    b.alpha_op = rhi::BlendOp::Add;
    switch (mode)
    {
    case particles::BlendMode::Additive:
        b.src_color = rhi::BlendFactor::One;
        b.dst_color = rhi::BlendFactor::One;
        b.src_alpha = rhi::BlendFactor::Zero;
        b.dst_alpha = rhi::BlendFactor::One;  // the target's alpha is left as it is
        break;
    case particles::BlendMode::Premultiplied:
        b.src_color = rhi::BlendFactor::One;
        b.dst_color = rhi::BlendFactor::OneMinusSrcAlpha;
        b.src_alpha = rhi::BlendFactor::One;
        b.dst_alpha = rhi::BlendFactor::OneMinusSrcAlpha;
        break;
    case particles::BlendMode::Alpha:
    default:
        b.src_color = rhi::BlendFactor::SrcAlpha;
        b.dst_color = rhi::BlendFactor::OneMinusSrcAlpha;
        b.src_alpha = rhi::BlendFactor::One;
        b.dst_alpha = rhi::BlendFactor::OneMinusSrcAlpha;
        break;
    }
    return b;
}

u32 BlendIndex(particles::BlendMode mode)
{
    switch (mode)
    {
    case particles::BlendMode::Additive: return 1;
    case particles::BlendMode::Premultiplied: return 2;
    case particles::BlendMode::Alpha:
    default: return 0;
    }
}

}  // namespace

ParticleView MakeParticleView(const renderer::Camera& camera)
{
    ParticleView v;
    v.view_projection = camera.ViewProjection();
    v.right = camera.Right();
    v.up = camera.Up();
    v.eye = camera.position;
    v.forward = camera.Forward();
    v.near_plane = camera.near_plane;
    v.far_plane = camera.far_plane;
    return v;
}

ParticleLighting MakeParticleLighting(const renderer::RenderScene& scene, const Vec3& eye)
{
    ParticleLighting out;
    out.ambient = Vec3(0.0f, 0.0f, 0.0f);
    bool sun = false;
    f32 distance[kParticlePointLights] = {};
    for (u32 slot = 0; slot < scene.LightSlotCount(); ++slot)
    {
        if (!scene.LightSlotAlive(slot))
        {
            continue;
        }
        const renderer::Light& light = scene.LightAt(slot);
        const Vec3 radiance = light.color * light.intensity;
        if (!(radiance.x > 0.0f || radiance.y > 0.0f || radiance.z > 0.0f))
        {
            continue;  // switched off: it must not take the sun's place or one of the few point lights'
        }
        if (light.type == renderer::LightType::Ambient)
        {
            out.ambient = out.ambient + radiance;
        }
        else if (light.type == renderer::LightType::Directional && !sun)
        {
            const f32 length = light.direction.Length();
            sun = length > 0.0f;
            if (sun)
            {
                out.sun_direction = light.direction * (1.0f / length);
                out.sun_radiance = radiance;
                out.sun_slot = slot;
            }
        }
        else if (light.type == renderer::LightType::Point)
        {
            const f32 d = (light.position - eye).Length();
            u32 at = out.point_count;
            while (at > 0 && distance[at - 1] > d)
            {
                --at;
            }
            if (at >= kParticlePointLights)
            {
                continue;
            }
            const u32 last = out.point_count < kParticlePointLights ? out.point_count : kParticlePointLights - 1;
            for (u32 k = last; k > at; --k)
            {
                out.points[k] = out.points[k - 1];
                distance[k] = distance[k - 1];
            }
            out.points[at] = {light.position, light.radius, radiance, slot};
            distance[at] = d;
            out.point_count = last + 1;
        }
    }
    return out;
}

particles::SortMode DefaultSortMode(particles::BlendMode blend)
{
    return blend == particles::BlendMode::Additive ? particles::SortMode::None : particles::SortMode::Distance;
}

ParticlePass::~ParticlePass()
{
    registration_.Reset();
    Release();
}

void ParticlePass::ReleaseBuffers()
{
    if (device_ == nullptr)
    {
        return;
    }
    for (u32 f = 0; f < kFrames; ++f)
    {
        if (look_[f].IsValid())
        {
            device_->DestroyBuffer(look_[f]);
        }
        look_[f] = rhi::BufferHandle();
        if (lights_[f].IsValid())
        {
            device_->DestroyBuffer(lights_[f]);
        }
        lights_[f] = rhi::BufferHandle();
        for (u32 i = 0; i < kMaxDraws; ++i)
        {
            if (feed_[f][i].buffer.IsValid())
            {
                device_->DestroyBuffer(feed_[f][i].buffer);
            }
            feed_[f][i] = Feed();
        }
    }
}

bool ParticlePass::PipelinesValid() const
{
    for (u32 i = 0; i < 3; ++i)
    {
        if (!pipeline_[i].IsValid() || !trail_pipeline_[i].IsValid() || !lit_pipeline_[i].IsValid())
        {
            return false;
        }
    }
    return true;
}

void ParticlePass::DestroyPipelines()
{
    if (device_ == nullptr)
    {
        return;
    }
    for (u32 i = 0; i < 3; ++i)
    {
        if (pipeline_[i].IsValid())
        {
            device_->DestroyPipeline(pipeline_[i]);
        }
    }
    for (u32 i = 0; i < 3; ++i)
    {
        if (trail_pipeline_[i].IsValid())
        {
            device_->DestroyPipeline(trail_pipeline_[i]);
        }
    }
    for (u32 i = 0; i < 3; ++i)
    {
        if (lit_pipeline_[i].IsValid())
        {
            device_->DestroyPipeline(lit_pipeline_[i]);
        }
    }
    for (u32 i = 0; i < 3; ++i)
    {
        for (const rhi::PipelineHandle pipeline :
             {reactive_pipeline_[i], reactive_trail_pipeline_[i], reactive_lit_pipeline_[i]})
        {
            if (pipeline.IsValid())
            {
                device_->DestroyPipeline(pipeline);
            }
        }
    }
    if (debug_pipeline_.IsValid())
    {
        device_->DestroyPipeline(debug_pipeline_);
    }
    if (lit_fragment_.IsValid())
    {
        device_->DestroyShader(lit_fragment_);
    }
    for (MeshPipelineSet& set : mesh_set_)
    {
        for (u32 i = 0; i < 3; ++i)
        {
            if (set.pipeline[i].IsValid())
            {
                device_->DestroyPipeline(set.pipeline[i]);
            }
            if (set.reactive[i].IsValid())
            {
                device_->DestroyPipeline(set.reactive[i]);
            }
        }
    }
    if (layout_.IsValid())
    {
        device_->DestroyBindGroupLayout(layout_);
    }
    if (fragment_.IsValid())
    {
        device_->DestroyShader(fragment_);
    }
    for (u32 i = 0; i < 3; ++i)
    {
        pipeline_[i] = rhi::PipelineHandle();
        trail_pipeline_[i] = rhi::PipelineHandle();
        lit_pipeline_[i] = rhi::PipelineHandle();
        reactive_pipeline_[i] = rhi::PipelineHandle();
        reactive_trail_pipeline_[i] = rhi::PipelineHandle();
        reactive_lit_pipeline_[i] = rhi::PipelineHandle();
    }
    debug_pipeline_ = rhi::PipelineHandle();
    lit_fragment_ = rhi::ShaderHandle();
    fragment_ = rhi::ShaderHandle();
    layout_ = rhi::BindGroupLayoutHandle();
    for (MeshPipelineSet& set : mesh_set_)
    {
        set = MeshPipelineSet();
    }
}

void ParticlePass::Release()
{
    if (device_ != nullptr)
    {
        ReleaseBuffers();
        DestroyPipelines();
        samples_ = 1;  // the next device may not have the old count
        if (reactive_fragment_.IsValid())
        {
            device_->DestroyShader(reactive_fragment_);
        }
        if (lit_reactive_fragment_.IsValid())
        {
            device_->DestroyShader(lit_reactive_fragment_);
        }
        if (debug_vertex_.IsValid())
        {
            device_->DestroyShader(debug_vertex_);
        }
        if (debug_fragment_.IsValid())
        {
            device_->DestroyShader(debug_fragment_);
        }
        if (lit_vertex_.IsValid())
        {
            device_->DestroyShader(lit_vertex_);
        }
        if (trail_vertex_.IsValid())
        {
            device_->DestroyShader(trail_vertex_);
        }
        if (mesh_vertex_.IsValid())
        {
            device_->DestroyShader(mesh_vertex_);
        }
        if (shadow_sampler_.IsValid())
        {
            device_->DestroySampler(shadow_sampler_);
        }
        if (no_shadow_map_.IsValid())
        {
            device_->DestroyTexture(no_shadow_map_);
        }
        if (sampler_.IsValid())
        {
            device_->DestroySampler(sampler_);
        }
        if (white_.IsValid())
        {
            device_->DestroyTexture(white_);
        }
        if (vertex_.IsValid())
        {
            device_->DestroyShader(vertex_);
        }
    }
    for (u32 i = 0; i < 3; ++i)
    {
        pipeline_[i] = rhi::PipelineHandle();
        trail_pipeline_[i] = rhi::PipelineHandle();
        lit_pipeline_[i] = rhi::PipelineHandle();
        reactive_pipeline_[i] = rhi::PipelineHandle();
        reactive_trail_pipeline_[i] = rhi::PipelineHandle();
        reactive_lit_pipeline_[i] = rhi::PipelineHandle();
    }
    reactive_fragment_ = rhi::ShaderHandle();
    lit_reactive_fragment_ = rhi::ShaderHandle();
    reactive_ok_ = false;
    masked_ = false;
    debug_pipeline_ = rhi::PipelineHandle();
    debug_vertex_ = rhi::ShaderHandle();
    debug_fragment_ = rhi::ShaderHandle();
    lit_vertex_ = rhi::ShaderHandle();
    lit_fragment_ = rhi::ShaderHandle();
    trail_vertex_ = rhi::ShaderHandle();
    for (MeshPipelineSet& set : mesh_set_)
    {
        set = MeshPipelineSet();
    }
    mesh_vertex_ = rhi::ShaderHandle();
    layout_ = rhi::BindGroupLayoutHandle();
    sampler_ = rhi::SamplerHandle();
    white_ = rhi::TextureHandle();
    shadow_sampler_ = rhi::SamplerHandle();
    no_shadow_map_ = rhi::TextureHandle();
    fragment_ = rhi::ShaderHandle();
    vertex_ = rhi::ShaderHandle();
    device_ = nullptr;
    prepared_count_ = 0;
}

bool ParticlePass::Build(rhi::Device* device)
{
    device_ = device;
    rhi::ShaderDesc vs;
    vs.stage = rhi::ShaderStage::Vertex;
    vs.SetCode(shaders::kParticleVertShader.For(device->Caps().shader_format));
    vs.debug_name = "particle.vert";
    vertex_ = device->CreateShader(vs);
    rhi::ShaderDesc mvs;
    mvs.stage = rhi::ShaderStage::Vertex;
    mvs.SetCode(shaders::kParticleMeshVertShader.For(device->Caps().shader_format));
    mvs.debug_name = "particle_mesh.vert";
    mesh_vertex_ = device->CreateShader(mvs);
    rhi::ShaderDesc tvs;
    tvs.stage = rhi::ShaderStage::Vertex;
    tvs.SetCode(shaders::kParticleTrailVertShader.For(device->Caps().shader_format));
    tvs.debug_name = "particle_trail.vert";
    trail_vertex_ = device->CreateShader(tvs);
    rhi::ShaderDesc lvs;
    lvs.stage = rhi::ShaderStage::Vertex;
    lvs.SetCode(shaders::kParticleLitVertShader.For(device->Caps().shader_format));
    lvs.debug_name = "particle_lit.vert";
    lit_vertex_ = device->CreateShader(lvs);
    if (renderer::HasAntiAliasingShaders(device->Caps().shader_format))
    {
        reactive_fragment_ = rhi::CreateShaderFromSet(*device, shaders::kParticleReactiveFragShader,
                                                      rhi::ShaderStage::Fragment, "particle_reactive.frag");
        lit_reactive_fragment_ = rhi::CreateShaderFromSet(*device, shaders::kParticleLitReactiveFragShader,
                                                          rhi::ShaderStage::Fragment, "particle_lit_reactive.frag");
    }
    reactive_ok_ = reactive_fragment_.IsValid() && lit_reactive_fragment_.IsValid();
    rhi::ShaderDesc dvs;
    dvs.stage = rhi::ShaderStage::Vertex;
    dvs.SetCode(shaders::kParticleDebugVertShader.For(device->Caps().shader_format));
    dvs.debug_name = "particle_debug.vert";
    debug_vertex_ = device->CreateShader(dvs);
    rhi::ShaderDesc dfs;
    dfs.stage = rhi::ShaderStage::Fragment;
    dfs.SetCode(shaders::kParticleDebugFragShader.For(device->Caps().shader_format));
    dfs.debug_name = "particle_debug.frag";
    debug_fragment_ = device->CreateShader(dfs);
    shadows_ = renderer::HasShadowShaders(device->Caps().shader_format);
    if (shadows_)
    {
        no_shadow_map_ = renderer::CreateShadowStandIn(device, "particle stand-in shadow map");
        shadow_sampler_ = renderer::CreateShadowSampler(device);
    }
    BuildPipelines();
    rhi::SamplerDesc sd;
    sd.address_u = rhi::AddressMode::ClampToEdge;
    sd.address_v = rhi::AddressMode::ClampToEdge;
    sd.address_w = rhi::AddressMode::ClampToEdge;
    sampler_ = device->CreateSampler(sd);
    rhi::TextureDesc wd;
    wd.width = 1;
    wd.height = 1;
    wd.format = rhi::Format::RGBA8_UNorm;
    wd.usage = rhi::TextureUsage::Sampled | rhi::TextureUsage::CopyDst;
    wd.debug_name = "particle white";
    white_ = device->CreateTexture(wd);
    const u32 white_pixel = 0xFFFFFFFFu;
    if (white_.IsValid() && !device->UploadTexture(white_, 0, 0, &white_pixel, 0).ok)
    {
        device->DestroyTexture(white_);
        white_ = rhi::TextureHandle();
    }
    look_stride_ = Lcm(device->Caps().min_storage_buffer_offset_alignment == 0
                           ? 1
                           : device->Caps().min_storage_buffer_offset_alignment,
                       sizeof(GpuLookParams));
    bool ok = PipelinesValid() && (!shadows_ || (no_shadow_map_.IsValid() && shadow_sampler_.IsValid())) &&
              sampler_.IsValid() && white_.IsValid() && mesh_vertex_.IsValid();
    for (u32 f = 0; ok && f < kFrames; ++f)
    {
        rhi::BufferDesc bd;
        bd.size = look_stride_ * kMaxDraws;
        bd.usage = rhi::BufferUsage::Storage | rhi::BufferUsage::CopyDst;
        bd.location = rhi::MemoryLocation::CpuToGpu;
        bd.debug_name = "particle looks";
        look_[f] = device->CreateBuffer(bd);
        bd.size = sizeof(LightingBlock);
        bd.debug_name = "particle lights";
        lights_[f] = device->CreateBuffer(bd);
        ok = look_[f].IsValid() && lights_[f].IsValid();
    }
    if (!ok)
    {
        Release();
        return false;
    }
    return true;
}

void ParticlePass::BuildPipelines()
{
    rhi::Device* device = device_;
    rhi::ShaderDesc lfs;
    lfs.stage = rhi::ShaderStage::Fragment;
    lfs.SetCode((samples_ > 1 ? shaders::kParticleLitMsaaFragShader : shaders::kParticleLitFragShader)
                    .For(device->Caps().shader_format));
    lfs.debug_name = "particle_lit.frag";
    lit_fragment_ = device->CreateShader(lfs);
    rhi::ShaderDesc fs;
    fs.stage = rhi::ShaderStage::Fragment;
    fs.SetCode((samples_ > 1 ? shaders::kParticleMsaaFragShader : shaders::kParticleFragShader)
                   .For(device->Caps().shader_format));
    fs.debug_name = "particle.frag";
    fragment_ = device->CreateShader(fs);
    rhi::BindingDesc entries[11] = {
        {0, rhi::BindingType::ReadOnlyStorageBuffer, rhi::ShaderStage::Vertex, 1, 4},
        {1, rhi::BindingType::ReadOnlyStorageBuffer, rhi::ShaderStage::Vertex, 1, 4},
        {2, rhi::BindingType::ReadOnlyStorageBuffer, rhi::ShaderStage::Vertex, 1, sizeof(GpuLookParams)},
        {3, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment, 1},
        {4, rhi::BindingType::Sampler, rhi::ShaderStage::Fragment, 1},
        {5, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment, 1},
        {6, rhi::BindingType::ReadOnlyStorageBuffer, rhi::ShaderStage::AllGraphics, 1, LightingStride(shadows_)},
        {7, rhi::BindingType::ReadOnlyStorageBuffer, rhi::ShaderStage::Vertex, 1, sizeof(renderer::ShadowViewData)},
        {8, rhi::BindingType::SampledTexture, rhi::ShaderStage::Vertex, 1},
        {9, rhi::BindingType::Sampler, rhi::ShaderStage::Vertex, 1},
        {10, rhi::BindingType::SampledTexture, rhi::ShaderStage::Vertex, 1}};
    entries[5].multisampled = samples_ > 1;  // the scene depth
    rhi::BindGroupLayoutDesc ld;
    ld.entries = rhi::Span<rhi::BindingDesc>(entries, shadows_ ? 11 : 7);
    layout_ = device->CreateBindGroupLayout(ld);
    if (vertex_.IsValid() && fragment_.IsValid() && layout_.IsValid())
    {
        const particles::BlendMode modes[3] = {particles::BlendMode::Alpha, particles::BlendMode::Additive,
                                               particles::BlendMode::Premultiplied};
        const char* names[3] = {"particles alpha", "particles additive", "particles premultiplied"};
        for (u32 i = 0; i < 3; ++i)
        {
            rhi::GraphicsPipelineDesc gp;
            gp.vertex_shader = vertex_;
            gp.fragment_shader = fragment_;
            gp.cull_mode = rhi::CullMode::None;
            gp.depth_test = false;  // the fragment shader tests the sampled depth
            gp.depth_write = false;
            gp.samples = samples_;
            gp.color_targets[0].format = renderer::kLightAccumFormat;
            gp.color_targets[0].blend = BlendFor(modes[i]);
            gp.color_target_count = 1;
            gp.bind_group_layouts[0] = layout_;
            gp.bind_group_layout_count = 1;
            gp.push_constant_bytes = sizeof(DrawPush);
            gp.push_constant_stages = rhi::ShaderStage::Vertex | rhi::ShaderStage::Fragment;
            gp.debug_name = names[i];
            pipeline_[i] = device->CreateGraphicsPipeline(gp);
            if (reactive_ok_ && samples_ == 1)
            {
                reactive_pipeline_[i] = MakeMasked(device, gp, reactive_fragment_);
                reactive_ok_ = reactive_pipeline_[i].IsValid();
            }
            if (trail_vertex_.IsValid())
            {
                gp.vertex_shader = trail_vertex_;
                gp.debug_name = "particle trails";
                trail_pipeline_[i] = device->CreateGraphicsPipeline(gp);
                if (reactive_ok_ && samples_ == 1)
                {
                    reactive_trail_pipeline_[i] = MakeMasked(device, gp, reactive_fragment_);
                    reactive_ok_ = reactive_trail_pipeline_[i].IsValid();
                }
            }
            if (lit_vertex_.IsValid() && lit_fragment_.IsValid())
            {
                gp.vertex_shader = lit_vertex_;
                gp.fragment_shader = lit_fragment_;
                gp.debug_name = "particles lit";
                lit_pipeline_[i] = device->CreateGraphicsPipeline(gp);
                if (reactive_ok_ && samples_ == 1)
                {
                    reactive_lit_pipeline_[i] = MakeMasked(device, gp, lit_reactive_fragment_);
                    reactive_ok_ = reactive_lit_pipeline_[i].IsValid();
                }
            }
            if (modes[i] == particles::BlendMode::Additive && debug_vertex_.IsValid() && debug_fragment_.IsValid())
            {
                gp.vertex_shader = debug_vertex_;
                gp.fragment_shader = debug_fragment_;
                gp.debug_name = "particles debug view";
                debug_pipeline_ = device->CreateGraphicsPipeline(gp);
            }
        }
    }
}

particles::Status ParticlePass::Init(renderer::DeviceResources* registry, rhi::Device* device)
{
    ENGINE_ASSERT(device != nullptr, "ParticlePass::Init: null device");
    registration_.Reset();
    Release();
    made_ = false;
    if (!Build(device))
    {
        return particles::Status::Budget;
    }
    if (!registration_.Attach(registry, this, renderer::tiers::kPasses))
    {
        Release();
        return particles::Status::Budget;
    }
    made_ = true;
    return particles::Status::Ok;
}

bool ParticlePass::Recreate(rhi::Device* device)
{
    if (!made_ || device == nullptr)
    {
        return false;
    }
    Release();
    return Build(device);
}

bool ParticlePass::EnsureFeed(Feed* feed, u64 bytes)
{
    if (feed->buffer.IsValid() && feed->bytes >= bytes)
    {
        return true;
    }
    u64 size = 4096;
    while (size < bytes)
    {
        size <<= 1;
    }
    if (feed->buffer.IsValid())
    {
        device_->DestroyBuffer(feed->buffer);
        *feed = Feed();
    }
    rhi::BufferDesc bd;
    bd.size = size;
    bd.usage = rhi::BufferUsage::Storage | rhi::BufferUsage::CopyDst;
    bd.location = rhi::MemoryLocation::CpuToGpu;
    bd.debug_name = "particle feed";
    feed->buffer = device_->CreateBuffer(bd);
    feed->bytes = feed->buffer.IsValid() ? size : 0;
    return feed->buffer.IsValid();
}

bool ParticlePass::MeshAttributes(const renderer::GpuMesh& mesh, const rhi::VertexAttributeDesc** position,
                                  const rhi::VertexAttributeDesc** uv)
{
    const renderer::VertexLayoutData& layout = mesh.Layout();
    if (!mesh.Valid() || mesh.Topology() != rhi::PrimitiveTopology::TriangleList || mesh.Skinned() ||
        layout.stride < 48)
    {
        return false;
    }
    // The shader reads the position (location 0) and the uv (location 3) at the offsets the mesh says.
    *position = nullptr;
    *uv = nullptr;
    for (u32 i = 0; i < layout.attribute_count; ++i)
    {
        if (layout.attributes[i].location == 0 && layout.attributes[i].binding == 0)
        {
            *position = &layout.attributes[i];
        }
        else if (layout.attributes[i].location == 3 && layout.attributes[i].binding == 0)
        {
            *uv = &layout.attributes[i];
        }
    }
    return *position != nullptr && *uv != nullptr && (*position)->format == rhi::VertexFormat::Float3 &&
           (*uv)->format == rhi::VertexFormat::Float2;
}

const ParticlePass::MeshPipelineSet* ParticlePass::MeshPipelines(const renderer::GpuMesh& mesh)
{
    const rhi::VertexAttributeDesc* position = nullptr;
    const rhi::VertexAttributeDesc* uv = nullptr;
    if (!MeshAttributes(mesh, &position, &uv))
    {
        return nullptr;
    }
    const renderer::VertexLayoutData& layout = mesh.Layout();
    // One pipeline set per stride and attribute offsets (the standard layout and the colour layout share the first 48).
    MeshPipelineSet* free_set = nullptr;
    for (MeshPipelineSet& set : mesh_set_)
    {
        if (set.stride == layout.stride && set.position_offset == position->offset && set.uv_offset == uv->offset)
        {
            return &set;
        }
        if (set.stride == 0 && free_set == nullptr)
        {
            free_set = &set;
        }
    }
    if (free_set == nullptr)
    {
        if (!mesh_trouble_logged_)
        {
            mesh_trouble_logged_ = true;
            RenderLog(LogVerbosity::Error, "ParticlePass: more than %u mesh vertex layouts: the mesh is not drawn",
                      kMeshStrides);
        }
        return nullptr;
    }
    rhi::VertexBindingDesc binding = {layout.stride, false};
    rhi::VertexAttributeDesc attributes[2] = {*position, *uv};
    const particles::BlendMode modes[3] = {particles::BlendMode::Alpha, particles::BlendMode::Additive,
                                           particles::BlendMode::Premultiplied};
    const char* names[3] = {"particle meshes alpha", "particle meshes additive", "particle meshes premultiplied"};
    for (u32 i = 0; i < 3; ++i)
    {
        rhi::GraphicsPipelineDesc gp;
        gp.vertex_shader = mesh_vertex_;
        gp.fragment_shader = fragment_;
        gp.vertex_bindings = rhi::Span<rhi::VertexBindingDesc>(&binding, 1);
        gp.vertex_attributes = rhi::Span<rhi::VertexAttributeDesc>(attributes, 2);
        gp.cull_mode = rhi::CullMode::Back;
        gp.depth_test = false;
        gp.depth_write = false;
        gp.samples = samples_;
        gp.color_targets[0].format = renderer::kLightAccumFormat;
        gp.color_targets[0].blend = BlendFor(modes[i]);
        gp.color_target_count = 1;
        gp.bind_group_layouts[0] = layout_;
        gp.bind_group_layout_count = 1;
        gp.push_constant_bytes = sizeof(DrawPush);
        gp.push_constant_stages = rhi::ShaderStage::Vertex | rhi::ShaderStage::Fragment;
        gp.debug_name = names[i];
        free_set->pipeline[i] = device_->CreateGraphicsPipeline(gp);
        if (reactive_ok_ && samples_ == 1)
        {
            free_set->reactive[i] = MakeMasked(device_, gp, reactive_fragment_);
        }
        if (reactive_ok_ && samples_ == 1 && !free_set->reactive[i].IsValid())
        {
            reactive_ok_ = false;  // as for the other looks: particles then draw without the mask
        }
        if (!free_set->pipeline[i].IsValid())
        {
            for (u32 k = 0; k < 3; ++k)
            {
                if (free_set->pipeline[k].IsValid())
                {
                    device_->DestroyPipeline(free_set->pipeline[k]);
                }
                free_set->pipeline[k] = rhi::PipelineHandle();
                if (free_set->reactive[k].IsValid())
                {
                    device_->DestroyPipeline(free_set->reactive[k]);
                }
                free_set->reactive[k] = rhi::PipelineHandle();
            }
            if (!mesh_trouble_logged_)
            {
                mesh_trouble_logged_ = true;
                RenderLog(LogVerbosity::Error,
                          "ParticlePass: a mesh pipeline could not be created: the mesh is not drawn");
            }
            return nullptr;
        }
    }
    free_set->stride = layout.stride;
    free_set->position_offset = position->offset;
    free_set->uv_offset = uv->offset;
    return free_set;
}

void ParticlePass::Prepare(const ParticleView& view, const ParticleDraw* draws, u32 draw_count, u64 frame_index)
{
    stats_ = ParticleFrameStats();
    prepared_count_ = 0;
    view_ = view;
    if (!Live())
    {
        stats_.skipped = draw_count;
        return;
    }
    frame_slot_ = static_cast<u32>(frame_index % kFrames);
    LightingBlock lights = {};
    Put3(lights.ambient, view.lighting.ambient);
    Put3(lights.sun_direction, view.lighting.sun_direction);
    Put3(lights.sun_radiance, view.lighting.sun_radiance);
    u32 point_count = 0;
    for (u32 i = 0; i < view.lighting.point_count && i < kParticlePointLights; ++i)
    {
        const ParticlePointLight& light = view.lighting.points[i];
        if (!(light.radius > 0.0f))
        {
            continue;  // the shader divides by it
        }
        Put3(lights.points[point_count].position_radius, light.position);
        lights.points[point_count].position_radius[3] = light.radius;
        Put3(lights.points[point_count].radiance, light.radiance);
        point_slots_[point_count] = light.slot;
        ++point_count;
    }
    point_slot_count_ = point_count;
    sun_slot_ = view.lighting.sun_slot;
    Put3(lights.forward, view.forward);
    for (u32 i = 0; i < kParticlePointLights; ++i)
    {
        lights.point_views[i] = kNoParticleLightSlot;  // no shadow until AddToGraph finds one
    }
    lights.ambient[3] = static_cast<f32>(point_count);
    // Without the block, lit emitters are drawn unlit; nothing else reads it.
    const bool lights_ready = device_->UploadBuffer(lights_[frame_slot_], 0, &lights, sizeof(lights)).ok;
    // The order of drawing: priority, then the order given (a stable insertion into the list of indices).
    u32 order[kMaxDraws];
    u32 n = 0;
    for (u32 i = 0; i < draw_count; ++i)
    {
        if (n == kMaxDraws)
        {
            ++stats_.skipped;
            continue;
        }
        u32 at = n;
        while (at > 0 && draws[order[at - 1]].priority > draws[i].priority)
        {
            order[at] = order[at - 1];
            --at;
        }
        order[at] = i;
        ++n;
    }
    for (u32 k = 0; k < n; ++k)
    {
        const ParticleDraw& d = draws[order[k]];
        const bool one_source = (d.gpu != nullptr) != (d.cpu != nullptr);
        if (d.desc == nullptr || !one_source || d.look.Validate() != particles::Status::Ok ||
            (d.gpu != nullptr && (!d.gpu->Live() || d.record.window_count == 0)))
        {
            ++stats_.skipped;
            continue;
        }
        // A GPU buffer's trail is the one it was made with: another would read past its arrays or draw nothing.
        if (d.desc->trail.points != 0 &&
            (d.mesh || (d.gpu != nullptr && d.gpu->Layout().trail_points != d.desc->trail.points) ||
             (d.cpu != nullptr && d.cpu->trail_points != d.desc->trail.points)))
        {
            ++stats_.skipped;
            continue;
        }
        Prepared p;
        p.draw = &d;
        p.trail_points = d.desc->trail.points;
        p.lit = lights_ready && d.look.lit && !d.mesh && p.trail_points == 0;
        p.look_index = prepared_count_;
        p.blend = d.blend;
        if (d.mesh)
        {
            p.mesh_set = d.mesh->Ready() ? MeshPipelines(*d.mesh) : nullptr;  // an unprepared mesh is not drawn
            if (p.mesh_set == nullptr)
            {
                ++stats_.skipped;
                continue;
            }
        }
        const particles::SortMode mode = d.sort_by_blend ? DefaultSortMode(d.blend) : d.sort;
        if (d.gpu != nullptr)
        {
            p.capacity = d.record.capacity;
            p.window_first = d.record.window_first_index;
            p.instances = d.record.window_count;
            p.stride_words = static_cast<u32>(d.gpu->Layout().array_bytes / 4);
            p.sorted = mode == particles::SortMode::Distance && d.sorter != nullptr && d.sorter->Usable();
            for (u32 q = 0; p.sorted && q < prepared_count_; ++q)
            {
                if (prepared_[q].sorted && prepared_[q].draw->sorter == d.sorter)
                {
                    p.sorted = false;  // one sorter makes one order a frame: a second emitter keeps the ring's order
                }
            }
        }
        else
        {
            particles::Status st = particles::SortParticles(*d.cpu, mode, {view.eye - d.origin, view.forward},
                                                            &sort_scratch_, &order_);
            const u32 count = static_cast<u32>(order_.Size());
            if (st != particles::Status::Ok || count == 0)
            {
                ++stats_.skipped;
                continue;
            }
            GpuParticleLayout layout;
            if (GpuParticleLayout::Make(count, device_->Caps().min_storage_buffer_offset_alignment, &layout,
                                        p.trail_points) != particles::Status::Ok)
            {
                ++stats_.skipped;
                continue;
            }
            const u32 stride = static_cast<u32>(layout.array_bytes / 4);
            words_.Clear();
            words_.Resize(static_cast<usize>(layout.total_bytes / 4));
            for (usize w = 0; w < words_.Size(); ++w)
            {
                words_[w] = 0;
            }
            const particles::ParticleBuffer& b = *d.cpu;
            const f32* arrays[16] = {
                b.position_x.Data(),   b.position_y.Data(), b.position_z.Data(), b.velocity_x.Data(),
                b.velocity_y.Data(),   b.velocity_z.Data(), b.age.Data(),        b.lifetime.Data(),
                b.inv_lifetime.Data(), b.size.Data(),       b.rotation.Data(),   b.angular_velocity.Data(),
                b.colour_r.Data(),     b.colour_g.Data(),   b.colour_b.Data(),   b.colour_a.Data()};
            for (u32 a = 0; a < 16; ++a)
            {
                u32* out = words_.Data() + static_cast<usize>(a) * stride;
                for (u32 i = 0; i < count; ++i)
                {
                    out[i] = BitsOf(arrays[a][order_[i]]);
                }
            }
            u32* spawn = words_.Data() + static_cast<usize>(16) * stride;
            for (u32 i = 0; i < count; ++i)
            {
                spawn[i] = b.spawn_index[order_[i]];
            }
            if (p.trail_points > 0)
            {
                u32* ticks = words_.Data() + static_cast<usize>(kGpuTrailTicks) * stride;
                for (u32 i = 0; i < count; ++i)
                {
                    ticks[i] = b.ticks[order_[i]];
                }
                const f32* samples[3] = {b.trail_x.Data(), b.trail_y.Data(), b.trail_z.Data()};
                for (u32 point = 0; point < p.trail_points; ++point)
                {
                    for (u32 c = 0; c < 3; ++c)
                    {
                        u32* out = words_.Data() + static_cast<usize>(kGpuTrailFirst + 3 * point + c) * stride;
                        const f32* from = samples[c] + static_cast<usize>(point) * b.capacity;
                        for (u32 i = 0; i < count; ++i)
                        {
                            out[i] = BitsOf(from[order_[i]]);
                        }
                    }
                }
            }
            Feed* feed = &feed_[frame_slot_][p.look_index];
            const u64 bytes = layout.total_bytes;
            if (!EnsureFeed(feed, bytes) || !device_->UploadBuffer(feed->buffer, 0, words_.Data(), bytes).ok)
            {
                ++stats_.skipped;
                continue;
            }
            stats_.bytes_uploaded += bytes;
            p.cpu = true;
            p.capacity = count;
            p.window_first = 0;
            p.instances = count;
            p.stride_words = stride;
        }
        GpuLookParams look;
        MakeGpuLookParams(*d.desc, d.look, &look);
        look.style.trail_points = p.trail_points;
        look.style.origin[0] = d.origin.x;
        look.style.origin[1] = d.origin.y;
        look.style.origin[2] = d.origin.z;
        if (p.trail_points > 0)
        {
            const u32 steps = d.gpu != nullptr ? d.gpu->TrailStride() : d.cpu->trail_stride;
            look.style.trail_stride = steps < 1 ? 1 : steps;
        }
        if (!device_
                 ->UploadBuffer(look_[frame_slot_], static_cast<u64>(p.look_index) * look_stride_, &look, sizeof(look))
                 .ok)
        {
            ++stats_.skipped;
            continue;
        }
        stats_.bytes_uploaded += sizeof(look);
        stats_.draws += 1;
        stats_.mesh_draws += d.mesh ? 1 : 0;
        stats_.trail_draws += p.trail_points > 0 ? 1 : 0;
        stats_.lit_draws += p.lit ? 1 : 0;
        stats_.instances += p.instances;
        if (p.sorted || (p.cpu && mode != particles::SortMode::None))
        {
            ++stats_.sorted_draws;
            stats_.sorted_instances += p.instances;
        }
        prepared_[prepared_count_++] = p;
    }
}

void ParticlePass::UploadShadows(const renderer::SceneShadows& shadows)
{
    u32 views[8] = {0, 0, 0, 0, kNoParticleLightSlot, kNoParticleLightSlot, kNoParticleLightSlot, kNoParticleLightSlot};
    static_assert(sizeof(views) == sizeof(LightingBlock) - offsetof(LightingBlock, sun_views), "the block's tail");
    for (const renderer::LightShadow& shadow : shadows.lights)
    {
        if (shadow.slot == sun_slot_ && shadows.sun_map.IsValid())
        {
            views[0] = shadow.first_view;
            views[1] = shadow.view_count;
        }
        for (u32 i = 0; i < point_slot_count_; ++i)
        {
            if (shadow.slot == point_slots_[i] && shadows.atlas.IsValid())
            {
                views[4 + i] = shadow.first_view;
            }
        }
    }
    static_cast<void>(
        device_->UploadBuffer(lights_[frame_slot_], offsetof(LightingBlock, sun_views), views, sizeof(views)).ok);
}

bool ParticlePass::AddToGraph(renderer::RenderGraph* graph, const renderer::GBufferTargets& targets,
                              renderer::GraphResource accum)
{
    ENGINE_ASSERT(graph != nullptr, "ParticlePass::AddToGraph: graph is null");
    if (prepared_count_ == 0)
    {
        return false;
    }
    if (targets.samples != samples_ && renderer::HasAntiAliasingShaders(device_->Caps().shader_format))
    {
        samples_ = targets.samples;
        DestroyPipelines();
        BuildPipelines();
        for (u32 i = 0; i < prepared_count_; ++i)
        {
            Prepared& p = prepared_[i];
            if (p.draw->mesh)
            {
                p.mesh_set = p.draw->mesh->Ready() ? MeshPipelines(*p.draw->mesh) : nullptr;
            }
        }
    }
    if (!PipelinesValid())
    {
        return false;  // logged when the pipelines were built
    }
    targets_ = targets;
    accum_ = accum;
    Mat4 offset = Mat4::Identity();
    offset.col[3] = Vec4(targets.jitter.x, targets.jitter.y, 0.0f, 1.0f);
    jitter_ = offset;
    masked_ = targets.reactive.IsValid() && reactive_ok_ && !debug_view_ && samples_ == 1;
    if (!shadows_ || !targets_.shadows.views.buffer.IsValid())
    {
        targets_.shadows = {};
    }
    UploadShadows(targets_.shadows);
    targets_.shadows.lights = {};  // the frame's list: not kept past this call
    renderer::PassBuilder pass = graph->AddPass("particles", &ParticlePass::Record, this);
    pass.Read(targets.depth, renderer::GraphUsage::Sampled).ReadWrite(accum, renderer::GraphUsage::ColorAttachment);
    if (targets_.shadows.sun_map.IsValid())
    {
        pass.Read(targets_.shadows.sun_map, renderer::GraphUsage::Sampled);
    }
    if (targets_.shadows.atlas.IsValid())
    {
        pass.Read(targets_.shadows.atlas, renderer::GraphUsage::Sampled);
    }
    if (masked_)
    {
        pass.ReadWrite(targets.reactive, renderer::GraphUsage::ColorAttachment);
    }
    return true;
}

void ParticlePass::Record(const renderer::PassExecuteContext& context, void* user)
{
    ParticlePass* self = static_cast<ParticlePass*>(user);
    rhi::CommandList* list = context.list;
    // The sorts first (compute work cannot sit inside the rendering pass), and the ring in the state the vertex shader
    // reads.
    for (u32 i = 0; i < self->prepared_count_; ++i)
    {
        Prepared& p = self->prepared_[i];
        if (p.cpu)
        {
            continue;
        }
        const ParticleDraw& d = *p.draw;
        rhi::ResourceState ring = d.ring_state != nullptr ? *d.ring_state : rhi::ResourceState::ShaderRead;
        if (p.sorted)
        {
            // The sort sees the particles where they are kept: a local-space emitter's eye is moved instead.
            if (d.sorter->Record(list, d.record, {self->view_.eye - d.origin, self->view_.forward}, ring))
            {
                d.sorter->IndicesToRead(list);
                ring = rhi::ResourceState::ShaderRead;
            }
            else
            {
                p.sorted = false;  // the sorter was released since Prepare: draw in the ring's order
            }
        }
        if (!p.sorted && ring != rhi::ResourceState::ShaderRead)
        {
            list->Barrier(d.gpu->Storage(), ring, rhi::ResourceState::ShaderRead);
            ring = rhi::ResourceState::ShaderRead;
        }
        if (d.ring_state != nullptr)
        {
            *d.ring_state = ring;
        }
    }
    const rhi::TextureDesc& desc = context.graph->TextureDescOf(self->accum_);
    rhi::RenderingDesc rd;
    rd.color_count = 1;
    rd.color[0].texture = context.graph->ResolvedTexture(self->accum_);
    rd.color[0].load = rhi::LoadOp::Load;
    if (self->masked_)
    {
        rd.color_count = 2;
        rd.color[1].texture = context.graph->ResolvedTexture(self->targets_.reactive);
        rd.color[1].load = rhi::LoadOp::Load;
    }
    list->BeginRendering(rd);
    list->SetViewport(
        rhi::Viewport{0.0f, 0.0f, static_cast<f32>(desc.width), static_cast<f32>(desc.height), 0.0f, 1.0f});
    list->SetScissor(rhi::ScissorRect{0, 0, desc.width, desc.height});
    for (u32 i = 0; i < self->prepared_count_; ++i)
    {
        const Prepared& p = self->prepared_[i];
        const ParticleDraw& d = *p.draw;
        rhi::BufferHandle ring = p.cpu ? self->feed_[self->frame_slot_][p.look_index].buffer : d.gpu->Storage();
        rhi::BufferHandle indices = p.sorted ? d.sorter->Indices() : ring;
        rhi::BindGroupEntry e[11];
        e[0].binding = 0;
        e[0].buffer = ring;
        e[1].binding = 1;
        e[1].buffer = indices;
        e[2].binding = 2;
        e[2].buffer = self->look_[self->frame_slot_];
        e[2].offset = static_cast<u64>(p.look_index) * self->look_stride_;
        e[2].size = sizeof(GpuLookParams);
        e[3].binding = 3;
        e[3].texture = d.texture && d.texture->Valid() ? d.texture->Handle() : self->white_;
        e[4].binding = 4;
        e[4].sampler = self->sampler_;
        e[5].binding = 5;
        e[5].texture = context.graph->ResolvedTexture(self->targets_.depth);
        e[6].binding = 6;
        e[6].buffer = self->lights_[self->frame_slot_];
        e[6].size = LightingStride(self->shadows_);
        const renderer::SceneShadows& shadows = self->targets_.shadows;
        e[7].binding = 7;
        // Without shadows no view is named: any buffer will do.
        e[7].buffer = shadows.views.buffer.IsValid() ? shadows.views.buffer : self->lights_[self->frame_slot_];
        e[7].offset = shadows.views.buffer.IsValid() ? shadows.views.offset : 0;
        e[7].size = shadows.views.buffer.IsValid() ? shadows.views.size : sizeof(LightingBlock);
        e[8].binding = 8;
        e[8].texture = shadows.sun_map.IsValid() ? context.graph->ResolvedTexture(shadows.sun_map)
                                                 : self->no_shadow_map_;
        e[9].binding = 9;
        e[9].sampler = self->shadow_sampler_;
        e[10].binding = 10;
        e[10].texture = shadows.atlas.IsValid() ? context.graph->ResolvedTexture(shadows.atlas) : self->no_shadow_map_;
        rhi::BindGroupDesc gd;
        gd.layout = self->layout_;
        gd.entries = rhi::Span<rhi::BindGroupEntry>(e, self->shadows_ ? 11 : 7);
        gd.transient = true;
        const rhi::BindGroupHandle group = self->device_->CreateBindGroup(gd);
        if (!group.IsValid())
        {
            continue;
        }
        DrawPush push = {};
        const Mat4 view_projection = self->jitter_ * self->view_.view_projection;
        MemCopy(push.view_projection, &view_projection, sizeof(push.view_projection));
        push.right[0] = self->view_.right.x;
        push.right[1] = self->view_.right.y;
        push.right[2] = self->view_.right.z;
        push.up[0] = self->view_.up.x;
        push.up[1] = self->view_.up.y;
        push.up[2] = self->view_.up.z;
        push.right[3] = self->view_.eye.x;
        push.up[3] = self->view_.eye.y;
        push.eye_z = self->view_.eye.z;
        push.near_plane = self->view_.near_plane;
        push.far_plane = self->view_.far_plane;
        push.unused = 0.0f;
        push.stride = p.stride_words;
        push.capacity = p.capacity;
        push.window_first = p.window_first;
        push.mode = BlendIndex(p.blend) | (p.sorted ? kModeSorted : 0u);
        if (d.mesh)
        {
            const rhi::VertexAttributeDesc* position = nullptr;
            const rhi::VertexAttributeDesc* uv = nullptr;
            if (p.mesh_set == nullptr || !MeshAttributes(*d.mesh, &position, &uv) ||
                p.mesh_set->stride != d.mesh->Layout().stride || p.mesh_set->position_offset != position->offset ||
                p.mesh_set->uv_offset != uv->offset)
            {
                continue;  // released or made again with another layout since Prepare
            }
            list->SetPipeline((self->masked_ ? p.mesh_set->reactive : p.mesh_set->pipeline)[BlendIndex(p.blend)]);
            list->SetBindGroup(0, group);
            list->SetPushConstants(0, &push, sizeof(push));
            list->SetVertexBuffer(0, d.mesh->VertexBuffer(), 0);
            list->SetIndexBuffer(d.mesh->IndexBuffer(), 0, d.mesh->IndexFormat());
            list->DrawIndexed(d.mesh->IndexCount(), p.instances, 0, 0, 0);
            continue;
        }
        const bool trail = p.trail_points > 0;  // two triangles per sample, else one quad
        const rhi::PipelineHandle* set = trail ? self->trail_pipeline_
                                               : (p.lit ? self->lit_pipeline_ : self->pipeline_);
        if (self->masked_)
        {
            set = trail ? self->reactive_trail_pipeline_
                        : (p.lit ? self->reactive_lit_pipeline_ : self->reactive_pipeline_);
        }
        const bool debug = self->debug_view_ && !trail && self->debug_pipeline_.IsValid();
        list->SetPipeline(debug ? self->debug_pipeline_ : set[BlendIndex(p.blend)]);
        list->SetBindGroup(0, group);
        list->SetPushConstants(0, &push, sizeof(push));
        list->Draw(trail ? 6 * p.trail_points : 6, p.instances, 0, 0);
    }
    list->EndRendering();
    for (u32 i = 0; i < self->prepared_count_; ++i)
    {
        const Prepared& p = self->prepared_[i];
        if (p.sorted)
        {
            p.draw->sorter->IndicesToWrite(list);
        }
    }
}

}  // namespace vse::particles_render
