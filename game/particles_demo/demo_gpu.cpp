#include "demo_gpu.h"

#include "containers/shared_bytes.h"
#include "lang/scalar.h"
#include "rhi/rhi.h"

namespace particles_demo
{

using namespace vse;
using namespace vse::renderer;

namespace
{

constexpr u32 kSpriteTexels = 64;

Mat4 PdScaled(const Vec3& at, const Vec3& scale)
{
    return Mat4::FromBasis(Vec3(scale.x, 0.0f, 0.0f), Vec3(0.0f, scale.y, 0.0f), Vec3(0.0f, 0.0f, scale.z), at);
}

// A soft round dot: white, its alpha falling to nothing at the edge.
GpuTexturePtr PdSprite(rhi::Device* device, DeviceResources* resources)
{
    Vector<byte> bytes;
    bytes.Resize(static_cast<usize>(kSpriteTexels) * kSpriteTexels * 4);
    usize at = 0;
    for (u32 y = 0; y < kSpriteTexels; ++y)
    {
        for (u32 x = 0; x < kSpriteTexels; ++x)
        {
            const f32 u = (static_cast<f32>(x) + 0.5f) / static_cast<f32>(kSpriteTexels) * 2.0f - 1.0f;
            const f32 v = (static_cast<f32>(y) + 0.5f) / static_cast<f32>(kSpriteTexels) * 2.0f - 1.0f;
            const f32 r = Sqrt(u * u + v * v);
            const f32 a = r < 1.0f ? (1.0f - r) * (1.0f - r) * (1.0f + 2.0f * r) : 0.0f;
            bytes[at++] = static_cast<byte>(255);
            bytes[at++] = static_cast<byte>(255);
            bytes[at++] = static_cast<byte>(255);
            bytes[at++] = static_cast<byte>(static_cast<u8>(a * 255.0f + 0.5f));
        }
    }
    rhi::TextureDesc desc;
    desc.width = kSpriteTexels;
    desc.height = kSpriteTexels;
    desc.format = rhi::Format::RGBA8_UNorm;
    desc.usage = rhi::TextureUsage::Sampled;
    TextureLevelSpan span;
    span.bytes = bytes.Size();
    span.row_pitch = kSpriteTexels * 4;
    GpuTexturePtr texture = MakeShared<GpuTexture>();
    SharedBytesPtr region = MakeShared<OwnedBytes>(Move(bytes));
    if (!texture->CreateFromSharedLevels(device, desc, region, Span<const TextureLevelSpan>(&span, 1), resources,
                                         "particle sprite"))
    {
        return GpuTexturePtr();
    }
    return texture;
}

}  // namespace

void SubmitSteps(rhi::Device* device, particles_render::GpuWorldBackend* backend)
{
    if (backend == nullptr || backend->PendingSteps() == 0)
    {
        return;
    }
    rhi::CommandList* list = device->CreateCommandList();
    if (list != nullptr)
    {
        list->Begin();
        backend->Record(list);
        list->End();
        rhi::CommandList* lists[] = {list};
        device->Submit(lists, 1);
    }
}

Camera DemoCamera(f32 aspect)
{
    Camera camera = MakeLookAtCamera(Vec3(1.0f, 4.0f, 13.0f), Vec3(1.0f, 1.4f, 0.0f), Vec3(0.0f, 1.0f, 0.0f));
    camera.aspect = aspect;
    camera.near_plane = 0.1f;
    camera.far_plane = 200.0f;
    return camera;
}

bool DemoGpu::Fail(const char* what)
{
    error_ = what;
    return false;
}

void DemoGpu::Destroy()
{
    if (device_ != nullptr)
    {
        device_->WaitIdle();
    }
    draws_.Clear();
    scene_ = nullptr;
    sprite_ = nullptr;
    ground_.Destroy();
    sphere_.Destroy();
    device_ = nullptr;
}

bool DemoGpu::Create(rhi::Device* device, DeviceResources* resources, SceneFrame* frame, DemoWorld* world,
                     particles_render::GpuWorldBackend* backend)
{
    device_ = device;
    world_ = world;
    backend_ = backend;

    MeshData ground, sphere;
    if (MakePlaneMesh(60.0f, 60.0f, 8, 8, &ground) != nullptr || MakeSphereMesh(1.0f, 32, 16, &sphere) != nullptr ||
        !ground_.Create(device, ground, "ground") || !ground_.MakeRecreatable(resources, ground, "ground") ||
        !sphere_.Create(device, sphere, "sphere") || !sphere_.MakeRecreatable(resources, sphere, "sphere"))
    {
        return Fail("the meshes could not be made");
    }
    device->BeginFrame();
    rhi::CommandList* list = device->CreateCommandList();
    if (list == nullptr)
    {
        device->EndFrame();
        return Fail("no command list");
    }
    list->Begin();
    ground_.RecordPrepare(list);
    sphere_.RecordPrepare(list);
    list->End();
    rhi::CommandList* lists[] = {list};
    const bool submitted = device->Submit(lists, 1) != 0;
    device->EndFrame();
    device->WaitIdle();
    if (!submitted)
    {
        return Fail("the meshes could not be prepared");
    }
    ground_.MarkReady();
    sphere_.MarkReady();

    const MaterialId dirt = CreateGBufferMaterial(frame->Materials(), frame->Templates(), GBufferOptions{}, "ground");
    const MaterialId red = CreateGBufferMaterial(frame->Materials(), frame->Templates(), GBufferOptions{}, "ball");
    if (!dirt.IsValid() || !red.IsValid() ||
        !frame->Materials()->SetVec4(dirt, "base_color", Vec4(0.16f, 0.14f, 0.11f, 1.0f)) ||
        !frame->Materials()->SetVec4(red, "base_color", Vec4(0.7f, 0.15f, 0.1f, 1.0f)))
    {
        return Fail("the materials could not be made");
    }

    scene_ = MakeUnique<RenderScene>(RenderSceneDesc{});
    RenderObjectDesc object;
    object.mesh = &ground_;
    object.material = dirt.index;
    scene_->AddObject(object);
    object.mesh = &sphere_;
    const ObjectId mound = scene_->AddObject(object);
    scene_->SetTransform(mound, PdScaled(MoundCentre(), Vec3(kMoundRadius, kMoundHeight, kMoundRadius)));
    if (world->Impact())
    {
        object.material = red.index;
        ball_ = scene_->AddObject(object);
    }

    Light moon;
    moon.type = LightType::Directional;
    moon.direction = Vec3(-0.3f, 0.8f, 0.4f);
    moon.color = Vec3(0.5f, 0.6f, 0.9f);
    moon.intensity = 0.35f;
    scene_->AddLight(moon);
    Light ambient;
    ambient.type = LightType::Ambient;
    ambient.color = Vec3(0.2f, 0.25f, 0.45f);
    ambient.intensity = 0.25f;
    scene_->AddLight(ambient);
    Light fire;
    fire.type = LightType::Point;
    fire.position = Vec3(0.0f, 0.8f, 0.0f);
    fire.color = Vec3(1.0f, 0.55f, 0.2f);
    fire.intensity = 12.0f;
    fire.radius = 9.0f;
    scene_->AddLight(fire);
    sprite_ = PdSprite(device, resources);
    if (!sprite_)
    {
        return Fail("the sprite could not be made");
    }
    if (pass_.Init(resources, device) != particles::Status::Ok)
    {
        return Fail("this device draws no particles");
    }
    SceneFrameCompose compose;
    compose.after_lighting = &DemoGpu::Draw;
    compose.user = this;
    frame->SetCompose(compose);
    frame->SetEnvironment(1.0f, Vec3(0.004f, 0.006f, 0.018f));
    Sync();
    return true;
}

void DemoGpu::Sync()
{
    if (ball_.IsValid())
    {
        scene_->SetTransform(ball_, PdScaled(world_->Ball(), Vec3(kBallRadius, kBallRadius, kBallRadius)));
    }
}

void DemoGpu::Assets(void* user, const particles::EmitterEntry&, GpuTexturePtr* texture, GpuMeshPtr*)
{
    *texture = static_cast<DemoGpu*>(user)->sprite_;
}

void DemoGpu::Draw(const FrameContext& context, void* user, const GBufferTargets& targets, GraphResource accum)
{
    DemoGpu* self = static_cast<DemoGpu*>(user);
    SubmitSteps(self->device_, self->backend_);  // inside the frame: the rings are ready when the pass reads them
    self->draws_.Clear();
    particles_render::CollectParticleDraws(self->world_->Particles(), self->backend_, self->world_->System().Visible(),
                                           &DemoGpu::Assets, self, &self->draws_);
    if (self->draws_.Empty())
    {
        return;
    }
    particles_render::ParticleView view = particles_render::MakeParticleView(*context.camera);
    view.lighting = particles_render::MakeParticleLighting(*context.scene, context.camera->position);
    self->pass_.Prepare(view, self->draws_.Data(), static_cast<u32>(self->draws_.Size()), context.frame_index);
    self->pass_.AddToGraph(context.graph, targets, accum);
}

}  // namespace particles_demo
