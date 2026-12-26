// The atlas with unchanged tiles kept is, texel for texel, the atlas drawn whole every frame, over a sequence of
// changes to casters, lights, the render origin and the device's objects.
#include <catch2/catch_test_macros.hpp>

#include "containers/shared_ptr.h"
#include "cstr/mem_ops.h"
#include "sun_rig.h"

namespace shadow_keep_test
{

using namespace vse;
using namespace vse::renderer;
using namespace gbuffer_rig;
using namespace sun_rig;

// A plane with one morph target that moves it along +x.
void UploadMorphing(rhi::Device* device, GpuMesh* out)
{
    MeshData data;
    REQUIRE(MakePlaneMesh(1.0f, 1.0f, 1, 1, &data) == nullptr);
    MeshGeometry geometry = data.CopyGeometry();
    REQUIRE(geometry.bytes.Get() != nullptr);
    const ByteSpan region = geometry.bytes->Bytes();
    const usize at = (region.Size() + 15) / 16 * 16;
    Vector<byte> bytes;
    bytes.Resize(at + static_cast<usize>(geometry.vertex_count) * kMorphDeltaBytes);
    MemSet(bytes.Data(), 0, bytes.Size());
    MemCopy(bytes.Data(), region.Data(), region.Size());
    for (u32 v = 0; v < geometry.vertex_count; ++v)
    {
        const f32 moved[3] = {1.0f, 0.0f, 0.0f};
        byte* record = bytes.Data() + at + static_cast<usize>(v) * kMorphDeltaBytes;
        MemCopy(record, &v, 4);
        MemCopy(record + 4, moved, 12);
    }
    geometry.bytes = MakeShared<OwnedBytes>(Move(bytes));
    geometry.morph_delta_offset = at;
    geometry.morph_delta_count = geometry.vertex_count;
    geometry.morph_target_count = 1;
    geometry.morph_targets[0].delta_count = geometry.vertex_count;
    geometry.bounds.box.min = geometry.bounds.box.min - Vec3(2, 2, 2);
    geometry.bounds.box.max = geometry.bounds.box.max + Vec3(2, 2, 2);
    geometry.bounds.sphere.radius += 4.0f;
    REQUIRE(geometry.Validate() == nullptr);
    REQUIRE(out->CreateFromGeometry(device, geometry, nullptr, "morphing"));
}

// One of the two rigs and what the script has added to it.
struct Side
{
    SunScene s;
    LightId lamp;
    LightId spot;
    ObjectId crate;
    ObjectId leaf;
    ObjectId morphing;
    MaterialId holes;
    f32 weight = 0.0f;
    Vec3 origin = Vec3(0, 0, 0);
};

Mat4 At(const Vec3& position, f32 size, f32 turn)
{
    return ModelMatrix(position, size, turn);
}

void SetObject(Side& side, ObjectId id, const Mat4& transform)
{
    side.s.scene.SetTransform(id, transform);
}

// The tiles of the atlas, one after another.
Vector<byte> Tiles(Side& side, rhi::Device* device)
{
    Vector<rhi::ScissorRect> tiles;
    const rhi::TextureHandle atlas = side.s.frame.ShadowAtlas(&tiles);
    REQUIRE(atlas.IsValid());
    ShadowPreset preset = ShadowPresetOf(ShadowQuality::Low);
    const usize texel = ShadowMapFormat(*device) == rhi::Format::D16_UNorm ? 2 : 4;
    Vector<byte> all;
    all.Resize(static_cast<usize>(preset.atlas_size) * preset.atlas_size * texel);
    REQUIRE(device->ReadbackTexture(atlas, 0, 0, all.Data(), all.Size(), rhi::ResourceState::ShaderRead));
    Vector<byte> out;
    for (const rhi::ScissorRect& r : tiles)
    {
        for (u32 y = 0; y < r.height; ++y)
        {
            const usize at = ((static_cast<usize>(r.y) + y) * preset.atlas_size + static_cast<u32>(r.x)) * texel;
            out.Append(all.Data() + at, r.width * texel);
        }
    }
    return out;
}

// Whether no texel of two sets of tiles is more than `steps` of the map's format apart.
bool Within(const Vector<byte>& a, const Vector<byte>& b, bool sixteen, u32 steps)
{
    if (steps == 0 || !sixteen)
    {
        return a.Size() == b.Size() && MemCompare(a.Data(), b.Data(), a.Size()) == 0;
    }
    bool near = a.Size() == b.Size();
    for (usize i = 0; near && i + 1 < a.Size(); i += 2)
    {
        u16 x = 0;
        u16 y = 0;
        MemCopy(&x, a.Data() + i, 2);
        MemCopy(&y, b.Data() + i, 2);
        near = static_cast<u32>(x > y ? x - y : y - x) <= steps;
    }
    return near;
}

TEST_CASE("Kept shadow tiles are what drawing every tile gives, through every kind of change", "[rhi][gpu][shadows]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        gpu_test::BackendValidation validation(backend);
        rhi::DevicePtr device = MakeDevice(backend);
        if (!HasShadowShaders(device->Caps().shader_format))
        {
            continue;
        }
        GpuMesh morph_mesh;
        UploadMorphing(device.Get(), &morph_mesh);
        {
            device->BeginFrame();
            rhi::CommandList* list = device->CreateCommandList();
            list->Begin();
            morph_mesh.RecordPrepare(list);
            list->End();
            rhi::CommandList* lists[] = {list};
            device->Submit(lists, 1);
            device->EndFrame();
            device->WaitIdle();
            morph_mesh.MarkReady();
        }
        Side kept;
        Side whole;
        Side* sides[] = {&kept, &whole};
        for (Side* side : sides)
        {
            REQUIRE(side->s.Create(device.Get(), ShadowQuality::Low, AntiAliasing::Off));
            side->s.scene.RemoveLight(side->s.sun);
            Light lamp;
            lamp.type = LightType::Point;
            lamp.position = Vec3(-2.5f, 3.0f, -1.5f);
            lamp.radius = 16.0f;
            lamp.intensity = 30.0f;
            side->lamp = side->s.scene.AddLight(lamp);
            Light spot = lamp;
            spot.type = LightType::Spot;
            spot.position = Vec3(3.0f, 5.0f, 2.0f);
            spot.direction = Vec3(0.5f, 1.0f, 0.25f);
            spot.outer_cone = 0.75f;
            side->spot = side->s.scene.AddLight(spot);
            GBufferOptions options;
            options.alpha_test = true;
            side->holes = CreateGBufferMaterial(side->s.frame.Materials(), side->s.frame.Templates(), options, "holes");
            REQUIRE(side->holes.IsValid());
        }
        whole.s.frame.SetShadowTileKeeping(false);

        u32 step_number = 0;
        const bool sixteen = ShadowMapFormat(*device) == rhi::Format::D16_UNorm;
        // Applies a change to both rigs, draws them and compares; returns how many tiles the keeping one drew.
        const auto step = [&](auto&& change)
        {
            INFO("step " << step_number++);
            for (Side* side : sides)
            {
                change(*side);
                side->s.Draw();
                side->s.Draw();  // the second frame finds everything as it left it
            }
            CHECK(kept.s.frame.Shadows().atlas_tiles_drawn == 0);
            CHECK(Within(Tiles(kept, device.Get()), Tiles(whole, device.Get()), sixteen, 0));
        };
        // As `step`, but returns what the first frame after the change drew.
        u32 steps_apart = 0;  // only a redraw around another render origin may round differently
        const auto changed = [&](auto&& change)
        {
            INFO("step " << step_number++);
            u32 drawn = 0;
            for (Side* side : sides)
            {
                change(*side);
                side->s.Draw();
                if (side == &kept)
                {
                    drawn = kept.s.frame.Shadows().atlas_tiles_drawn;
                }
            }
            CHECK(Within(Tiles(kept, device.Get()), Tiles(whole, device.Get()), sixteen, steps_apart));
            CHECK(whole.s.frame.Shadows().atlas_tiles_drawn == whole.s.frame.Shadows().atlas_tiles);
            return drawn;
        };

        CHECK(changed([](Side&) {}) == kept.s.frame.Shadows().atlas_tiles);
        CHECK(kept.s.frame.Shadows().atlas_tiles >= 4);
        step([](Side&) {});
        // A caster comes, moves and turns; only the tiles that see it are drawn.
        u32 drawn = changed(
            [](Side& side)
            {
                RenderObjectDesc od;
                od.mesh = &side.s.cube;
                od.material = side.s.material.index;
                od.transform = At(Vec3(-2.5f, 0.5f, 1.5f), 0.75f, 0.0f);
                side.crate = side.s.scene.AddObject(od);
            });
        CHECK(drawn > 0);
        CHECK(drawn < kept.s.frame.Shadows().atlas_tiles);
        CHECK(changed([](Side& side) { SetObject(side, side.crate, At(Vec3(-1.5f, 0.5f, 1.5f), 0.75f, 0.0f)); }) > 0);
        CHECK(changed([](Side& side) { SetObject(side, side.crate, At(Vec3(-1.5f, 0.5f, 1.5f), 0.75f, 0.5f)); }) > 0);
        CHECK(changed([](Side& side) { side.s.scene.SetFlags(side.crate, ObjectFlags::kNoShadow); }) > 0);
        CHECK(changed([](Side& side) { side.s.scene.SetFlags(side.crate, 0); }) > 0);
        // Another mesh in the same slot, at the same place.
        CHECK(changed(
                  [](Side& side)
                  {
                      side.s.scene.RemoveObject(side.crate);
                      RenderObjectDesc od;
                      od.mesh = &side.s.floor;
                      od.material = side.s.material.index;
                      od.transform = At(Vec3(-1.5f, 0.5f, 1.5f), 0.75f, 0.5f);
                      side.crate = side.s.scene.AddObject(od);
                  }) > 0);
        // A material with holes, then its cutoff past every alpha.
        CHECK(changed(
                  [](Side& side)
                  {
                      RenderObjectDesc od;
                      od.mesh = &side.s.floor;
                      od.material = side.holes.index;
                      od.transform = At(Vec3(-1.5f, 2.0f, -0.5f), 0.125f, 0.0f);
                      side.leaf = side.s.scene.AddObject(od);
                  }) > 0);
        CHECK(changed([](Side& side) { side.s.frame.Materials()->SetFloat(side.holes, "alpha_cutoff", 2.0f); }) > 0);
        // A morph weight.
        CHECK(changed(
                  [&morph_mesh](Side& side)
                  {
                      RenderObjectDesc od;
                      od.mesh = &morph_mesh;
                      od.material = side.s.material.index;
                      od.transform = At(Vec3(-2.5f, 1.0f, 0.5f), 1.0f, 0.0f);
                      od.morph_weights = &side.weight;
                      od.morph_weight_count = 1;
                      side.morphing = side.s.scene.AddObject(od);
                  }) > 0);
        CHECK(changed([](Side& side) { side.weight = 0.75f; }) > 0);
        step([](Side&) {});
        // The lights: moved, then resized.
        CHECK(changed(
                  [](Side& side)
                  {
                      Light light = *side.s.scene.FindLight(side.lamp);
                      light.position.x += 0.25f;
                      side.s.scene.SetLight(side.lamp, light);
                  }) > 0);
        CHECK(changed(
                  [](Side& side)
                  {
                      Light light = *side.s.scene.FindLight(side.spot);
                      light.outer_cone = 0.875f;
                      side.s.scene.SetLight(side.spot, light);
                  }) == 1);
        CHECK(changed(
                  [](Side& side)
                  {
                      Light light = *side.s.scene.FindLight(side.lamp);
                      light.radius = 14.0f;
                      side.s.scene.SetLight(side.lamp, light);
                  }) > 0);
        step([](Side& side) { side.s.scene.RemoveObject(side.crate); });
        // The render origin moves and every position with it: nothing is drawn for that. Drawing the tiles again with
        // the positions around the new origin rounds some texels to the next step of the map.
        steps_apart = 1;
        CHECK(changed(
                  [](Side& side)
                  {
                      const Vec3 by(16.0f, 0.0f, -8.0f);
                      side.origin = by;
                      side.s.scene.SetRenderOrigin(Vec3d(by.x, by.y, by.z));
                      SetObject(side, side.s.box, At(Vec3(0, kBoxHalf, 0) - by, 2.0f * kBoxHalf, kBoxTurn));
                      SetObject(side, side.s.ground, At(Vec3(0, 0, 0) - by, 1.0f, 0.0f));
                      SetObject(side, side.leaf, At(Vec3(-1.5f, 2.0f, -0.5f) - by, 0.125f, 0.0f));
                      SetObject(side, side.morphing, At(Vec3(-2.5f, 1.0f, 0.5f) - by, 1.0f, 0.0f));
                      for (const LightId id : {side.lamp, side.spot})
                      {
                          Light light = *side.s.scene.FindLight(id);
                          light.position = light.position - by;
                          side.s.scene.SetLight(id, light);
                      }
                      side.s.camera = MakeLookAtCamera(Vec3(1.0f, 7.0f, 6.0f) - by, Vec3(0.5f, 0.25f, 0.5f) - by,
                                                       Vec3(0, 1, 0));
                      side.s.camera.aspect = 1.0f;
                      side.s.camera.far_plane = 60.0f;
                  }) == 0);
        // The camera closes in: faces it no longer sees hold nothing, as after a reset, not what was drawn there.
        const u32 unused_before = kept.s.frame.Shadows().atlas_faces_unused;
        changed(
            [](Side& side)
            {
                const Vec3 by = side.origin;
                side.s.camera = MakeLookAtCamera(Vec3(0.5f, 4.0f, 1.5f) - by, Vec3(1.5f, 0.0f, 1.0f) - by,
                                                 Vec3(0, 1, 0));
                side.s.camera.aspect = 1.0f;
                side.s.camera.fov_y = 0.5f;
                side.s.camera.far_plane = 60.0f;
            });
        CHECK(kept.s.frame.Shadows().atlas_faces_unused > unused_before);
        {
            const Vector<byte> before = Tiles(kept, device.Get());
            for (Side* side : sides)
            {
                side->s.resources.OnDeviceReleasing(0);
                REQUIRE(side->s.resources.OnDeviceCreated(device.Get(), 1));
                side->s.Draw();
            }
            CHECK(Within(before, Tiles(kept, device.Get()), sixteen, 1));
        }
        // A device reset.
        steps_apart = 0;
        CHECK(changed(
                  [&device](Side& side)
                  {
                      side.s.resources.OnDeviceReleasing(0);
                      REQUIRE(side.s.resources.OnDeviceCreated(device.Get(), 1));
                  }) == kept.s.frame.Shadows().atlas_tiles);
        step([](Side&) {});
    }
}

}  // namespace shadow_keep_test
