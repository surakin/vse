// Motion vectors on a real device: the fifth G-buffer target read back after a still frame, a moved object, a camera
// pan, a recycled object slot and a moved instanced set, and the background fill.
#include <catch2/catch_test_macros.hpp>

#include "gbuffer_rig.h"
#include "renderer/instance_set.h"
#include "renderer/motion_background_pass.h"

using namespace vse;
using namespace vse::renderer;
using namespace gbuffer_rig;

namespace
{

struct MotionImage
{
    Vector<u16> texels;  // RG16_Float
    f32 X(u32 x, u32 y) const { return HalfToFloat(texels[(y * kW + x) * 2]); }
    f32 Y(u32 x, u32 y) const { return HalfToFloat(texels[(y * kW + x) * 2 + 1]); }
};

struct MotionCopy
{
    GraphResource motion;
    GraphResource buffer;
    static void Record(const PassExecuteContext& ctx, void* user)
    {
        const MotionCopy* job = static_cast<const MotionCopy*>(user);
        ctx.list->CopyTextureToBuffer(ctx.graph->ResolvedTexture(job->motion), ctx.graph->ImportedBuffer(job->buffer),
                                      rhi::BufferTextureCopy{});
    }
};

// One frame through `pass` with motion, the previous camera being `previous`; `background` fills the empty pixels.
MotionImage Frame(Rig* rig, GBufferPass* pass, const RenderScene& scene, const Camera& camera, const Camera& previous,
                  MotionBackgroundPass* background = nullptr)
{
    rhi::Device* device = rig->device;
    const u64 f = rig->frame_index++;
    device->BeginFrame();
    rig->sys->BeginFrame(f);
    rig->sys->FlushMaterials();
    rig->frame->BeginFrame(f);
    FrameData data = MakeFrameData(camera, kW, kH, 0, 0, f);
    data.previous_view_projection = previous.ViewProjection();
    rig->frame->WriteFrameData(data);
    pass->SetMotion(true, Vec3(0, 0, 0));
    REQUIRE(pass->Prepare(scene, Frustum::FromViewProjection(camera.ViewProjection())));
    rig->frame->Flush();

    rhi::BufferDesc bd;
    bd.size = kW * kH * 4;
    bd.location = rhi::MemoryLocation::GpuOnly;
    bd.usage = rhi::BufferUsage::CopyDst | rhi::BufferUsage::CopySrc;
    const rhi::BufferHandle buffer = device->CreateBuffer(bd);
    ArenaAllocator arena(1 << 20);
    {
        RenderGraph graph(&arena, RenderGraphDesc{});
        rig->pool->BeginFrame(f);
        const GBufferTargets targets = pass->AddToGraph(&graph, kW, kH);
        REQUIRE(targets.motion.IsValid());
        if (background != nullptr)
        {
            background->AddToGraph(&graph, targets.depth, targets.motion, kW, kH,
                                   previous.ViewProjection() * camera.InverseViewProjection());
        }
        MotionCopy job;
        job.motion = targets.motion;
        job.buffer = graph.ImportBuffer("host", buffer, rhi::ResourceState::Undefined, rhi::ResourceState::CopySrc,
                                        false);
        graph.AddPass("readback", &MotionCopy::Record, &job, PassFlags::SideEffects)
            .Read(targets.motion, GraphUsage::CopySrc)
            .Write(job.buffer, GraphUsage::CopyDst);
        REQUIRE(graph.Compile());
        rhi::CommandList* list = device->CreateCommandList();
        list->Begin();
        REQUIRE(graph.Execute(rig->pool, list));
        list->End();
        rhi::CommandList* lists[] = {list};
        REQUIRE(device->Submit(lists, 1) != 0);
    }
    device->EndFrame();
    device->WaitIdle();
    MotionImage image;
    image.texels.Resize(kW * kH * 2);
    REQUIRE(device->ReadbackBuffer(buffer, 0, image.texels.Data(), bd.size));
    device->DestroyBuffer(buffer);
    return image;
}

}  // namespace

