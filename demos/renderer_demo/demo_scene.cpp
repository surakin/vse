#include "demo_scene.h"

#include "io/file.h"
#include "io/file_system.h"

#include "lang/scalar.h"

#include "demo_assets.h"
#include "scene/components.h"
#include "ecs/query.h"
#include "ecs/transform.h"
#include "scene/render_sync.h"
#include "rhi/rhi_log.h"
#include "cstr/format.h"
#include "cstr/mem_ops.h"

namespace renderer_demo
{

using namespace vse::renderer;

namespace
{

// A small deterministic generator (an LCG): the scene must be the same on every machine.
struct Random
{
    u32 state;
    explicit Random(u32 seed) : state(seed * 2654435761u + 12345u) {}
    u32 Next()
    {
        state = state * 1664525u + 1013904223u;
        return state >> 8;
    }
    f32 Unit() { return static_cast<f32>(Next()) / static_cast<f32>(1u << 24); }
    f32 Range(f32 lo, f32 hi) { return lo + (hi - lo) * Unit(); }
};

constexpr u32 kGroundTilesPerSide = 7;
constexpr u32 kGroundTiles = kGroundTilesPerSide * kGroundTilesPerSide;
constexpr f32 kTileSize = 20.0f;
constexpr f32 kSpacing = 2.4f;

enum MaterialSlot : u32
{
    kGround,
    kPlastic,
    kChecker,
    kStripes,
    kBumps,
    kGold,
    kCopper,
    kEmissive,
    kVertexColor,
    kMaterialCount,            // the materials the shapes are spread over
    kScreen = kMaterialCount,  // only with SceneOptions::screen; not one of the shapes' materials
    kMaterialSlots,
};

Mat4 Transform(const Vec3& position, f32 yaw, f32 scale)
{
    const f32 c = Cos(yaw) * scale;
    const f32 s = Sin(yaw) * scale;
    return Mat4::FromBasis(Vec3(c, 0, -s), Vec3(0, scale, 0), Vec3(s, 0, c), position);
}

// Produces the image of one demo file: read from asset_dir when possible, procedural otherwise. Called at creation and
// again at every device reset, so a texture never keeps its pixels in memory.
bool LoadTextureImage(void* user, TextureImage* out)
{
    const auto* info = static_cast<const TextureLoadInfo*>(user);
    const DemoTexture& texture = *info->texture;
    if (info->asset_dir != nullptr)
    {
        io::Path dir;
        demo::RtexImage image;
        io::Status read_status = io::Status::Of(io::Error::TooLong);
        io::Path file;
        if (io::Path::Parse(StringView(info->asset_dir), io::NativePathStyle(), &dir))
        {
            file = dir.Join(StringView(texture.file));
            read_status = demo::ReadRtex(file, &image);
        }
        if (read_status.Ok() && image.format == texture.format)
        {
            out->desc.width = image.width;
            out->desc.height = image.height;
            out->desc.mip_levels = image.mip_count;
            out->desc.format = image.format;
            out->desc.usage = rhi::TextureUsage::Sampled;
            out->pixels.Resize(image.data.Size());
            MemCopy(out->pixels.Data(), image.data.Data(), image.data.Size());
            return true;
        }
        rhi::RhiLogV(LogVerbosity::Warn, "renderer_demo: %.*s could not be loaded (%s); using the procedural texture",
                     static_cast<int>(file.View().Length()), file.View().Data(),
                     read_status.Ok() ? "the format differs" : io::ErrorName(read_status.error));
    }
    const demo::Pixels pixels = texture.make();
    out->desc.width = pixels.width;
    out->desc.height = pixels.height;
    out->desc.mip_levels = demo::FullMipCount(pixels.width, pixels.height);
    out->desc.format = texture.format;
    out->desc.usage = rhi::TextureUsage::Sampled;
    out->pixels.Resize(pixels.rgba.Size());
    MemCopy(out->pixels.Data(), pixels.rgba.Data(), pixels.rgba.Size());
    out->generate_mips = true;
    return true;
}

// The light orbit's clock, a resource of the demo world: `active` stays false until the first Animate, so a fresh scene
// has its lights at their base positions.
struct DemoClock
{
    f32 seconds = 0.0f;
    bool active = false;
};

// A point light's orbit: its base position and phase.
struct Orbit
{
    Vec3d base;  // world position, the scene's offset included
    f32 phase;
};

struct Placement
{
    u32 mesh;      // 0 sphere, 1 cube, 2 colored sphere, 3 ground tile
    u32 material;  // MaterialSlot
    Mat4 transform;
};

}  // namespace

DemoScene::DemoScene() = default;
DemoScene::~DemoScene()
{
    Destroy();
}

void DemoScene::Destroy()
{
    if (device_ != nullptr)  // null on an empty scene, and after a reset that left no device
    {
        device_->WaitIdle();
    }
    schedule_.Reset();  // the sync's references to the meshes
    world_.Reset();     // the entities' references
    scene_.Reset();
    for (renderer::GpuMeshPtr* mesh : {&sphere_, &colored_sphere_, &cube_, &tile_})
    {
        mesh->Reset();  // the last share destroys the buffers (the device is idle)
    }
    for (renderer::GpuTexturePtr& t : textures_)
    {
        t.Reset();  // the materials that bind a texture still share it; the last share destroys it (the device is idle)
    }
    screen_material_ = MaterialId();
    device_ = nullptr;
    materials_ = nullptr;
}

bool DemoScene::Create(rhi::Device* device, MaterialSystem* materials, const GBufferTemplates& templates,
                       const SceneOptions& options)
{
    Destroy();  // safe on an empty scene and on one a failed reset left without a device
    if (options.objects < kGroundTiles + 15)
    {
        rhi::RhiLogV(LogVerbosity::Error, "renderer_demo: need at least %u objects", kGroundTiles + 15);
        return false;
    }
    device_ = device;
    materials_ = materials;

    sphere_ = MakeShared<renderer::GpuMesh>();
    colored_sphere_ = MakeShared<renderer::GpuMesh>();
    cube_ = MakeShared<renderer::GpuMesh>();
    tile_ = MakeShared<renderer::GpuMesh>();

    // Meshes.
    MeshData sphere, cube, tile, colored;
    const char* error = MakeSphereMesh(1.0f, 32, 16, &sphere);
    if (error == nullptr)
    {
        error = MakeCubeMesh(1.5f, &cube);
    }
    if (error == nullptr)
    {
        error = MakePlaneMesh(kTileSize, kTileSize, 1, 1, &tile);
    }
    if (error == nullptr)
    {
        // A gradient over the sphere's height: sRGB bytes per vertex.
        Vector<u8> colors;
        colors.Resize(static_cast<usize>(sphere.VertexCount()) * 4);
        for (u32 i = 0; i < sphere.VertexCount(); ++i)
        {
            const f32 y = sphere.PositionAt(i)[1] * 0.5f + 0.5f;
            const f32 x = sphere.PositionAt(i)[0] * 0.5f + 0.5f;
            colors[i * 4 + 0] = static_cast<u8>(40 + 200 * y);
            colors[i * 4 + 1] = static_cast<u8>(220 - 160 * y);
            colors[i * 4 + 2] = static_cast<u8>(60 + 180 * x);
            colors[i * 4 + 3] = 255;
        }
        error = MakeColoredMesh(sphere, colors.Data(), sphere.VertexCount(), &colored);
    }
    if (error != nullptr)
    {
        rhi::RhiLogV(LogVerbosity::Error, "renderer_demo: building a mesh failed: %s", error);
        Destroy();
        return false;
    }
    if (!sphere_->Create(device, sphere, "sphere") || !colored_sphere_->Create(device, colored, "colored sphere") ||
        !cube_->Create(device, cube, "cube") || !tile_->Create(device, tile, "ground tile"))
    {
        rhi::RhiLogV(LogVerbosity::Error, "renderer_demo: uploading a mesh failed");
        Destroy();
        return false;
    }
    if (options.resources != nullptr)
    {
        // Keep the geometry so the meshes can be uploaded again after a device reset.
        if (!sphere_->MakeRecreatable(options.resources, sphere, "sphere") ||
            !colored_sphere_->MakeRecreatable(options.resources, colored, "colored sphere") ||
            !cube_->MakeRecreatable(options.resources, cube, "cube") ||
            !tile_->MakeRecreatable(options.resources, tile, "ground tile"))
        {
            rhi::RhiLogV(LogVerbosity::Error, "renderer_demo: registering the meshes failed");
            Destroy();
            return false;
        }
    }
    {
        // Barriers that move the buffers out of their upload state, in one submission.
        device->BeginFrame();
        rhi::CommandList* list = device->CreateCommandList();
        if (list == nullptr)
        {
            device->EndFrame();
            Destroy();
            return false;
        }
        list->Begin();
        sphere_->RecordPrepare(list);
        colored_sphere_->RecordPrepare(list);
        cube_->RecordPrepare(list);
        tile_->RecordPrepare(list);
        list->End();
        rhi::CommandList* lists[] = {list};
        const bool submitted = device->Submit(lists, 1) != 0;
        device->EndFrame();
        device->WaitIdle();
        if (!submitted)
        {
            rhi::RhiLogV(LogVerbosity::Error, "renderer_demo: submitting the mesh uploads failed");
            Destroy();
            return false;
        }
        sphere_->MarkReady();
        colored_sphere_->MarkReady();
        cube_->MarkReady();
        tile_->MarkReady();
    }

    // Textures and materials.
    u32 texture_count = 0;
    const DemoTexture* texture_table = DemoTextures(&texture_count);
    for (u32 i = 0; i < texture_count && i < 3; ++i)
    {
        if (options.asset_dir != nullptr)
        {
            FormatTo(asset_dir_, sizeof(asset_dir_), "%s", options.asset_dir);
        }
        load_info_[i].asset_dir = options.asset_dir != nullptr ? asset_dir_ : nullptr;
        load_info_[i].texture = &texture_table[i];
        textures_[i] = MakeShared<renderer::GpuTexture>();
        if (!textures_[i]->CreateFromLoader(device, &LoadTextureImage, &load_info_[i], options.resources,
                                            texture_table[i].file))
        {
            rhi::RhiLogV(LogVerbosity::Error, "renderer_demo: could not create the texture %s", texture_table[i].file);
            Destroy();
            return false;
        }
    }
    MaterialId ids[kMaterialSlots];
    auto make = [&](MaterialSlot slot, const char* name, GBufferOptions go, Vec4 color, f32 roughness, f32 metallic,
                    f32 emissive)
    {
        ids[slot] = CreateGBufferMaterial(materials, templates, go, name);
        if (!ids[slot].IsValid())
        {
            return false;
        }
        materials->SetVec4(ids[slot], "base_color", color);
        materials->SetFloat(ids[slot], "roughness", roughness);
        materials->SetFloat(ids[slot], "metallic", metallic);
        // The glow is the base colour times `emissive` (glTF coverage Day 2: emission is a colour of its own now, so
        // the demo gives it the colour the old scale of the albedo gave).
        materials->SetVec4(ids[slot], "emissive_color",
                           Vec4(color.x * emissive, color.y * emissive, color.z * emissive, 1));
        return true;
    };
    GBufferOptions plain;
    GBufferOptions bumped;
    bumped.normal_map = true;
    GBufferOptions vertex_colored;
    vertex_colored.vertex_color = true;
    bool ok = make(kGround, "ground", plain, Vec4(1, 1, 1, 1), 0.85f, 0.0f, 0.0f) &&
              make(kPlastic, "plastic", plain, Vec4(0.8f, 0.8f, 0.82f, 1), 0.5f, 0.0f, 0.0f) &&
              make(kChecker, "checker", plain, Vec4(1, 1, 1, 1), 0.6f, 0.0f, 0.0f) &&
              make(kStripes, "stripes", plain, Vec4(1, 1, 1, 1), 0.35f, 0.0f, 0.0f) &&
              make(kBumps, "bumps", bumped, Vec4(0.9f, 0.45f, 0.2f, 1), 0.5f, 0.0f, 0.0f) &&
              make(kGold, "gold", plain, Vec4(1.0f, 0.77f, 0.34f, 1), 0.2f, 1.0f, 0.0f) &&
              make(kCopper, "copper", plain, Vec4(0.95f, 0.5f, 0.35f, 1), 0.6f, 1.0f, 0.0f) &&
              make(kEmissive, "emissive", plain, Vec4(0.1f, 0.8f, 0.7f, 1), 0.8f, 0.0f, 0.9f) &&
              make(kVertexColor, "vertex color", vertex_colored, Vec4(1, 1, 1, 1), 0.5f, 0.0f, 0.0f);
    if (ok && options.screen)
    {
        ok = make(kScreen, "screen", plain, Vec4(1, 1, 1, 1), 1.0f, 0.0f, 1.0f);
        screen_material_ = ids[kScreen];
    }
    if (ok)
    {
        ok = materials->SetTexture(ids[kGround], "albedo_tex", textures_[0]) &&
             materials->SetTexture(ids[kChecker], "albedo_tex", textures_[0]) &&
             materials->SetTexture(ids[kStripes], "albedo_tex", textures_[1]) &&
             materials->SetTexture(ids[kBumps], "normal_tex", textures_[2]);  // owners, so a device reset keeps them
    }
    if (!ok)
    {
        rhi::RhiLogV(LogVerbosity::Error, "renderer_demo: creating the materials failed");
        Destroy();
        return false;
    }

    // Placements: the ground tiles, then the shapes on a grid.
    Random random(options.seed);
    Vector<Placement> placements;
    placements.Reserve(options.objects);
    const f32 half_tiles = static_cast<f32>(kGroundTilesPerSide) * 0.5f;
    for (u32 z = 0; z < kGroundTilesPerSide; ++z)
    {
        for (u32 x = 0; x < kGroundTilesPerSide; ++x)
        {
            placements.Push(Placement{3, kGround,
                                      Transform(Vec3((static_cast<f32>(x) + 0.5f - half_tiles) * kTileSize, 0,
                                                     (static_cast<f32>(z) + 0.5f - half_tiles) * kTileSize),
                                                0, 1)});
        }
    }
    const u32 shapes = options.objects - kGroundTiles;
    const u32 columns = static_cast<u32>(Ceil(Sqrt(static_cast<f32>(shapes) * 1.6f)));
    const u32 rows = (shapes + columns - 1) / columns;
    const f32 width = static_cast<f32>(columns - 1) * kSpacing;
    const f32 depth = static_cast<f32>(rows - 1) * kSpacing;
    for (u32 i = 0; i < shapes; ++i)
    {
        const u32 cx = i % columns;
        const u32 cz = i / columns;
        const f32 scale = random.Range(0.55f, 0.85f);
        const bool is_cube = (cx + cz) % 3 == 0;
        const u32 slot = kPlastic + (i * 7 + cz) % (kMaterialCount - kPlastic);
        u32 mesh = is_cube ? 1u : 0u;
        if (slot == kVertexColor)
        {
            mesh = 2;  // only the colored sphere has per-vertex colors
        }
        const f32 rest = mesh == 1 ? 0.75f * scale : scale;  // sit on the ground
        // Each random value is drawn in its own statement: the order of evaluation of function arguments is
        // unspecified, and the scene must be the same whatever the compiler.
        const f32 jitter_x = random.Range(-0.25f, 0.25f);
        const f32 jitter_z = random.Range(-0.25f, 0.25f);
        const f32 yaw = random.Range(0.0f, 6.2831853f);
        const Vec3 position(static_cast<f32>(cx) * kSpacing - width * 0.5f + jitter_x, rest,
                            static_cast<f32>(cz) * kSpacing - depth * 0.5f + jitter_z);
        placements.Push(Placement{mesh, slot, Transform(position, yaw, scale)});
    }
    radius_ = Sqrt(width * width + depth * depth) * 0.5f + 2.0f;

    // Add the objects, in their natural order or in a shuffled one (a Fisher-Yates shuffle with its own generator).
    Vector<u32> order;
    order.Resize(placements.Size());
    for (u32 i = 0; i < placements.Size(); ++i)
    {
        order[i] = i;
    }
    if (options.add_order_seed != 0)
    {
        Random shuffle(options.add_order_seed);
        for (usize i = order.Size() - 1; i > 0; --i)
        {
            const usize j = shuffle.Next() % (i + 1);
            const u32 t = order[i];
            order[i] = order[j];
            order[j] = t;
        }
    }
    light_capacity_ = options.lights + 2;
    RenderSceneDesc sd;
    sd.max_objects = options.objects + (options.screen ? 1u : 0u);
    sd.max_lights = light_capacity_ < kMaxLights ? light_capacity_ : kMaxLights;
    scene_ = MakeUnique<RenderScene>(sd);
    world_ = MakeUnique<ecs::World>();
    schedule_ = MakeUnique<ecs::Schedule>();
    world_->SetResource(ecs::TransformReport{});
    scene::SceneLink link{scene_.Get()};
    link.origin = options.origin_offset;
    world_->SetResource(link);
    world_->SetResource(scene::SceneSyncReport{});
    world_->SetResource(scene::ActiveCamera{});
    world_->SetResource(scene::CameraOutput{});
    world_->SetResource(DemoClock{});
    // Objects are entities created in the order the scene adds them (the sync mirrors them in that order, which the
    // picture and the tests rely on).
    const renderer::GpuMeshPtr meshes[4] = {sphere_, cube_, colored_sphere_, tile_};
    for (usize i = 0; i < order.Size(); ++i)
    {
        const Placement& p = placements[order[i]];
        scene::MeshRenderer mr;
        mr.mesh = meshes[p.mesh];
        mr.material = ids[p.material].index;
        ecs::WorldTransform w = ecs::WorldTransform::FromMatrix(p.transform);
        w.position = w.position + options.origin_offset;
        world_->Create(w, mr);
    }
    expected_objects_ = static_cast<u32>(order.Size());
    if (options.screen)
    {  // the plane's x, normal and z become the screen's right, towards +z and down
        scene::MeshRenderer mr;
        mr.mesh = tile_;
        mr.material = screen_material_.index;
        const f32 sx = options.screen_width / kTileSize;
        const f32 sz = options.screen_height / kTileSize;
        ecs::WorldTransform w = ecs::WorldTransform::FromMatrix(
            Mat4::FromBasis(Vec3(sx, 0, 0), Vec3(0, 0, 1), Vec3(0, -sz, 0), options.screen_center));
        w.position = w.position + options.origin_offset;
        world_->Create(w, mr);
        ++expected_objects_;
    }

    // Lights: one sun, a little ambient, and the point lights scattered over the shapes at low height. The sync adds
    // lights archetype by archetype in creation order: the sun and the ambient light share one archetype that is made
    // before the point lights' (which also carry an Orbit), so the render scene's light slots are 0 sun, 1 ambient, 2..
    // points, as before the port.
    scene::LightSource sun;
    sun.type = LightType::Directional;
    sun.direction = Vec3(0.35f, 0.8f, 0.45f);
    sun.color = Vec3(1.0f, 0.95f, 0.85f);
    sun.intensity = 0.9f;
    world_->Create(ecs::LocalTransform{}, ecs::WorldTransform{}, sun);
    scene::LightSource ambient;
    ambient.type = LightType::Ambient;
    ambient.color = Vec3(0.35f, 0.4f, 0.5f);
    ambient.intensity = 0.15f;
    world_->Create(ecs::LocalTransform{}, ecs::WorldTransform{}, ambient);
    Random lr(options.seed ^ 0x9e3779b9u);
    for (u32 i = 0; i < options.lights; ++i)
    {
        const f32 base_x = lr.Range(-width * 0.5f, width * 0.5f);
        const f32 base_y = lr.Range(0.8f, 2.2f);
        const f32 base_z = lr.Range(-depth * 0.5f, depth * 0.5f);
        const Vec3d base = Vec3d(base_x, base_y, base_z) + options.origin_offset;
        scene::LightSource l;
        l.type = LightType::Point;
        l.radius = lr.Range(3.0f, 5.5f);
        l.intensity = lr.Range(2.0f, 6.0f);
        const f32 hue = lr.Unit();
        l.color = Vec3(0.35f + 0.65f * Abs(Sin(hue * 6.2831853f)), 0.35f + 0.65f * Abs(Sin(hue * 6.2831853f + 2.0f)),
                       0.35f + 0.65f * Abs(Sin(hue * 6.2831853f + 4.0f)));
        const f32 phase = lr.Range(0.0f, 6.2831853f);
        ecs::LocalTransform at;
        at.position = base;
        world_->Create(at, ecs::WorldTransform{}, l, Orbit{base, phase});
    }
    expected_lights_ = options.lights + 2;

    // The camera is an entity too.
    ecs::LocalTransform eye = ecs::LookAt(Vec3(radius_ * 0.55f, radius_ * 0.5f, radius_ * 0.85f), Vec3(0, 0.5f, 0),
                                          Vec3(0, 1, 0));
    scene::Camera lens;
    eye.position = eye.position + options.origin_offset;
    lens.fov_y = 0.9f;
    lens.near_plane = 0.1f;
    lens.far_plane = radius_ * 6.0f + 60.0f;
    world_->Resource<scene::ActiveCamera>().entity = world_->Create(eye, ecs::WorldTransform{}, lens);

    // Per frame: the orbits move the lights, the transforms propagate, the sync mirrors the result.
    schedule_->Add(
        ecs::MakeQuerySystem<ecs::Write<ecs::LocalTransform>, ecs::Read<Orbit>>(
            "light orbits",
            [](ecs::SystemContext& context, ecs::Query<ecs::Write<ecs::LocalTransform>, ecs::Read<Orbit>>& query)
            {
                const DemoClock clock = context.ReadResource<DemoClock>();
                if (!clock.active)
                {
                    return;
                }
                query.ForEach(
                    [&](ecs::LocalTransform& t, const Orbit& o)
                    {
                        const f32 a = clock.seconds * 0.5f + o.phase;
                        t.position = Vec3d(o.base.x + 1.2f * Cos(a), o.base.y + 0.3f * Sin(a * 1.7f),
                                           o.base.z + 1.2f * Sin(a));
                    });
            })
            .ReadsResource<DemoClock>()
            .InStage(ecs::kUpdate));
    schedule_->Add(ecs::MakeTransformSystem("transforms").InStage(ecs::kPostUpdate));
    schedule_->Add(scene::MakeCameraSystem("camera").InStage(ecs::kRender));
    schedule_->Add(scene::MakeRenderSyncSystem("render sync").InStage(ecs::kRender));
    if (!schedule_->Build().ok)
    {
        rhi::RhiLogV(LogVerbosity::Error, "renderer_demo: the scene's schedule does not build");
        Destroy();
        return false;
    }
    schedule_->Run(*world_, 0.0f);
    schedule_->Run(*world_, 0.0f);  // the second frame applies the sync's handles and settles the change stamps
    if (scene_->ObjectCount() != expected_objects_)
    {
        rhi::RhiLogV(LogVerbosity::Error, "renderer_demo: the scene is full");
        Destroy();
        return false;
    }
    if (scene_->LightCount() != expected_lights_)
    {
        rhi::RhiLogV(LogVerbosity::Error, "renderer_demo: the scene cannot hold %u lights", options.lights);
        Destroy();
        return false;
    }
    overview_ = world_->Resource<scene::CameraOutput>().camera;
    return true;
}

void DemoScene::Animate(f32 seconds)
{
    DemoClock& clock = world_->Resource<DemoClock>();
    clock.seconds = seconds;
    clock.active = true;
    schedule_->Run(*world_, 0.0f);
}

Camera DemoScene::OverviewCamera(f32 aspect) const
{
    Camera cam = overview_;
    cam.aspect = aspect;
    return cam;
}

}  // namespace renderer_demo
