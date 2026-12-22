#include "nav_demo_scene.h"

#include "cstr/format.h"
#include "lang/scalar.h"
#include "navigation/nav_mesh.h"
#include "rhi/rhi_log.h"
#include "spatial/spatial_debug.h"

using namespace vse::renderer;

namespace nav_demo_view
{

namespace
{

// The materials: 0 the level, 1 the outline (vertex colours), 2 the door, 3 the crate, then the plaza crowd by state
// (4 to 9: idle, waiting, moving, arrived, blocked, failed) and the walkers by state (10 to 15).
constexpr u32 kLevelMaterial = 0;
constexpr u32 kOutlineMaterial = 1;
constexpr u32 kDoorMaterial = 2;
constexpr u32 kCrateMaterial = 3;
constexpr u32 kCrowdMaterial = 4;
constexpr u32 kWalkerMaterial = 10;
constexpr u32 kMaterialCount = 16;

constexpr f32 kBlobHeight = 1.3f;  // drawn larger than the 0.25 m, 1 m agents so a crowd reads from far away

// The 0xAABBGGRR of a debug line to the four bytes of a vertex colour.
void ColorBytes(u32 abgr, u8 out[4])
{
    out[0] = static_cast<u8>(abgr & 0xFFu);
    out[1] = static_cast<u8>((abgr >> 8) & 0xFFu);
    out[2] = static_cast<u8>((abgr >> 16) & 0xFFu);
    out[3] = 255;
}

ColorVertex MakeVertex(const Vec3& p, const Vec3& n, const u8 color[4])
{
    ColorVertex v;
    v.base.position[0] = p.x;
    v.base.position[1] = p.y;
    v.base.position[2] = p.z;
    v.base.normal[0] = n.x;
    v.base.normal[1] = n.y;
    v.base.normal[2] = n.z;
    v.base.tangent[0] = 1.0f;
    v.base.tangent[1] = 0.0f;
    v.base.tangent[2] = 0.0f;
    v.base.tangent[3] = 1.0f;
    v.base.uv[0] = 0.0f;
    v.base.uv[1] = 0.0f;
    for (u32 i = 0; i < 4; ++i)
    {
        v.color[i] = color[i];
    }
    return v;
}

Mat4 PlaceAndScale(const Vec3& position, const Vec3& scale)
{
    return Mat4::FromBasis(Vec3(scale.x, 0.0f, 0.0f), Vec3(0.0f, scale.y, 0.0f), Vec3(0.0f, 0.0f, scale.z), position);
}

u32 LookOf(const nav_demo::DemoAgent& agent)
{
    return (agent.walker ? kWalkerMaterial : kCrowdMaterial) + static_cast<u32>(agent.view.state);
}

}  // namespace

NavScene::NavScene() = default;

NavScene::~NavScene()
{
    Destroy();
}

void NavScene::Destroy()
{
    if (device_ != nullptr)
    {
        device_->WaitIdle();
    }
    scene_.Reset();  // the scene borrows the meshes: it goes first
    for (u32 i = 0; system_ != nullptr && i < 16; ++i)
    {
        if (ids_[i].IsValid())
        {
            system_->DestroyMaterial(ids_[i]);
            ids_[i] = MaterialId();
        }
    }
    system_ = nullptr;
    agents_.Clear();
    agent_look_.Clear();
    level_.Reset();
    box_.Reset();
    blob_.Reset();
    outline_.Reset();
    outline_lines_ = 0;
    revision_ = 0;
    device_ = nullptr;
}

void NavScene::Prepare(GpuMesh* mesh)
{
    // The barriers that move the buffers out of their upload state, in one submission.
    device_->BeginFrame();
    rhi::CommandList* list = device_->CreateCommandList();
    if (list != nullptr)
    {
        list->Begin();
        mesh->RecordPrepare(list);
        list->End();
        rhi::CommandList* lists[] = {list};
        device_->Submit(lists, 1);
    }
    device_->EndFrame();
    device_->WaitIdle();
    mesh->MarkReady();
}

bool NavScene::Upload(GpuMeshPtr* mesh, const MeshData& data, const char* name)
{
    // Built apart and kept only when whole: a failure leaves `*mesh` as it was.
    GpuMeshPtr made = MakeShared<GpuMesh>();
    if (!made->Create(device_, data, name))
    {
        return false;
    }
    if (resources_ != nullptr && !made->MakeRecreatable(resources_, data, name))
    {
        return false;
    }
    Prepare(made.Get());
    *mesh = made;
    return true;
}

bool NavScene::BuildOutline(nav_demo::DemoWorld* world)
{
    // The module's own drawing: polygon edges (portal edges in their colour) and the links.
    nav::NavDebugOptions o;
    o.polygons = true;
    o.portals = true;
    o.links = true;
    o.lift = 0.08f;
    o.max_lines = 200000;
    Vector<spatial::DebugLine> lines;
    nav::DebugDraw(world->Mesh(), o, Span<const nav::CrowdAgentView>(), &lines);
    Vector<ColorVertex> vertices;
    Vector<u32> indices;
    for (u32 i = 0; i < lines.Size(); ++i)
    {
        u8 color[4];
        ColorBytes(lines[i].color, color);
        const Vec3 a(static_cast<f32>(lines[i].a.x), static_cast<f32>(lines[i].a.y), static_cast<f32>(lines[i].a.z));
        const Vec3 b(static_cast<f32>(lines[i].b.x), static_cast<f32>(lines[i].b.y), static_cast<f32>(lines[i].b.z));
        indices.Push(static_cast<u32>(vertices.Size()));
        vertices.Push(MakeVertex(a, Vec3(0.0f, 1.0f, 0.0f), color));
        indices.Push(static_cast<u32>(vertices.Size()));
        vertices.Push(MakeVertex(b, Vec3(0.0f, 1.0f, 0.0f), color));
    }
    if (vertices.Size() == 0)
    {
        outline_.Reset();
        outline_lines_ = 0;
        revision_ = world->Mesh().Revision();
        return true;
    }
    MeshData data;
    const char* error = data.Set(ColorVertexLayout(), 0, vertices.Data(), static_cast<u32>(vertices.Size()),
                                 rhi::IndexType::UInt32, indices.Data(), static_cast<u32>(indices.Size()),
                                 rhi::PrimitiveTopology::LineList);
    if (error != nullptr)
    {
        rhi::RhiLogV(LogVerbosity::Error, "navigation_demo: the outline mesh failed: %s", error);
        return false;
    }
    if (!Upload(&outline_, data, "nav outline"))
    {
        return false;
    }
    outline_lines_ = static_cast<u32>(lines.Size());
    revision_ = world->Mesh().Revision();
    return true;
}

bool NavScene::Create(rhi::Device* device, MaterialSystem* materials, const GBufferTemplates& templates,
                      nav_demo::DemoWorld* world, const ViewOptions& options)
{
    Destroy();
    device_ = device;
    resources_ = options.resources;
    options_ = options;
    system_ = materials;

    // The level: its triangles, flat shaded, tinted by height (the ground tan, the raised parts steel blue), and the
    // water patch painted over the ground.
    {
        Vector<ColorVertex> vertices;
        Vector<u32> indices;
        const nav::TriangleSet& set = world->Level();
        for (u32 i = 0; i < set.Count(); ++i)
        {
            const nav::SourceTriangle& t = set.At(i);
            Vec3 n = (t.b - t.a).Cross(t.c - t.a);
            const f32 length = Sqrt(n.Dot(n));
            n = length > 0.0f ? n * (1.0f / length) : Vec3(0.0f, 1.0f, 0.0f);
            const f32 top = t.a.y > t.b.y ? (t.a.y > t.c.y ? t.a.y : t.c.y) : (t.b.y > t.c.y ? t.b.y : t.c.y);
            const u8 ground[4] = {0xB8, 0xA9, 0x8A, 255};
            const u8 raised[4] = {0x8F, 0xA3, 0xB8, 255};
            const u8* color = top > 1.05f ? raised : ground;
            const Vec3 corners[3] = {t.a, t.b, t.c};
            for (u32 c = 0; c < 3; ++c)
            {
                indices.Push(static_cast<u32>(vertices.Size()));
                vertices.Push(MakeVertex(corners[c], n, color));
            }
        }
        const u8 water[4] = {0x3A, 0x7C, 0xC8, 255};
        const Vec3 up(0.0f, 1.0f, 0.0f);
        const Vec3 w[4] = {Vec3(4, 1.03f, 24), Vec3(4, 1.03f, 36), Vec3(16, 1.03f, 36), Vec3(16, 1.03f, 24)};
        const u32 quad[6] = {0, 1, 2, 0, 2, 3};
        for (u32 k = 0; k < 6; ++k)
        {
            indices.Push(static_cast<u32>(vertices.Size()));
            vertices.Push(MakeVertex(w[quad[k]], up, water));
        }
        MeshData data;
        const char* error = data.Set(ColorVertexLayout(), 0, vertices.Data(), static_cast<u32>(vertices.Size()),
                                     rhi::IndexType::UInt32, indices.Data(), static_cast<u32>(indices.Size()));
        if (error != nullptr)
        {
            rhi::RhiLogV(LogVerbosity::Error, "navigation_demo: the level mesh failed: %s", error);
            Destroy();
            return false;
        }
        device_ = device;
        if (!Upload(&level_, data, "nav level"))
        {
            Destroy();
            return false;
        }
    }
    {
        MeshData box, blob;
        const char* error = MakeCubeMesh(1.0f, &box);
        if (error == nullptr)
        {
            error = MakeSphereMesh(0.5f, 16, 8, &blob);
        }
        if (error != nullptr || !Upload(&box_, box, "box") || !Upload(&blob_, blob, "blob"))
        {
            rhi::RhiLogV(LogVerbosity::Error, "navigation_demo: building the shapes failed");
            Destroy();
            return false;
        }
    }
    struct Paint
    {
        Vec4 color;
        bool vertex_color;
    };
    static const Paint kPaint[kMaterialCount] = {
        {Vec4(1, 1, 1, 1), true},               // level
        {Vec4(1, 1, 1, 1), true},               // outline
        {Vec4(0.55f, 0.30f, 0.15f, 1), false},  // door
        {Vec4(0.70f, 0.50f, 0.25f, 1), false},  // crate
        {Vec4(0.62f, 0.62f, 0.66f, 1), false},  // crowd: idle
        {Vec4(0.95f, 0.85f, 0.25f, 1), false},  //   waiting for a path
        {Vec4(0.25f, 0.80f, 0.40f, 1), false},  //   moving
        {Vec4(0.25f, 0.55f, 0.95f, 1), false},  //   arrived
        {Vec4(0.90f, 0.25f, 0.20f, 1), false},  //   blocked
        {Vec4(0.80f, 0.20f, 0.75f, 1), false},  //   failed
        {Vec4(0.80f, 0.80f, 0.85f, 1), false},  // walkers: idle
        {Vec4(1.00f, 0.95f, 0.50f, 1), false},  //   waiting
        {Vec4(1.00f, 0.60f, 0.15f, 1), false},  //   moving
        {Vec4(0.45f, 0.85f, 1.00f, 1), false},  //   arrived
        {Vec4(1.00f, 0.40f, 0.35f, 1), false},  //   blocked
        {Vec4(0.95f, 0.45f, 0.90f, 1), false},  //   failed
    };
    for (u32 i = 0; i < kMaterialCount; ++i)
    {
        char name[32];
        FormatTo(name, sizeof(name), "nav material %u", i);
        GBufferOptions go;
        go.vertex_color = kPaint[i].vertex_color;
        const MaterialId id = CreateGBufferMaterial(materials, templates, go, name);
        if (!id.IsValid())
        {
            rhi::RhiLogV(LogVerbosity::Error, "navigation_demo: creating a material failed");
            Destroy();
            return false;
        }
        materials->SetVec4(id, "base_color", kPaint[i].color);
        materials->SetFloat(id, "roughness", i == kOutlineMaterial ? 1.0f : 0.8f);
        materials->SetFloat(id, "metallic", 0.0f);
        ids_[i] = id;
        materials_[i] = id.index;
    }

    RenderSceneDesc desc;
    desc.max_objects = options.max_agents + 16;
    desc.max_lights = 8;
    scene_ = MakeUnique<RenderScene>(desc);
    RenderObjectDesc level;
    level.mesh = level_.Get();
    level.material = materials_[kLevelMaterial];
    level_object_ = scene_->AddObject(level);
    if (!BuildOutline(world))
    {
        Destroy();
        return false;
    }
    Light sun;
    sun.type = LightType::Directional;
    sun.direction = Vec3(0.35f, 0.85f, 0.4f);
    sun.color = Vec3(1.0f, 0.96f, 0.88f);
    sun.intensity = 1.2f;
    scene_->AddLight(sun);
    Light ambient;
    ambient.type = LightType::Ambient;
    ambient.color = Vec3(0.55f, 0.6f, 0.7f);
    ambient.intensity = 0.35f;
    scene_->AddLight(ambient);
    Update(world);
    return true;
}

void NavScene::SetOutline(bool on)
{
    outline_on_ = on;
    if (scene_ != nullptr && outline_object_.IsValid())
    {
        scene_->SetFlags(outline_object_, on ? 0u : ObjectFlags::kHidden);
    }
}

void NavScene::Update(nav_demo::DemoWorld* world)
{
    if (scene_ == nullptr || device_ == nullptr)
    {
        return;  // not made, or a reset left no device: nothing to draw with until it is rebound
    }
    const u32 revision = world->Mesh().Revision();
    if (revision != revision_ && revision == seen_revision_)
    {
        // The tile cache changed the mesh (the door shut, the crate moved) and has stopped for a frame: draw the new
        // outline. While it rebuilds tile after tile the old one stays, so the GPU is idled once, not every frame.
        device_->WaitIdle();
        if (BuildOutline(world))
        {
            if (outline_object_.IsValid())
            {
                scene_->RemoveObject(outline_object_);
                outline_object_ = ObjectId();
            }
        }
        else
        {
            revision_ = revision;  // not retried every frame; the old outline stays
        }
    }
    seen_revision_ = revision;
    if (!outline_object_.IsValid() && outline_ != nullptr)
    {
        RenderObjectDesc o;
        o.mesh = outline_.Get();
        o.material = materials_[kOutlineMaterial];
        o.flags = outline_on_ ? 0u : ObjectFlags::kHidden;
        outline_object_ = scene_->AddObject(o);
    }
    // The crate and the door.
    const Vec3 crate = world->CratePlace();
    const Mat4 crate_at = PlaceAndScale(Vec3(crate.x, 1.0f + 0.5f, crate.z), Vec3(1.2f, 1.0f, 1.2f));
    if (!crate_object_.IsValid())
    {
        RenderObjectDesc o;
        o.mesh = box_.Get();
        o.material = materials_[kCrateMaterial];
        o.transform = crate_at;
        crate_object_ = scene_->AddObject(o);
    }
    else
    {
        scene_->SetTransform(crate_object_, crate_at);
    }
    if (world->DoorShut() && !door_object_.IsValid())
    {
        const Vec3 d = nav_demo::DemoWorld::DoorPlace();
        RenderObjectDesc o;
        o.mesh = box_.Get();
        o.material = materials_[kDoorMaterial];
        o.transform = PlaceAndScale(Vec3(d.x, 1.0f + 1.0f, d.z), Vec3(0.8f, 2.0f, 4.0f));
        door_object_ = scene_->AddObject(o);
    }
    else if (!world->DoorShut() && door_object_.IsValid())
    {
        scene_->RemoveObject(door_object_);
        door_object_ = ObjectId();
    }
    // The agents: a blob each, recoloured when its state changes.
    world->Agents(&scratch_);
    while (agents_.Size() > scratch_.Size())
    {
        scene_->RemoveObject(agents_[agents_.Size() - 1]);
        agents_.Pop();
        agent_look_.Pop();
    }
    for (u32 i = 0; i < scratch_.Size(); ++i)
    {
        const nav_demo::DemoAgent& a = scratch_[i];
        const u32 look = LookOf(a);
        const f32 s = a.walker ? 0.9f : 0.7f;
        const Mat4 at = PlaceAndScale(
            Vec3(a.view.position.x, a.view.position.y + 0.5f * kBlobHeight, a.view.position.z),
            Vec3(s, kBlobHeight, s));
        if (i < agents_.Size() && agent_look_[i] == look)
        {
            scene_->SetTransform(agents_[i], at);
            continue;
        }
        if (i < agents_.Size())
        {
            scene_->RemoveObject(agents_[i]);
        }
        RenderObjectDesc o;
        o.mesh = blob_.Get();
        o.material = materials_[look];
        o.transform = at;
        const ObjectId id = scene_->AddObject(o);
        if (i < agents_.Size())
        {
            agents_[i] = id;
            agent_look_[i] = static_cast<u8>(look);
        }
        else
        {
            agents_.Push(id);
            agent_look_.Push(static_cast<u8>(look));
        }
    }
}

Camera NavScene::Camera(f32 angle, f32 distance, f32 aspect) const
{
    renderer::Camera cam;
    cam.fov_y = 0.8f;
    cam.aspect = aspect;
    cam.near_plane = 0.5f;
    cam.far_plane = 400.0f;
    const Vec3 centre(40.0f, 1.0f, 40.0f);
    cam.SetLookAt(
        Vec3(centre.x + distance * 0.55f * Sin(angle), distance * 0.8f, centre.z + distance * 0.55f * Cos(angle)),
        centre, Vec3(0.0f, 1.0f, 0.0f));
    return cam;
}

}  // namespace nav_demo_view
