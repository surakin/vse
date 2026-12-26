#include "renderer/lighting.h"
#include "renderer/antialiasing.h"

#include "lang/scalar.h"

#include "fullscreen.vert.dxil.inc"
#include "lighting_msaa.frag.dxil.inc"
#include "point_light_msaa.frag.dxil.inc"
#include "tonemap_msaa.frag.dxil.inc"
#include "lighting.frag.dxil.inc"
#include "point_light.frag.dxil.inc"
#include "point_light.vert.dxil.inc"
#include "algorithm.h"
#include "log/assert.h"
#include "renderer/renderer_log.h"
#include "renderer/shadow_pass.h"
#include "tonemap.frag.dxil.inc"
#include "sync/atomic.h"

namespace vse::renderer
{

namespace
{

constexpr f32 kPi = 3.14159265358979323846f;

f32 Saturate(f32 v)
{
    return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
}

f32 Dot(const Vec3& a, const Vec3& b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

Vec3 Normalized(const Vec3& v)
{
    const f32 len = Sqrt(Dot(v, v));
    return Vec3(v.x / len, v.y / len, v.z / len);
}

}  // namespace

Vec3 ShadeLight(const SurfacePoint& s, const Vec3& view, const Vec3& light, const Vec3& radiance)
{
    const f32 nl = Saturate(Dot(s.normal, light));
    if (nl <= 0.0f)
    {
        return Vec3(0, 0, 0);
    }
    const f32 nv = FMax(Dot(s.normal, view), 1e-4f);
    const Vec3 vl = view + light;
    const Vec3 h = Dot(vl, vl) > 1e-10f ? Normalized(vl) : s.normal;
    const f32 nh = Saturate(Dot(s.normal, h));
    const f32 vh = Saturate(Dot(view, h));
    const f32 r = FMax(s.roughness, 0.045f);
    const f32 a = r * r;
    const f32 a2 = a * a;
    const f32 d_term = nh * nh * (a2 - 1.0f) + 1.0f;
    const f32 d = a2 / (kPi * d_term * d_term);
    const f32 vis = 0.5f / (nl * Sqrt(nv * nv * (1.0f - a2) + a2) + nv * Sqrt(nl * nl * (1.0f - a2) + a2));
    const f32 fresnel = Pow(1.0f - vh, 5.0f);
    const f32 f0[3] = {0.04f + (s.albedo.x - 0.04f) * s.metallic, 0.04f + (s.albedo.y - 0.04f) * s.metallic,
                       0.04f + (s.albedo.z - 0.04f) * s.metallic};
    const f32 albedo[3] = {s.albedo.x, s.albedo.y, s.albedo.z};
    const f32 rad[3] = {radiance.x, radiance.y, radiance.z};
    f32 out[3];
    for (int c = 0; c < 3; ++c)
    {
        const f32 f = f0[c] + (1.0f - f0[c]) * fresnel;
        const f32 diffuse = albedo[c] * (1.0f - s.metallic);
        const f32 specular = kPi * d * vis * f;
        out[c] = (diffuse + specular) * rad[c] * nl;
    }
    return Vec3(out[0], out[1], out[2]);
}

Vec3 ShadeSkyReflection(const SurfacePoint& s, const Vec3& view, const Vec3& sky, f32 intensity)
{
    if (intensity <= 0.0f)
    {
        return Vec3(0, 0, 0);
    }
    const f32 nv = Saturate(Dot(s.normal, view));
    const f32 fresnel = Pow(1.0f - nv, 5.0f);
    const f32 albedo[3] = {s.albedo.x, s.albedo.y, s.albedo.z};
    const f32 sky_rgb[3] = {sky.x, sky.y, sky.z};
    f32 out[3];
    for (int c = 0; c < 3; ++c)
    {
        const f32 f0 = 0.04f + (albedo[c] - 0.04f) * s.metallic;
        const f32 ceiling = FMax(1.0f - s.roughness, f0);
        out[c] = sky_rgb[c] * intensity * (f0 + (ceiling - f0) * fresnel) * s.occlusion;
    }
    return Vec3(out[0], out[1], out[2]);
}

Vec3 ShadeAmbient(const SurfacePoint& s, const Vec3& ambient)
{
    const f32 k = (1.0f - s.metallic) * s.occlusion;
    return Vec3(s.albedo.x * k * ambient.x, s.albedo.y * k * ambient.y, s.albedo.z * k * ambient.z);
}

f32 TonemapAces(f32 x)
{
    return Saturate((x * (2.51f * x + 0.03f)) / (x * (2.43f * x + 0.59f) + 0.14f));
}

Vec3 ReconstructWorldPosition(u32 pixel_x, u32 pixel_y, f32 depth, u32 width, u32 height,
                              const Mat4& inverse_view_projection)
{
    const f32 nx = (static_cast<f32>(pixel_x) + 0.5f) / static_cast<f32>(width) * 2.0f - 1.0f;
    const f32 ny = (static_cast<f32>(pixel_y) + 0.5f) / static_cast<f32>(height) * 2.0f - 1.0f;
    const Vec4 c = inverse_view_projection * Vec4(nx, ny, depth, 1.0f);
    return Vec3(c.x / c.w, c.y / c.w, c.z / c.w);
}

f32 SpotLightFactor(f32 cos_angle, f32 inner_cone, f32 outer_cone)
{
    const f32 cos_inner = Cos(inner_cone);
    const f32 cos_outer = Cos(outer_cone);
    const f32 scale = 1.0f / FMax(1e-3f, cos_inner - cos_outer);
    const f32 t = Saturate(cos_angle * scale - cos_outer * scale);
    return t * t;
}

f32 PointLightAttenuation(f32 distance, f32 radius)
{
    const f32 r = distance / radius;
    const f32 window = Saturate(1.0f - r * r * r * r);
    return window * window / (distance * distance + 1.0f);
}

namespace
{

// The part of a tent of area 1, from -half to half, that is left of x.
f32 TentBefore(f32 x, f32 half)
{
    const f32 left = FMin(FMax(x + half, 0.0f), half);
    const f32 right = FMin(FMax(half - x, 0.0f), half);
    return (left * left + half * half - right * right) / (2.0f * half * half);
}

// The filter's texels along one axis: the first one and the weight of each.
struct FilterAxis
{
    i32 first = 0;
    u32 count = 0;
    f32 weights[6] = {};
};

// `center`: the middle of the filter, in texels of the map.
FilterAxis FilterAlong(f32 center, u32 width)
{
    FilterAxis out;
    if (width < 2)
    {
        const f32 place = center - 0.5f;
        out.first = static_cast<i32>(Floor(place));
        out.count = 2;
        out.weights[1] = place - Floor(place);
        out.weights[0] = 1.0f - out.weights[1];
        return out;
    }
    const f32 half = static_cast<f32>(width) * 0.5f;
    const f32 first = Floor(center - half);
    out.first = static_cast<i32>(first);
    out.count = width + 1;
    for (u32 i = 0; i < out.count; ++i)
    {
        const f32 left = first + static_cast<f32>(i) - center;
        out.weights[i] = TentBefore(left + 1.0f, half) - TentBefore(left, half);
    }
    return out;
}

}  // namespace

f32 ShadowFilter(const ShadowTexels& map, const ShadowViewData& view, const Vec2& uv, f32 depth)
{
    ENGINE_ASSERT(map.width > 0 && map.height > 0 && map.depths.Size() >= static_cast<usize>(map.width) * map.height,
                  "ShadowFilter: the map has no texels or fewer than its size says");
    const u32 width = static_cast<u32>(view.texel.z);
    ENGINE_ASSERT(width <= 5, "ShadowFilter: the filter is wider than 5 texels");
    const f32 across = static_cast<f32>(map.width);
    const f32 down = static_cast<f32>(map.height);
    // A texel past the tile's edge is the one at the edge, as the shader's clamped comparisons read it.
    const i32 left = Max(static_cast<i32>(Floor(view.bounds.x * across)), 0);
    const i32 top = Max(static_cast<i32>(Floor(view.bounds.y * down)), 0);
    const i32 right = Min(static_cast<i32>(Floor(view.bounds.z * across)), static_cast<i32>(map.width) - 1);
    const i32 bottom = Min(static_cast<i32>(Floor(view.bounds.w * down)), static_cast<i32>(map.height) - 1);
    // Far outside the tile every texel is the edge's.
    const f32 x = FMin(FMax(uv.x * across, static_cast<f32>(left) - 8.0f), static_cast<f32>(right) + 8.0f);
    const f32 y = FMin(FMax(uv.y * down, static_cast<f32>(top) - 8.0f), static_cast<f32>(bottom) + 8.0f);
    const FilterAxis columns = FilterAlong(x, width);
    const FilterAxis rows = FilterAlong(y, width);
    f32 lit = 0.0f;
    for (u32 r = 0; r < rows.count; ++r)
    {
        const i32 row = Min(Max(rows.first + static_cast<i32>(r), top), bottom);
        for (u32 c = 0; c < columns.count; ++c)
        {
            const i32 column = Min(Max(columns.first + static_cast<i32>(c), left), right);
            const f32 stored = map.depths[static_cast<usize>(row) * map.width + static_cast<usize>(column)];
            lit += depth <= stored ? rows.weights[r] * columns.weights[c] : 0.0f;
        }
    }
    return lit;
}

f32 ShadowCompare(const ShadowTexels& map, const ShadowViewData& view, const Vec3& world, const Vec3& normal)
{
    f32 offset = view.range.z;
    if (view.range.w > 0.0f)  // a light's view: a texel grows with the distance, which is the clip space's w
    {
        offset += view.range.w * FMax((view.to_map * Vec4(world, 1.0f)).w, 0.0f);
    }
    const Vec4 m = view.to_map * Vec4(world + normal * offset, 1.0f);
    const Vec2 uv(m.x / m.w, m.y / m.w);
    // Behind a light or beside its picture nothing was drawn, so nothing shadows.
    if (view.range.w > 0.0f &&
        (!(m.w > 0.0f) || uv.x < view.bounds.x - view.texel.x || uv.y < view.bounds.y - view.texel.y ||
         uv.x > view.bounds.z + view.texel.x || uv.y > view.bounds.w + view.texel.y))
    {
        return 1.0f;
    }
    return ShadowFilter(map, view, uv, Saturate(m.z / m.w));
}

f32 SunShadow(const ShadowTexels& map, Span<const ShadowViewData> cascades, f32 along, const Vec3& world,
              const Vec3& normal)
{
    for (usize i = 0; i < cascades.Size(); ++i)
    {
        const Vec4& range = cascades[i].range;
        if (along >= range.y)
        {
            continue;
        }
        const f32 lit = ShadowCompare(map, cascades[i], world, normal);
        if (along <= range.x)
        {
            return lit;
        }
        const f32 next = i + 1 < cascades.Size() ? ShadowCompare(map, cascades[i + 1], world, normal) : 1.0f;
        return lit + (next - lit) * (along - range.x) / (range.y - range.x);
    }
    return 1.0f;
}

f32 LightVolumeScale()
{
    return 1.0f / (Cos(kPi / static_cast<f32>(kLightVolumeSegments)) * Cos(kPi / static_cast<f32>(kLightVolumeRings)));
}

Vec3 LightVolumeVertex(u32 index)
{
    ENGINE_ASSERT(index < kLightVolumeVertexCount, "LightVolumeVertex: index out of range");
    // Two triangles per quad, counter-clockwise seen from outside: (slice, ring) = (0,0) (1,0) (0,1) and (1,0) (1,1)
    // (0,1), the order of MakeSphereMesh.
    static const u32 kCorner[6][2] = {{0, 0}, {1, 0}, {0, 1}, {1, 0}, {1, 1}, {0, 1}};
    const u32 quad = index / 6;
    const u32 slice = quad % kLightVolumeSegments + kCorner[index % 6][0];
    const u32 ring = quad / kLightVolumeSegments + kCorner[index % 6][1];
    const f32 theta = kPi * static_cast<f32>(ring) / static_cast<f32>(kLightVolumeRings);
    const f32 phi = 2.0f * kPi * static_cast<f32>(slice) / static_cast<f32>(kLightVolumeSegments);
    const f32 scale = LightVolumeScale();
    return Vec3(Sin(theta) * Cos(phi) * scale, Cos(theta) * scale, Sin(theta) * Sin(phi) * scale);
}

bool LightScreenRect(const FrameData& view, const Vec3& center, f32 radius, u32 width, u32 height,
                     rhi::ScissorRect* out)
{
    ENGINE_ASSERT(out != nullptr && width > 0 && height > 0 && radius > 0.0f, "LightScreenRect: bad arguments");
    f32 min_x = 1e30f, min_y = 1e30f, max_x = -1e30f, max_y = -1e30f;
    bool all_in_front = true;
    for (int corner = 0; corner < 8; ++corner)
    {
        const Vec4 c = view.view_projection * Vec4(center.x + ((corner & 1) ? radius : -radius),
                                                   center.y + ((corner & 2) ? radius : -radius),
                                                   center.z + ((corner & 4) ? radius : -radius), 1.0f);
        if (!(c.w > 1e-4f))
        {
            all_in_front = false;
            break;
        }
        const f32 nx = c.x / c.w;
        const f32 ny = c.y / c.w;
        min_x = FMin(min_x, nx);
        max_x = FMax(max_x, nx);
        min_y = FMin(min_y, ny);
        max_y = FMax(max_y, ny);
    }
    if (!all_in_front)
    {
        *out = rhi::ScissorRect{0, 0, width, height};
        return true;
    }
    // NDC y already carries the projection's flip, so row 0 is the top of the framebuffer, as in the lighting shader.
    const f32 fw = static_cast<f32>(width);
    const f32 fh = static_cast<f32>(height);
    const f32 x0 = FMax(Floor((min_x * 0.5f + 0.5f) * fw), 0.0f);
    const f32 x1 = FMin(Ceil((max_x * 0.5f + 0.5f) * fw), fw);
    const f32 y0 = FMax(Floor((min_y * 0.5f + 0.5f) * fh), 0.0f);
    const f32 y1 = FMin(Ceil((max_y * 0.5f + 0.5f) * fh), fh);
    if (!(x1 > x0) || !(y1 > y0))
    {
        return false;
    }
    *out = rhi::ScissorRect{static_cast<i32>(x0), static_cast<i32>(y0), static_cast<u32>(x1 - x0),
                            static_cast<u32>(y1 - y0)};
    return true;
}

// ---- LightingPass ----

LightingPass::LightingPass(rhi::Device* device, MaterialSystem* materials, FrameResources* frame)
    : device_(device), materials_(materials), frame_(frame)
{
    ENGINE_ASSERT(device != nullptr && materials != nullptr && frame != nullptr,
                  "LightingPass: device, materials or frame is null");
    Build();
}

void LightingPass::Build()
{
    rhi::Device* device = device_;
    vertex_ = rhi::CreateShaderFromSet(*device, shaders::kFullscreenVertShader, rhi::ShaderStage::Vertex);
    fragment_ = rhi::CreateShaderFromSet(*device, shaders::kLightingFragShader, rhi::ShaderStage::Fragment);
    volume_vertex_ = rhi::CreateShaderFromSet(*device, shaders::kPointLightVertShader, rhi::ShaderStage::Vertex);
    volume_fragment_ = rhi::CreateShaderFromSet(*device, shaders::kPointLightFragShader, rhi::ShaderStage::Fragment);
    env_bindings_ = device->Caps().cube_textures;
    shadow_bindings_ = HasShadowShaders(device->Caps().shader_format);
    layout_ = CreateLayout(false);
    if (env_bindings_)
    {
        rhi::TextureDesc cd;
        cd.dimension = rhi::TextureDimension::Cube;
        cd.width = 1;
        cd.height = 1;
        cd.array_layers = 6;
        cd.format = rhi::Format::RGBA8_UNorm;
        cd.usage = rhi::TextureUsage::Sampled | rhi::TextureUsage::CopyDst;
        cd.debug_name = "lighting dummy cube";
        dummy_cube_ = device->CreateTexture(cd);
        const u8 black[4] = {0, 0, 0, 255};
        for (u32 face = 0; dummy_cube_.IsValid() && face < 6; ++face)
        {
            if (!device->UploadTexture(dummy_cube_, 0, face, black, 4).ok)
            {
                device->DestroyTexture(dummy_cube_);
                dummy_cube_ = {};
            }
        }
        rhi::SamplerDesc sd;
        sd.address_u = sd.address_v = sd.address_w = rhi::AddressMode::ClampToEdge;
        sd.debug_name = "lighting environment";
        env_sampler_ = device->CreateSampler(sd);
        if (!dummy_cube_.IsValid() || !env_sampler_.IsValid())
        {
            RenderLog(LogVerbosity::Error, "LightingPass: creating the environment cube or sampler failed");
            return;
        }
    }
    if (shadow_bindings_)
    {
        rhi::TextureDesc md;
        md.format = ShadowMapFormat(*device);
        md.usage = rhi::TextureUsage::DepthAttachment | rhi::TextureUsage::Sampled | rhi::TextureUsage::CopyDst;
        md.width = 1;
        md.height = 1;
        md.debug_name = "lighting dummy shadow map";
        const u16 far16 = 0xffff;
        const f32 far32 = 1.0f;
        const void* far = md.format == rhi::Format::D16_UNorm ? static_cast<const void*>(&far16) : &far32;
        if (md.format != rhi::Format::Undefined)
        {
            dummy_map_ = device->CreateTexture(md);
        }
        if (dummy_map_.IsValid() && !device->UploadTexture(dummy_map_, 0, 0, far, 0).ok)
        {
            device->DestroyTexture(dummy_map_);
            dummy_map_ = {};
        }
        shadow_sampler_ = CreateShadowSampler(device);
        if (!dummy_map_.IsValid() || !shadow_sampler_.IsValid())
        {
            RenderLog(LogVerbosity::Error, "LightingPass: creating the shadow sampler or its stand-in map failed");
            return;
        }
    }
    if (!vertex_.IsValid() || !fragment_.IsValid() || !volume_vertex_.IsValid() || !volume_fragment_.IsValid() ||
        !layout_.IsValid())
    {
        RenderLog(LogVerbosity::Error, "LightingPass: creating the shaders or the bind group layout failed");
        return;
    }
    CreatePipelines(1, fragment_, volume_fragment_, layout_, &pipeline_, &volume_pipeline_);
}

void LightingPass::CreatePipelines(u32 samples, rhi::ShaderHandle fragment, rhi::ShaderHandle volume_fragment,
                                   rhi::BindGroupLayoutHandle layout, rhi::PipelineHandle* pipeline,
                                   rhi::PipelineHandle* volume_pipeline)
{
    rhi::Device* device = device_;
    MaterialSystem* materials = materials_;
    rhi::GraphicsPipelineDesc gp;
    gp.vertex_shader = vertex_;
    gp.fragment_shader = fragment;
    gp.cull_mode = rhi::CullMode::None;
    gp.color_targets[0].format = kLightAccumFormat;
    gp.color_target_count = 1;
    gp.bind_group_layouts[0] = materials->FrameLayout();
    gp.bind_group_layouts[1] = layout;
    gp.bind_group_layout_count = 2;
    gp.push_constant_bytes = sizeof(Push);
    gp.push_constant_stages = rhi::ShaderStage::Fragment;
    gp.debug_name = "lighting";
    gp.samples = samples;
    *pipeline = device->CreateGraphicsPipeline(gp);
    if (!pipeline->IsValid())
    {
        RenderLog(LogVerbosity::Error, "LightingPass: creating the pipeline failed");
    }

    // The light volume: no vertex buffer, additive blending, front faces culled, no depth attachment.
    rhi::GraphicsPipelineDesc vp;
    vp.vertex_shader = volume_vertex_;
    vp.fragment_shader = volume_fragment;
    vp.cull_mode = rhi::CullMode::Front;
    vp.color_targets[0].format = kLightAccumFormat;
    vp.color_targets[0].blend.enable = true;
    vp.color_targets[0].blend.src_color = rhi::BlendFactor::One;
    vp.color_targets[0].blend.dst_color = rhi::BlendFactor::One;
    vp.color_targets[0].blend.src_alpha = rhi::BlendFactor::One;
    vp.color_targets[0].blend.dst_alpha = rhi::BlendFactor::One;
    vp.color_target_count = 1;
    vp.bind_group_layouts[0] = materials->FrameLayout();
    vp.bind_group_layouts[1] = layout;
    vp.bind_group_layout_count = 2;
    // Draw i picks light i with first_instance; on Direct3D 12 the index comes from the object index stream at slot 0.
    rhi::VertexBindingDesc volume_bindings[1];
    rhi::VertexAttributeDesc volume_attributes[1];
    u32 volume_binding_count = 0;
    u32 volume_attribute_count = 0;
    if (!MaterialSystem::AddObjectIndexAttribute(*device, volume_bindings, &volume_binding_count, 1, volume_attributes,
                                                 &volume_attribute_count, 1, 0))
    {
        RenderLog(LogVerbosity::Error,
                  "LightingPass: the light volume pipeline has no room for the object index attribute");
    }
    vp.vertex_bindings = rhi::Span<rhi::VertexBindingDesc>(volume_bindings, volume_binding_count);
    vp.vertex_attributes = rhi::Span<rhi::VertexAttributeDesc>(volume_attributes, volume_attribute_count);
    vp.debug_name = "point light volume";
    vp.samples = samples;
    *volume_pipeline = device->CreateGraphicsPipeline(vp);
    if (!volume_pipeline->IsValid())
    {
        RenderLog(LogVerbosity::Error, "LightingPass: creating the light volume pipeline failed");
    }
}

void LightingPass::BuildMulti(u32 samples)
{
    ReleaseMulti();
    multi_.samples = samples;  // tried: a failure is not tried again every frame
    if (!HasAntiAliasingShaders(device_->Caps().shader_format) || !vertex_.IsValid())
    {
        return;
    }
    multi_.fragment = rhi::CreateShaderFromSet(*device_, shaders::kLightingMsaaFragShader, rhi::ShaderStage::Fragment,
                                               "lighting msaa");
    multi_.volume_fragment = rhi::CreateShaderFromSet(*device_, shaders::kPointLightMsaaFragShader,
                                                      rhi::ShaderStage::Fragment, "point light msaa");
    multi_.layout = CreateLayout(true);
    if (!multi_.fragment.IsValid() || !multi_.volume_fragment.IsValid() || !multi_.layout.IsValid())
    {
        RenderLog(LogVerbosity::Error, "LightingPass: creating the multisampled shaders or layout failed");
        return;
    }
    CreatePipelines(samples, multi_.fragment, multi_.volume_fragment, multi_.layout, &multi_.pipeline,
                    &multi_.volume_pipeline);
}

void LightingPass::ReleaseMulti()
{
    if (multi_.pipeline.IsValid())
    {
        device_->DestroyPipeline(multi_.pipeline);
    }
    if (multi_.volume_pipeline.IsValid())
    {
        device_->DestroyPipeline(multi_.volume_pipeline);
    }
    if (multi_.layout.IsValid())
    {
        device_->DestroyBindGroupLayout(multi_.layout);
    }
    if (multi_.fragment.IsValid())
    {
        device_->DestroyShader(multi_.fragment);
    }
    if (multi_.volume_fragment.IsValid())
    {
        device_->DestroyShader(multi_.volume_fragment);
    }
    multi_ = {};
}

rhi::BindGroupLayoutHandle LightingPass::CreateLayout(bool multisampled)
{
    rhi::BindingDesc bindings[12];
    for (u32 i = 0; i < 4; ++i)
    {
        bindings[i] = {i, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment, 1};
    }
    // StructuredBuffer<LightData> lights; the light volume's vertex shader reads it too.
    bindings[4] = {4, rhi::BindingType::ReadOnlyStorageBuffer, rhi::ShaderStage::AllGraphics, 1,
                   LightDataStride(device_->Caps().shader_format)};
    // The G-buffer's emissive target (glTF coverage Day 2): the fullscreen pass adds it; the light volumes do not read
    // it.
    bindings[5] = {5, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment, 1};
    // The environment cube and its sampler (the sky's reflection and ambient light), where the device has cube
    // textures; a device without them keeps the six bindings of the flat-sky shader.
    bindings[6] = {6, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment, 1};
    bindings[7] = {7, rhi::BindingType::Sampler, rhi::ShaderStage::Fragment, 1};
    u32 count = env_bindings_ ? 8 : 6;
    if (shadow_bindings_)
    {
        bindings[count++] = {8, rhi::BindingType::ReadOnlyStorageBuffer, rhi::ShaderStage::Fragment, 1,
                             static_cast<u32>(sizeof(ShadowViewData))};
        bindings[count++] = {9, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment, 1};
        bindings[count++] = {10, rhi::BindingType::Sampler, rhi::ShaderStage::Fragment, 1};
        bindings[count++] = {11, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment, 1};
    }
    for (u32 i : {0u, 1u, 2u, 3u, 5u})  // the G-buffer's textures
    {
        bindings[i].multisampled = multisampled;
    }
    rhi::BindGroupLayoutDesc ld;
    ld.entries = rhi::Span<rhi::BindingDesc>(bindings, count);
    return device_->CreateBindGroupLayout(ld);
}

LightingPass::~LightingPass()
{
    registration_.Reset();
    Release();
}

void LightingPass::Release()
{
    if (device_ == nullptr)
    {
        return;
    }
    ReleaseMulti();
    if (volume_pipeline_.IsValid())
    {
        device_->DestroyPipeline(volume_pipeline_);
    }
    if (volume_fragment_.IsValid())
    {
        device_->DestroyShader(volume_fragment_);
    }
    if (volume_vertex_.IsValid())
    {
        device_->DestroyShader(volume_vertex_);
    }
    if (pipeline_.IsValid())
    {
        device_->DestroyPipeline(pipeline_);
    }
    if (env_sampler_.IsValid())
    {
        device_->DestroySampler(env_sampler_);
    }
    if (dummy_cube_.IsValid())
    {
        device_->DestroyTexture(dummy_cube_);
    }
    if (shadow_sampler_.IsValid())
    {
        device_->DestroySampler(shadow_sampler_);
    }
    if (dummy_map_.IsValid())
    {
        device_->DestroyTexture(dummy_map_);
    }
    if (layout_.IsValid())
    {
        device_->DestroyBindGroupLayout(layout_);
    }
    if (fragment_.IsValid())
    {
        device_->DestroyShader(fragment_);
    }
    if (vertex_.IsValid())
    {
        device_->DestroyShader(vertex_);
    }
    shadow_sampler_ = {};
    dummy_map_ = {};
    env_sampler_ = {};
    dummy_cube_ = {};
    volume_pipeline_ = {};
    volume_fragment_ = {};
    volume_vertex_ = {};
    pipeline_ = {};
    layout_ = {};
    fragment_ = {};
    vertex_ = {};
    frame_group_ = {};  // a handle from the old device; Prepare fetches it again
    object_index_stream_ = {};
}

bool LightingPass::Recreate(rhi::Device* device)
{
    device_ = device;
    Build();
    if (!pipeline_.IsValid() || !volume_pipeline_.IsValid())
    {
        RenderLog(LogVerbosity::Error, "LightingPass: recreating the shaders or pipelines failed");
        Release();
        return false;
    }
    return true;
}

void LightingPass::SetEnvironmentCube(const GpuTexturePtr& cube, f32 ambient_intensity, f32 rotation)
{
    ENGINE_ASSERT(ambient_intensity >= 0.0f, "LightingPass::SetEnvironmentCube: the ambient intensity is negative");
    env_cube_ = cube;
    env_ambient_ = ambient_intensity;
    env_rotation_ = rotation;
}

LightSummary LightingPass::Prepare(const RenderScene& scene, const FrameData& view, Span<const LightShadow> shadows)
{
    added_ = false;
    const LightSummary summary = frame_->WriteLights(scene, view, shadows);
    push_.ambient = Vec4(summary.ambient, sky_reflection_);
    push_.sky[0] = reflected_sky_.x;
    push_.sky[1] = reflected_sky_.y;
    push_.sky[2] = reflected_sky_.z;
    push_.directional_count = summary.directional_count;
    // The environment cube, when there is a usable one: the sky the surfaces reflect and the blurry ambient light.
    const bool env = env_bindings_ && env_cube_ && env_cube_->Valid() &&
                     env_cube_->Desc().dimension == rhi::TextureDimension::Cube && env_cube_->Desc().mip_levels > 0;
    for (f32& v : push_.env)
    {
        v = 0.0f;
    }
    push_.env_rot[0] = 1.0f;
    push_.env_rot[1] = 0.0f;
    push_.env_rot[2] = 0.0f;
    push_.env_rot[3] = 0.0f;
    if (env)
    {
        const u32 mips = env_cube_->Desc().mip_levels;
        push_.env[0] = 1.0f;
        push_.env[1] = env_ambient_;
        push_.env[2] = static_cast<f32>(mips - 1);
        push_.env[3] = static_cast<f32>(mips > 3 ? mips - 3 : 0);
        push_.env_rot[0] = Cos(env_rotation_);
        push_.env_rot[1] = Sin(env_rotation_);
        if (env_ambient_ > 0.0f)
        {
            push_.ambient = Vec4(0.0f, 0.0f, 0.0f, sky_reflection_);  // the cube's light replaces the flat ambient
        }
    }
    // One draw per visible point light, in buffer order (nearest first), scissored to its screen rectangle.
    point_draws_.Clear();
    const u32 width = static_cast<u32>(view.viewport.x);
    const u32 height = static_cast<u32>(view.viewport.y);
    ENGINE_ASSERT(width > 0 && height > 0, "LightingPass::Prepare: the viewport size is below 1 pixel");
    prepared_width_ = width;
    prepared_height_ = height;
    const LightData* written = frame_->WrittenLights();
    for (u32 i = 0; i < summary.point_count; ++i)
    {
        const u32 index = summary.directional_count + i;
        PointDraw draw;
        draw.light_index = index;
        const Vec4& pr = written[index].position_radius;
        if (LightScreenRect(view, Vec3(pr.x, pr.y, pr.z), pr.w, width, height, &draw.rect))
        {
            point_draws_.Push(draw);
        }
    }
    lights_ = frame_->LightRegion();
    shadow_views_ = frame_->ShadowViewRegion();
    frame_group_ = materials_->FrameBindGroup(frame_->FrameRegion());
    object_index_stream_ = materials_->ObjectIndexStream();
    return summary;
}

GraphResource LightingPass::AddToGraph(RenderGraph* graph, const GBufferTargets& targets, u32 width, u32 height,
                                       GraphResource sun_map, GraphResource atlas)
{
    ENGINE_ASSERT(graph != nullptr && width > 0 && height > 0,
                  "LightingPass::AddToGraph: graph is null or the size is zero");
    ENGINE_ASSERT(
        !added_,
        "LightingPass::AddToGraph: called twice since the last Prepare; one pass object serves one view per frame");
    ENGINE_ASSERT(width == prepared_width_ && height == prepared_height_,
                  "LightingPass::AddToGraph: the size differs from the viewport given to Prepare");
    added_ = true;
    rhi::TextureDesc td;
    td.width = width;
    td.height = height;
    td.format = kLightAccumFormat;
    td.samples = targets.samples;
    td.usage = rhi::TextureUsage::ColorAttachment | rhi::TextureUsage::Sampled;
    if (targets.samples == 1)
    {
        td.usage = td.usage | rhi::TextureUsage::CopySrc;
    }
    td.debug_name = "light_accum";
    if (targets.samples > 1 && multi_.samples != targets.samples)
    {
        BuildMulti(targets.samples);
    }
    accum_ = graph->CreateTexture("light_accum", td);
    targets_ = targets;
    width_ = width;
    height_ = height;
    sun_map_ = shadow_bindings_ ? sun_map : GraphResource{};
    atlas_ = shadow_bindings_ ? atlas : GraphResource{};
    PassBuilder pass = graph->AddPass("lighting", &LightingPass::Record, this);
    if (sun_map_.IsValid())
    {
        pass.Read(sun_map_, GraphUsage::Sampled);
    }
    if (atlas_.IsValid())
    {
        pass.Read(atlas_, GraphUsage::Sampled);
    }
    pass.Read(targets.albedo, GraphUsage::Sampled)
        .Read(targets.normal, GraphUsage::Sampled)
        .Read(targets.material, GraphUsage::Sampled)
        .Read(targets.depth, GraphUsage::Sampled)
        .Read(targets.emissive, GraphUsage::Sampled)
        .Write(accum_, GraphUsage::ColorAttachment);
    return accum_;
}

void LightingPass::Record(const PassExecuteContext& context, void* user)
{
    LightingPass* self = static_cast<LightingPass*>(user);
    rhi::CommandList* list = context.list;
    rhi::BindGroupHandle textures;
    const bool multisampled = self->targets_.samples > 1;
    const rhi::PipelineHandle pipeline = multisampled ? self->multi_.pipeline : self->pipeline_;
    const rhi::PipelineHandle volume_pipeline = multisampled ? self->multi_.volume_pipeline : self->volume_pipeline_;
    if (pipeline.IsValid() && self->frame_group_.IsValid())
    {
        rhi::BindGroupEntry e[12];
        u32 count = self->env_bindings_ ? 8 : 6;
        e[0].binding = 0;
        e[0].texture = context.graph->ResolvedTexture(self->targets_.albedo);
        e[1].binding = 1;
        e[1].texture = context.graph->ResolvedTexture(self->targets_.normal);
        e[2].binding = 2;
        e[2].texture = context.graph->ResolvedTexture(self->targets_.material);
        e[3].binding = 3;
        e[3].texture = context.graph->ResolvedTexture(self->targets_.depth);
        e[4].binding = 4;
        e[4].buffer = self->lights_.buffer;
        e[4].offset = self->lights_.offset;
        e[4].size = self->lights_.size;
        e[5].binding = 5;
        e[5].texture = context.graph->ResolvedTexture(self->targets_.emissive);
        if (self->env_bindings_)
        {
            const bool env = self->push_.env[0] > 0.5f && self->env_cube_ && self->env_cube_->Valid();
            e[6].binding = 6;
            e[6].texture = env ? self->env_cube_->Handle() : self->dummy_cube_;  // read now: a reset remakes it
            e[7].binding = 7;
            e[7].sampler = self->env_sampler_;
        }
        if (self->shadow_bindings_)
        {
            e[count].binding = 8;
            e[count].buffer = self->shadow_views_.buffer;
            e[count].offset = self->shadow_views_.offset;
            e[count++].size = self->shadow_views_.size;
            e[count].binding = 9;
            e[count++].texture = self->sun_map_.IsValid() ? context.graph->ResolvedTexture(self->sun_map_)
                                                          : self->dummy_map_;
            e[count].binding = 10;
            e[count++].sampler = self->shadow_sampler_;
            e[count].binding = 11;
            e[count++].texture = self->atlas_.IsValid() ? context.graph->ResolvedTexture(self->atlas_)
                                                        : self->dummy_map_;
        }
        rhi::BindGroupDesc gd;
        gd.layout = multisampled ? self->multi_.layout : self->layout_;
        gd.entries = rhi::Span<rhi::BindGroupEntry>(e, count);
        gd.transient = true;
        textures = self->device_->CreateBindGroup(gd);
    }
    rhi::RenderingDesc rd;
    rd.color_count = 1;
    rd.color[0].texture = context.graph->ResolvedTexture(self->accum_);
    rd.color[0].load = rhi::LoadOp::Clear;
    rd.color[0].clear_color[0] = self->background_.x;
    rd.color[0].clear_color[1] = self->background_.y;
    rd.color[0].clear_color[2] = self->background_.z;
    rd.color[0].clear_color[3] = 0.0f;
    list->BeginRendering(rd);
    if (textures.IsValid())
    {
        list->SetPipeline(pipeline);
        list->SetViewport(
            rhi::Viewport{0.0f, 0.0f, static_cast<f32>(self->width_), static_cast<f32>(self->height_), 0.0f, 1.0f});
        list->SetScissor(rhi::ScissorRect{0, 0, self->width_, self->height_});
        list->SetBindGroup(kFrameSet, self->frame_group_);
        list->SetBindGroup(1, textures);
        list->SetPushConstants(0, &self->push_, sizeof(Push));
        list->Draw(3, 1, 0, 0);
        // Point lights: one pipeline, the same bind groups, one draw per light picked by the instance index. The groups
        // are bound again because the pipeline layout differs in its push constant range.
        u32 recorded = 0;
        if (self->point_draws_.Size() > 0 && volume_pipeline.IsValid())
        {
            list->SetPipeline(volume_pipeline);
            list->SetBindGroup(kFrameSet, self->frame_group_);
            list->SetBindGroup(1, textures);
            if (self->object_index_stream_.IsValid())
            {
                list->SetVertexBuffer(0, self->object_index_stream_, 0);
            }
            for (usize i = 0; i < self->point_draws_.Size(); ++i)
            {
                list->SetScissor(self->point_draws_[i].rect);
                list->Draw(kLightVolumeVertexCount, 1, 0, self->point_draws_[i].light_index);
                ++recorded;
            }
        }
        else if (self->point_draws_.Size() > 0)
        {
            RenderLog(LogVerbosity::Error,
                      "LightingPass: the light volume pipeline is missing; point lights are not drawn");
        }
        self->point_draws_recorded_.Store(recorded, MemoryOrder::Relaxed);
    }
    else
    {
        RenderLog(LogVerbosity::Error,
                  "LightingPass: the pipeline or a bind group is missing; the accumulation target stays black");
    }
    list->EndRendering();
}

// ---- TonemapPass ----

TonemapPass::TonemapPass(rhi::Device* device) : device_(device)
{
    ENGINE_ASSERT(device != nullptr, "TonemapPass: device is null");
    Build();
}

void TonemapPass::Build()
{
    rhi::Device* device = device_;
    vertex_ = rhi::CreateShaderFromSet(*device, shaders::kFullscreenVertShader, rhi::ShaderStage::Vertex);
    fragment_ = rhi::CreateShaderFromSet(*device, shaders::kTonemapFragShader, rhi::ShaderStage::Fragment);
    rhi::BindingDesc binding = {0, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment, 1};
    rhi::BindGroupLayoutDesc ld;
    ld.entries = rhi::Span<rhi::BindingDesc>(&binding, 1);
    layout_ = device->CreateBindGroupLayout(ld);
}

TonemapPass::~TonemapPass()
{
    registration_.Reset();
    Release();
}

void TonemapPass::Release()
{
    if (device_ == nullptr)
    {
        return;
    }
    if (pipeline_.IsValid())
    {
        device_->DestroyPipeline(pipeline_);
    }
    if (layout_.IsValid())
    {
        device_->DestroyBindGroupLayout(layout_);
    }
    if (fragment_.IsValid())
    {
        device_->DestroyShader(fragment_);
    }
    if (multi_layout_.IsValid())
    {
        device_->DestroyBindGroupLayout(multi_layout_);
    }
    if (multi_fragment_.IsValid())
    {
        device_->DestroyShader(multi_fragment_);
    }
    if (vertex_.IsValid())
    {
        device_->DestroyShader(vertex_);
    }
    multi_layout_ = {};
    multi_fragment_ = {};
    multisampled_ = false;
    pipeline_ = {};
    layout_ = {};
    fragment_ = {};
    vertex_ = {};
    pipeline_format_ = rhi::Format::Undefined;  // made again by the next AddToGraph, for whatever the output format is
                                                // then
}

bool TonemapPass::Recreate(rhi::Device* device)
{
    device_ = device;
    Build();
    if (!Valid())
    {
        RenderLog(LogVerbosity::Error, "TonemapPass: recreating the shaders or layout failed");
        Release();
        return false;
    }
    return true;
}

bool TonemapPass::Valid() const
{
    return vertex_.IsValid() && fragment_.IsValid() && layout_.IsValid();
}

void TonemapPass::AddToGraph(RenderGraph* graph, GraphResource hdr, GraphResource output, rhi::Format output_format,
                             f32 exposure)
{
    ENGINE_ASSERT(graph != nullptr && output_format != rhi::Format::Undefined,
                  "TonemapPass::AddToGraph: graph is null or the output format is undefined");
    hdr_ = hdr;
    output_ = output;
    push_.exposure = exposure;
    output_format_ = output_format;
    // The pipeline is built here, on the frame's thread, not inside the recording callback.
    const u32 samples = graph->TextureDescOf(hdr).samples > 1 ? graph->TextureDescOf(hdr).samples : 1;
    if (samples > 1 && !multi_fragment_.IsValid() && !multi_layout_.IsValid() &&
        HasAntiAliasingShaders(device_->Caps().shader_format))
    {
        multi_fragment_ = rhi::CreateShaderFromSet(*device_, shaders::kTonemapMsaaFragShader,
                                                   rhi::ShaderStage::Fragment, "tonemap msaa");
        rhi::BindingDesc binding = {0, rhi::BindingType::SampledTexture, rhi::ShaderStage::Fragment, 1};
        binding.multisampled = true;
        rhi::BindGroupLayoutDesc ld;
        ld.entries = rhi::Span<rhi::BindingDesc>(&binding, 1);
        multi_layout_ = device_->CreateBindGroupLayout(ld);
    }
    if (pipeline_format_ != output_format_ || multisampled_ != (samples > 1))
    {
        multisampled_ = samples > 1;
        if (pipeline_.IsValid())
        {
            device_->DestroyPipeline(pipeline_);
        }
        rhi::GraphicsPipelineDesc gp;
        gp.vertex_shader = vertex_;
        gp.fragment_shader = multisampled_ ? multi_fragment_ : fragment_;
        gp.cull_mode = rhi::CullMode::None;
        gp.color_targets[0].format = output_format_;
        gp.color_target_count = 1;
        gp.bind_group_layouts[0] = multisampled_ ? multi_layout_ : layout_;
        gp.bind_group_layout_count = 1;
        gp.push_constant_bytes = sizeof(Push);
        gp.push_constant_stages = rhi::ShaderStage::Fragment;
        gp.debug_name = "tonemap";
        pipeline_ = device_->CreateGraphicsPipeline(gp);
        pipeline_format_ = pipeline_.IsValid() ? output_format_ : rhi::Format::Undefined;
    }
    graph->AddPass("tonemap", &TonemapPass::Record, this)
        .Read(hdr, GraphUsage::Sampled)
        .Write(output, GraphUsage::ColorAttachment);
}

void TonemapPass::Record(const PassExecuteContext& context, void* user)
{
    TonemapPass* self = static_cast<TonemapPass*>(user);
    rhi::Device* device = self->device_;
    if (!self->pipeline_.IsValid())
    {
        RenderLog(LogVerbosity::Error,
                  "TonemapPass: the pipeline for the output format could not be created; nothing is drawn");
        return;
    }
    const rhi::TextureDesc& hd = context.graph->TextureDescOf(self->hdr_);
    rhi::BindGroupEntry e;
    e.binding = 0;
    e.texture = context.graph->ResolvedTexture(self->hdr_);
    rhi::BindGroupDesc gd;
    gd.layout = self->multisampled_ ? self->multi_layout_ : self->layout_;
    gd.entries = rhi::Span<rhi::BindGroupEntry>(&e, 1);
    gd.transient = true;
    const rhi::BindGroupHandle group = device->CreateBindGroup(gd);
    rhi::RenderingDesc rd;
    rd.color_count = 1;
    rd.color[0].texture = context.graph->IsImport(self->output_) ? context.graph->ImportedTexture(self->output_)
                                                                 : context.graph->ResolvedTexture(self->output_);
    rd.color[0].load = rhi::LoadOp::Clear;
    context.list->BeginRendering(rd);
    context.list->SetPipeline(self->pipeline_);
    context.list->SetViewport(
        rhi::Viewport{0.0f, 0.0f, static_cast<f32>(hd.width), static_cast<f32>(hd.height), 0.0f, 1.0f});
    context.list->SetScissor(rhi::ScissorRect{0, 0, hd.width, hd.height});
    context.list->SetBindGroup(0, group);
    context.list->SetPushConstants(0, &self->push_, sizeof(Push));
    context.list->Draw(3, 1, 0, 0);
    context.list->EndRendering();
}

}  // namespace vse::renderer
