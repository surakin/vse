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
                  MotionHistory* history, MotionBackgroundPass* background = nullptr)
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
    pass->SetMotion(history, Vec3(0, 0, 0));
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
        if (backend == rhi::Backend::Metal)
        {
            continue;  // the Metal libraries are not minted yet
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
            MotionHistory history;
            GBufferPass pass(device.Get(), rig.sys, rig.frame);
            pass.SetExtraTargetUsage(rhi::TextureUsage::CopySrc);

            const MotionImage first = Frame(&rig, &pass, scene, camera, camera, &history);
            CHECK(Abs(first.X(kW / 2, kH / 2)) < allowed);
            const MotionImage still = Frame(&rig, &pass, scene, camera, camera, &history);
            CHECK(Abs(still.X(kW / 2, kH / 2)) < allowed);
            CHECK(Abs(still.Y(kW / 2, kH / 2)) < allowed);

            scene.SetTransform(id, ModelMatrix(Vec3(step, 0, 0), 1.0f, 0.0f));
            const MotionImage moved = Frame(&rig, &pass, scene, camera, camera, &history);
            CHECK(Abs(moved.X(kW / 2, kH / 2) - pixel) < allowed);
            CHECK(Abs(moved.Y(kW / 2, kH / 2)) < allowed);

            // The camera pans with a moving object: the object stays where it was on screen.
            Camera panned = camera;
            panned.position.x += step;
            scene.SetTransform(id, ModelMatrix(Vec3(2.0f * step, 0, 0), 1.0f, 0.0f));
            const MotionImage followed = Frame(&rig, &pass, scene, panned, camera, &history);
            CHECK(Abs(followed.X(kW / 2, kH / 2)) < allowed);

            // A teleport and a recycled slot have no motion of their own.
            scene.SetTransform(id, ModelMatrix(Vec3(0, 0, 0), 1.0f, 0.0f));
            scene.ResetMotion(id);
            const MotionImage reset = Frame(&rig, &pass, scene, camera, camera, &history);
            CHECK(Abs(reset.X(kW / 2, kH / 2)) < allowed);
            scene.RemoveObject(id);
            od.transform = ModelMatrix(Vec3(step, 0, 0), 1.0f, 0.0f);
            scene.AddObject(od);
            const MotionImage recycled = Frame(&rig, &pass, scene, camera, camera, &history);
            CHECK(Abs(recycled.X(kW / 2, kH / 2)) < allowed);

            // A panned camera moves static geometry and, the
            // background pass writes the far plane's motion where nothing was drawn.
            MotionBackgroundPass background(device.Get());
            REQUIRE(background.Valid());
            const MotionImage pan = Frame(&rig, &pass, scene, panned, camera, &history, &background);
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
            MotionHistory history;
            GBufferPass pass(device.Get(), rig.sys, rig.frame);
            pass.SetExtraTargetUsage(rhi::TextureUsage::CopySrc);
            Frame(&rig, &pass, scene, camera, camera, &history);
            object.position = Vec3(step, 0, 0);
            scene.SetInstanced(id, object);
            const MotionImage moved = Frame(&rig, &pass, scene, camera, camera, &history);
            CHECK(Abs(moved.X(kW / 2, kH / 2) - pixel) < pixel / 10.0f);
            const MotionImage still = Frame(&rig, &pass, scene, camera, camera, &history);
            CHECK(Abs(still.X(kW / 2, kH / 2)) < pixel / 10.0f);
        }
    }
}

TEST_CASE("A bone turned between frames moves its tip, and an unchanged pose moves nothing",
          "[rhi][gpu][antialiasing][animation]")
{
    FOR_EACH_GPU_BACKEND(backend)
    {
        if (backend == rhi::Backend::Metal)
        {
            continue;  // the Metal libraries are not minted yet
        }
        gpu_test::BackendValidation validation(backend);
        rhi::DevicePtr device = MakeDevice(backend);
        {
            // A bar along x from -2 to 2 whose half at x > 0 follows the second joint.
            MeshData data;
            REQUIRE(MakePlaneMesh(4.0f, 0.5f, 8, 1, &data) == nullptr);
            Vector<u8> skin;
            skin.Resize(static_cast<usize>(data.VertexCount()) * kSkinVertexBytes);
            for (u32 i = 0; i < data.VertexCount(); ++i)
            {
                u8* e = skin.Data() + static_cast<usize>(i) * kSkinVertexBytes;
                MemSet(e, 0, kSkinVertexBytes);
                e[0] = data.PositionAt(i)[0] > 0.0f ? 1 : 0;
                e[4] = 255;
            }
            REQUIRE(data.SetSkin(skin.Data(), 2) == nullptr);
            for (const u32 palette_matrices : {64u, 2u})
            {
                Rig rig;
                REQUIRE(rig.Create(device.Get()));
                rig.frame_owner = MakeUnique<FrameResources>(device.Get(), 64, 64, palette_matrices);
                rig.frame = rig.frame_owner.Get();
                GpuMesh bar;
                REQUIRE(bar.Create(device.Get(), data, "bar"));
                rig.Prepare(&bar);
                GBufferOptions options;
                options.skinned = true;
                const MaterialId material = CreateGBufferMaterial(rig.sys, rig.templates, options, "bar");
                REQUIRE(material.IsValid());
                f32 palette[24] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
                RenderScene scene(RenderSceneDesc{});
                RenderObjectDesc od;
                od.mesh = &bar;
                od.material = material.index;
                od.joint_matrices = palette;
                od.joint_count = 2;
                scene.AddObject(od);
                const Camera camera = TopDownCamera();
                MotionHistory history;
                GBufferPass pass(device.Get(), rig.sys, rig.frame);
                pass.SetExtraTargetUsage(rhi::TextureUsage::CopySrc);
                const Pixel tip = Project(camera, Vec3(1.8f, 0.0f, 0.0f));
                Frame(&rig, &pass, scene, camera, camera, &history);
                const MotionImage still = Frame(&rig, &pass, scene, camera, camera, &history);
                CHECK(Abs(still.X(tip.x, tip.y)) < 0.1f / kW);
                CHECK(Abs(still.Y(tip.x, tip.y)) < 0.1f / kH);

                // The second joint turns a little about y: its tip moves toward -z, up on the screen.
                const f32 angle = 0.05f;
                palette[12] = Cos(angle);
                palette[14] = Sin(angle);
                palette[20] = -Sin(angle);
                palette[22] = Cos(angle);
                const MotionImage turned = Frame(&rig, &pass, scene, camera, camera, &history);
                // Where the pixel's point was a frame ago: turned back, then projected.
                const Vec3 now(1.8f * Cos(angle), 0.0f, -1.8f * Sin(angle));
                const Pixel at = Project(camera, now);
                const Vec4 a = camera.ViewProjection() * Vec4(now.x, now.y, now.z, 1.0f);
                const Vec4 b = camera.ViewProjection() * Vec4(1.8f, 0.0f, 0.0f, 1.0f);
                const f32 expected = (a.y / a.w - b.y / b.w) * 0.5f;
                if (palette_matrices == 2)  // no room for the previous palette: the transform's motion only
                {
                    CHECK(Abs(turned.Y(at.x, at.y)) < 0.1f / kH);
                }
                else
                {
                    CHECK(Abs(turned.Y(at.x, at.y) - expected) < 0.1f / kH);
                }
            }
        }
    }
}
