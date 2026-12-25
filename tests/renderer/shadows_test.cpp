// The shadow settings, the presets and what a device's limits make of them (Phase 35 Day 647).
#include "containers/vector.h"

#include <catch2/catch_test_macros.hpp>

#include "math/matrix.h"
#include "renderer/render_scene.h"
#include "renderer/render_settings.h"
#include "renderer/shadows.h"
#include "rhi/null/null_device.h"

using namespace vse;
using namespace vse::renderer;

namespace
{

rhi::DeviceCaps CapsWithLimit(u32 limit)
{
    rhi::DeviceCaps caps;
    caps.max_texture_dimension_2d = limit;
    return caps;
}

}  // namespace

TEST_CASE("The shadow settings parse, refuse and report their cost", "[renderer][shadows]")
{
    RenderSettings from;
    CHECK(from.GetEnum(settings::kShadows) == static_cast<u32>(ShadowQuality::Off));
    CHECK(from.GetFloat(settings::kShadowDistance) == 80.0f);
    RenderSettings to = from;
    CHECK(to.SetFromString(settings::kShadows, "low") == SetStatus::Ok);
    CHECK(to.GetEnum(settings::kShadows) == static_cast<u32>(ShadowQuality::Low));
    CHECK(to.SetFromString(settings::kShadows, "medium") == SetStatus::Ok);
    CHECK(to.GetEnum(settings::kShadows) == static_cast<u32>(ShadowQuality::Medium));
    CHECK(to.SetFromString(settings::kShadows, "high") == SetStatus::Ok);
    CHECK(to.GetEnum(settings::kShadows) == static_cast<u32>(ShadowQuality::High));
    CHECK(to.SetFromString(settings::kShadows, "ultra") == SetStatus::OutOfRange);
    CHECK(to.GetEnum(settings::kShadows) == static_cast<u32>(ShadowQuality::High));
    CHECK(DiffSettings(from, to, Capabilities()).cost == CostClass::PipelineRebuild);

    RenderSettings farther = from;
    CHECK(farther.SetFloat(settings::kShadowDistance, 200.0f) == SetStatus::Ok);
    CHECK(DiffSettings(from, farther, Capabilities()).cost == CostClass::Dynamic);
    CHECK(farther.SetFloat(settings::kShadowDistance, 1.0f) == SetStatus::Clamped);
    CHECK(farther.GetFloat(settings::kShadowDistance) == 10.0f);
    CHECK(farther.SetFloat(settings::kShadowDistance, 5000.0f) == SetStatus::Clamped);
    CHECK(farther.GetFloat(settings::kShadowDistance) == 1000.0f);
}

TEST_CASE("A device's limits make the shadow maps smaller or turn them off", "[renderer][shadows]")
{
    u32 width = 1;
    u32 height = 1;
    SunMapExtent(ShadowPresetOf(ShadowQuality::Off), &width, &height);
    CHECK(width == 0);
    CHECK(height == 0);
    CHECK(ResolveShadows(ShadowQuality::Off, CapsWithLimit(16384)).quality == ShadowQuality::Off);

    for (const ShadowQuality quality : {ShadowQuality::Low, ShadowQuality::Medium, ShadowQuality::High})
    {
        const ResolvedShadows whole = ResolveShadows(quality, CapsWithLimit(16384));
        CHECK(whole.quality == quality);
        CHECK_FALSE(whole.reduced);
        CHECK(whole.preset.cascade_size == ShadowPresetOf(quality).cascade_size);
        CHECK(whole.preset.atlas_size == ShadowPresetOf(quality).atlas_size);
        // The cascades fit the map side by side.
        SunMapExtent(whole.preset, &width, &height);
        CHECK(width / whole.preset.cascade_size * (height / whole.preset.cascade_size) >= whole.preset.cascade_count);
        for (u32 limit = 1024; limit <= 16384; limit += 512)
        {
            const ResolvedShadows r = ResolveShadows(quality, CapsWithLimit(limit));
            CHECK(r.quality == quality);
            SunMapExtent(r.preset, &width, &height);
            CHECK(width <= limit);
            CHECK(height <= limit);
            CHECK(r.preset.atlas_size <= limit);
            CHECK(r.preset.max_tile_size >= kMinShadowTile);
            CHECK(r.preset.max_tile_size * 8 <= r.preset.atlas_size);
            CHECK(r.preset.cascade_count == whole.preset.cascade_count);
            const bool smaller = r.preset.atlas_size != whole.preset.atlas_size ||
                                 r.preset.cascade_size != whole.preset.cascade_size;
            CHECK(r.reduced == smaller);
        }
        CHECK(ResolveShadows(quality, CapsWithLimit(1023)).quality == ShadowQuality::Off);
    }
    const ResolvedShadows high = ResolveShadows(ShadowQuality::High, CapsWithLimit(4096));
    CHECK(high.reduced);
    CHECK(high.preset.atlas_size == 4096);
    CHECK(high.preset.max_tile_size == 512);
    CHECK(high.preset.cascade_size == 2048);

    rhi::DeviceCaps caps = CapsWithLimit(16384);
    caps.shader_format = rhi::ShaderFormat::Dxil;
    CHECK(ResolveShadows(ShadowQuality::High, caps).quality == ShadowQuality::Off);
    caps.shader_format = rhi::ShaderFormat::MetalLib;
    CHECK(ResolveShadows(ShadowQuality::High, caps).quality == ShadowQuality::Off);
    caps.shader_format = rhi::ShaderFormat::Spirv;
    caps.depth_format = rhi::Format::Undefined;
    CHECK(ResolveShadows(ShadowQuality::High, caps).quality == ShadowQuality::Off);
}

TEST_CASE("Culling leaves shadow-only objects out in both modes and keeps the ones without a shadow",
          "[renderer][shadows]")
{
    rhi::NullDevicePtr device = rhi::CreateNullDevice();
    MeshData data;
    REQUIRE(MakeSphereMesh(1.0f, 16, 8, &data) == nullptr);
    GpuMesh mesh;
    REQUIRE(mesh.Create(device.Get(), data, "sphere"));
    RenderScene scene(RenderSceneDesc{8, 1});
    RenderObjectDesc desc;
    desc.mesh = &mesh;
    const ObjectId plain = scene.AddObject(desc);
    desc.flags = ObjectFlags::kNoShadow;
    const ObjectId no_shadow = scene.AddObject(desc);
    desc.flags = ObjectFlags::kShadowOnly;
    const ObjectId shadow_only = scene.AddObject(desc);
    REQUIRE(shadow_only.IsValid());
    // Everything within 100 units, seen from z = -50.
    Mat4 view = Mat4::Identity();
    view.col[0].x = 0.01f;
    view.col[1].y = 0.01f;
    view.col[2].z = 0.01f;
    view.col[3].z = 0.5f;
    const Frustum all = Frustum::FromViewProjection(view);
    Vector<u32> out;
    out.Resize(scene.SlotCount());
    for (const RenderScene::CullMode mode : {RenderScene::CullMode::Flat, RenderScene::CullMode::Bvh})
    {
        scene.SetCullMode(mode);
        const u32 count = scene.Cull(all, out.Data(), static_cast<u32>(out.Size()));
        REQUIRE(count == 2);
        CHECK(out[0] == plain.index);
        CHECK(out[1] == no_shadow.index);
    }
}