TEST_CASE("Motion vectors give an object's and the camera's movement in the target's UV", "[rhi][gpu][antialiasing]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        if (backend != rhi::Backend::Vulkan)
        {
            continue;  // the motion shaders have no DXIL or Metal build yet
        }
        gpu_test::BackendValidation validation(backend);
        rhi::DevicePtr device = MakeDevice(backend);
        {
            Rig rig;
            REQUIRE(rig.Create(device.Get()));
            MeshData data;
            REQUIRE(MakeCubeMesh(1.0f, &data) == nullptr);
            GpuMesh cube;
            REQUIRE(cube.Create(device.Get(), data, "cube"));
            rig.Prepare(&cube);
            const MaterialId material = CreateGBufferMaterial(rig.sys, rig.templates, GBufferOptions{}, "cube");
            REQUIRE(material.IsValid());

            const Camera camera = TopDownCamera();
            // One pixel to the right at the cube's top face, 9.5 m below the camera.
            const f32 step = 2.0f * 9.5f * Tan(camera.fov_y * 0.5f) / static_cast<f32>(kW);
            const f32 pixel = 1.0f / static_cast<f32>(kW);
            const f32 allowed = pixel / 10.0f;

            RenderScene scene(RenderSceneDesc{});
            RenderObjectDesc od;
            od.mesh = &cube;
            od.material = material.index;
            od.transform = ModelMatrix(Vec3(0, 0, 0), 1.0f, 0.0f);
            const ObjectId id = scene.AddObject(od);
            GBufferPass pass(device.Get(), rig.sys, rig.frame);
            pass.SetExtraTargetUsage(rhi::TextureUsage::CopySrc);

            const MotionImage first = Frame(&rig, &pass, scene, camera, camera);
            CHECK(Abs(first.X(kW / 2, kH / 2)) < allowed);
            const MotionImage still = Frame(&rig, &pass, scene, camera, camera);
            CHECK(Abs(still.X(kW / 2, kH / 2)) < allowed);
            CHECK(Abs(still.Y(kW / 2, kH / 2)) < allowed);

            scene.SetTransform(id, ModelMatrix(Vec3(step, 0, 0), 1.0f, 0.0f));
            const MotionImage moved = Frame(&rig, &pass, scene, camera, camera);
            CHECK(Abs(moved.X(kW / 2, kH / 2) - pixel) < allowed);
            CHECK(Abs(moved.Y(kW / 2, kH / 2)) < allowed);

            // The camera pans with a moving object: the object stays where it was on screen.
            Camera panned = camera;
            panned.position.x += step;
            scene.SetTransform(id, ModelMatrix(Vec3(2.0f * step, 0, 0), 1.0f, 0.0f));
            const MotionImage followed = Frame(&rig, &pass, scene, panned, camera);
            CHECK(Abs(followed.X(kW / 2, kH / 2)) < allowed);

            // A teleport and a recycled slot have no motion of their own.
            scene.SetTransform(id, ModelMatrix(Vec3(0, 0, 0), 1.0f, 0.0f));
            scene.ResetMotion(id);
            const MotionImage reset = Frame(&rig, &pass, scene, camera, camera);
            CHECK(Abs(reset.X(kW / 2, kH / 2)) < allowed);
            scene.RemoveObject(id);
            od.transform = ModelMatrix(Vec3(step, 0, 0), 1.0f, 0.0f);
            scene.AddObject(od);
            const MotionImage recycled = Frame(&rig, &pass, scene, camera, camera);
            CHECK(Abs(recycled.X(kW / 2, kH / 2)) < allowed);

            // A panned camera moves static geometry and, the
            // background pass writes the far plane's motion where nothing was drawn.
            MotionBackgroundPass background(device.Get());
            REQUIRE(background.Valid());
            const MotionImage pan = Frame(&rig, &pass, scene, panned, camera, &background);
            CHECK(Abs(pan.X(kW / 2, kH / 2) + pixel) < allowed);
            CHECK(pan.X(2, 2) < 0.0f);
        }
        {
            // An instanced set moves with its own placement.
            Rig rig;
            REQUIRE(rig.Create(device.Get()));
            MeshData data;
            REQUIRE(MakeCubeMesh(1.0f, &data) == nullptr);
            GpuMesh cube;
            REQUIRE(cube.Create(device.Get(), data, "cube"));
            rig.Prepare(&cube);
            GBufferOptions options;
            options.instanced = true;
            const MaterialId material = CreateGBufferMaterial(rig.sys, rig.templates, options, "instances");
            REQUIRE(material.IsValid());
            InstanceSetPtr set = InstanceSet::Create(InstanceSetDesc{});
            InstanceTransform transform;
            InstanceId instance;
            REQUIRE(set->Add(transform, nullptr, &instance) == InstanceStatus::Ok);

            const Camera camera = TopDownCamera();
            const f32 step = 2.0f * 9.5f * Tan(camera.fov_y * 0.5f) / static_cast<f32>(kW);
            const f32 pixel = 1.0f / static_cast<f32>(kW);
            RenderScene scene(RenderSceneDesc{});
            InstancedObject object;
            object.set = set;
            object.mesh = &cube;
            object.material = material.index;
            const InstancedId id = scene.AddInstanced(object);
            GBufferPass pass(device.Get(), rig.sys, rig.frame);
            pass.SetExtraTargetUsage(rhi::TextureUsage::CopySrc);
            Frame(&rig, &pass, scene, camera, camera);
            object.position = Vec3(step, 0, 0);
            scene.SetInstanced(id, object);
            const MotionImage moved = Frame(&rig, &pass, scene, camera, camera);
            CHECK(Abs(moved.X(kW / 2, kH / 2) - pixel) < pixel / 10.0f);
            const MotionImage still = Frame(&rig, &pass, scene, camera, camera);
            CHECK(Abs(still.X(kW / 2, kH / 2)) < pixel / 10.0f);
        }
    }
}
