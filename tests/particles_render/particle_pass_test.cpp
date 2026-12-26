// The particle pass on a real device: pictures compared with a CPU model of the billboards, the order of blended
// particles, the depth test, both simulators feeding the same draw, and a reset.
#include "cstr/cstr.h"
#include "lang/scalar.h"
#include "os/os.h"

#include <catch2/catch_test_macros.hpp>

#include "gbuffer_rig.h"
#include "backend_fixture.h"
#include "particles/particle_cpu.h"
#include "particles_render/gpu_particle_buffer.h"
#include "particles_render/gpu_particle_simulator.h"
#include "particles_render/gpu_particle_sort.h"
#include "particles_render/particle_pass.h"
#include "renderer/lighting.h"
#include "renderer/render_scene.h"
#include "renderer/scene_frame.h"
#include "rhi/null/null_device.h"

using namespace vse;
using namespace vse::particles_render;
using namespace gbuffer_rig;

namespace
{

struct PassDevice
{
    gpu_test::BackendValidation validation;
    rhi::DevicePtr device;
    explicit PassDevice(rhi::Backend backend) : validation(backend) { device = gpu_test::CreateTestDevice(backend); }
    ~PassDevice()
    {
        if (device != nullptr)
        {
            device->WaitIdle();
        }
    }
};

struct PassFrame
{
    Vector<u16> accum;  // RGBA16_Float
    bool added = false;
    ParticleFrameStats stats;
    f32 At(u32 x, u32 y, u32 c) const { return HalfToFloat(accum[(y * kW + x) * 4 + c]); }
};

struct CopyAccum
{
    GraphResource accum;
    GraphResource buffer;
};

void CopyAccumPass(const PassExecuteContext& ctx, void* user)
{
    const CopyAccum* job = static_cast<const CopyAccum*>(user);
    ctx.list->CopyTextureToBuffer(ctx.graph->ResolvedTexture(job->accum), ctx.graph->ImportedBuffer(job->buffer),
                                  rhi::BufferTextureCopy{});
}

Camera FrontCamera(const Vec3& eye, const Vec3& target)
{
    Camera cam = MakeLookAtCamera(eye, target, Vec3(0, 1, 0));
    cam.aspect = 1.0f;
    cam.near_plane = 0.1f;
    cam.far_plane = 100.0f;
    return cam;
}

// Renders the scene (G-buffer and lighting, black background) and the particles over it; reads the accumulation back.
PassFrame RenderParticlesView(Rig& rig, const RenderScene& scene, const Camera& camera, const ParticleView& view,
                              ParticlePass& pass, const ParticleDraw* draws, u32 count, bool* dump_has_pass = nullptr)
{
    PassFrame out;
    GBufferPass gbuffer(rig.device, rig.sys, rig.frame);
    LightingPass lighting(rig.device, rig.sys, rig.frame);
    REQUIRE(lighting.Valid());
    const u64 f = rig.frame_index++;
    rig.device->BeginFrame();
    rig.sys->BeginFrame(f);
    rig.sys->FlushMaterials();
    rig.frame->BeginFrame(f);
    const FrameData frame_data = MakeFrameData(camera, kW, kH, 0, 0, f);
    rig.frame->WriteFrameData(frame_data);
    REQUIRE(gbuffer.Prepare(scene, Frustum::FromViewProjection(camera.ViewProjection())));
    lighting.Prepare(scene, frame_data);
    rig.frame->Flush();
    pass.Prepare(view, draws, count, f);
    out.stats = pass.Stats();

    rhi::BufferDesc bd;
    bd.size = kW * kH * 8;
    bd.location = rhi::MemoryLocation::GpuOnly;
    bd.usage = rhi::BufferUsage::CopyDst | rhi::BufferUsage::CopySrc;
    const rhi::BufferHandle accum_buf = rig.device->CreateBuffer(bd);
    REQUIRE(accum_buf.IsValid());
    ArenaAllocator arena(1 << 20);
    {
        RenderGraph graph(&arena, RenderGraphDesc{});
        rig.pool->BeginFrame(f);
        const GBufferTargets targets = gbuffer.AddToGraph(&graph, kW, kH);
        const GraphResource accum = lighting.AddToGraph(&graph, targets, kW, kH);
        out.added = pass.AddToGraph(&graph, targets, accum);
        CopyAccum job;
        job.accum = accum;
        job.buffer = graph.ImportBuffer("accum host", accum_buf, rhi::ResourceState::Undefined,
                                        rhi::ResourceState::CopySrc, false);
        graph.AddPass("readback accum", &CopyAccumPass, &job, PassFlags::SideEffects)
            .Read(accum, GraphUsage::CopySrc)
            .Write(job.buffer, GraphUsage::CopyDst);
        REQUIRE(graph.Compile());
        if (dump_has_pass != nullptr)
        {
            char text[8192];
            graph.Dump(text, sizeof(text));
            *dump_has_pass = CStrFind(text, "particles") != nullptr;
        }
        rhi::CommandList* list = rig.device->CreateCommandList();
        list->Begin();
        if (!graph.Execute(rig.pool, list))
        {
            FAIL(graph.ExecuteError());
        }
        list->End();
        rhi::CommandList* lists[] = {list};
        REQUIRE(rig.device->Submit(lists, 1) != 0);
    }
    rig.device->EndFrame();
    rig.device->WaitIdle();
    out.accum.Resize(kW * kH * 4);
    REQUIRE(rig.device->ReadbackBuffer(accum_buf, 0, out.accum.Data(), kW * kH * 8));
    rig.device->DestroyBuffer(accum_buf);
    return out;
}

PassFrame RenderParticles(Rig& rig, const RenderScene& scene, const Camera& camera, ParticlePass& pass,
                          const ParticleDraw* draws, u32 count, bool* dump_has_pass = nullptr)
{
    return RenderParticlesView(rig, scene, camera, MakeParticleView(camera), pass, draws, count, dump_has_pass);
}

// A CPU buffer holding the given particles: a square of `size` metres at `position`, a colour, and a spawn index.
struct HandParticle
{
    Vec3 position;
    f32 size;
    f32 rotation;
    particles::ParticleColour colour;
    Vec3 velocity = Vec3(0.0f, 0.0f, 0.0f);
    f32 age = 0.0f;  // of a lifetime of 10 seconds
};

particles::ParticleBuffer HandBuffer(const HandParticle* p, u32 n)
{
    particles::ParticleBuffer b;
    REQUIRE(particles::ParticleBuffer::Create(n, &b) == particles::Status::Ok);
    for (u32 i = 0; i < n; ++i)
    {
        b.position_x[i] = p[i].position.x;
        b.position_y[i] = p[i].position.y;
        b.position_z[i] = p[i].position.z;
        b.velocity_x[i] = p[i].velocity.x;
        b.velocity_y[i] = p[i].velocity.y;
        b.velocity_z[i] = p[i].velocity.z;
        b.age[i] = p[i].age;
        b.lifetime[i] = 10.0f;
        b.inv_lifetime[i] = 0.1f;
        b.size[i] = p[i].size;
        b.rotation[i] = p[i].rotation;
        b.angular_velocity[i] = 0.0f;
        b.colour_r[i] = p[i].colour.r;
        b.colour_g[i] = p[i].colour.g;
        b.colour_b[i] = p[i].colour.b;
        b.colour_a[i] = p[i].colour.a;
        b.spawn_index[i] = i;
        b.flags[i] = 0;
    }
    b.first = 0;
    b.count = n;
    return b;
}

// The same particles in a GPU ring, uploaded as the CPU feed lays them out (so the draw is the one under test).
bool FillRing(rhi::Device* device, GpuParticleBuffer& buffer, const particles::ParticleBuffer& b, SpawnRecord* record)
{
    const GpuParticleLayout& layout = buffer.Layout();
    Vector<u32> words;
    words.Resize(static_cast<usize>(layout.total_bytes / 4));
    MemSet(words.Data(), 0, words.Size() * 4);
    const u32 stride = static_cast<u32>(layout.array_bytes / 4);
    const f32* arrays[16] = {b.position_x.Data(),   b.position_y.Data(), b.position_z.Data(), b.velocity_x.Data(),
                             b.velocity_y.Data(),   b.velocity_z.Data(), b.age.Data(),        b.lifetime.Data(),
                             b.inv_lifetime.Data(), b.size.Data(),       b.rotation.Data(),   b.angular_velocity.Data(),
                             b.colour_r.Data(),     b.colour_g.Data(),   b.colour_b.Data(),   b.colour_a.Data()};
    for (u32 a = 0; a < 16; ++a)
    {
        MemCopy(words.Data() + static_cast<usize>(a) * stride, arrays[a], b.count * 4);
    }
    MemCopy(words.Data() + static_cast<usize>(16) * stride, b.spawn_index.Data(), b.count * 4);
    if (b.trail_points > 0 && layout.trail_points == b.trail_points)
    {
        MemCopy(words.Data() + static_cast<usize>(kGpuTrailTicks) * stride, b.ticks.Data(), b.count * 4);
        const f32* samples[3] = {b.trail_x.Data(), b.trail_y.Data(), b.trail_z.Data()};
        for (u32 k = 0; k < b.trail_points; ++k)
        {
            for (u32 c = 0; c < 3; ++c)
            {
                MemCopy(words.Data() + static_cast<usize>(kGpuTrailFirst + 3 * k + c) * stride,
                        samples[c] + static_cast<usize>(k) * b.capacity, b.count * 4);
            }
        }
    }
    *record = SpawnRecord();
    record->capacity = layout.capacity;
    record->window_first_index = 0;
    record->window_count = b.count;
    return device->UploadBuffer(buffer.Storage(), 0, words.Data(), words.Size() * 4).ok;
}

// The corners of a particle's quad in pixels (the model of the vertex shader's placement and the viewport transform).
struct ScreenQuad
{
    f32 x[4];
    f32 y[4];
};

ScreenQuad ModelQuad(const Camera& cam, const Vec3& pos, f32 w, f32 h, f32 rotation)
{
    const Vec3 right = cam.Right();
    const Vec3 up = cam.Up();
    const f32 cs = Cos(rotation);
    const f32 sn = Sin(rotation);
    const f32 cx[4] = {-0.5f, 0.5f, 0.5f, -0.5f};
    const f32 cy[4] = {-0.5f, -0.5f, 0.5f, 0.5f};
    ScreenQuad q;
    for (int i = 0; i < 4; ++i)
    {
        const f32 lx = cx[i] * w;
        const f32 ly = cy[i] * h;
        const f32 rx = lx * cs - ly * sn;
        const f32 ry = lx * sn + ly * cs;
        const Vec3 world = pos + right * rx + up * ry;
        const Vec4 c = cam.ViewProjection() * Vec4(world.x, world.y, world.z, 1.0f);
        q.x[i] = (c.x / c.w * 0.5f + 0.5f) * static_cast<f32>(kW);
        q.y[i] = (c.y / c.w * 0.5f + 0.5f) * static_cast<f32>(kH);
    }
    return q;
}

// Signed distance in pixels from a pixel centre to the quad: positive inside (the smallest distance to an edge line,
// whichever way the corners wind).
f32 QuadDepth(const ScreenQuad& q, f32 px, f32 py)
{
    f32 area = 0.0f;
    for (int i = 0; i < 4; ++i)
    {
        const int j = (i + 1) % 4;
        area += q.x[i] * q.y[j] - q.x[j] * q.y[i];
    }
    const f32 sign = area >= 0.0f ? 1.0f : -1.0f;
    f32 best = 1.0e9f;
    for (int i = 0; i < 4; ++i)
    {
        const int j = (i + 1) % 4;
        const f32 ex = q.x[j] - q.x[i];
        const f32 ey = q.y[j] - q.y[i];
        const f32 len = Sqrt(ex * ex + ey * ey);
        const f32 d = sign * (ex * (py - q.y[i]) - ey * (px - q.x[i])) / len;
        best = d < best ? d : best;
    }
    return best;
}

}  // namespace

TEST_CASE("Particle pass: an additive fountain matches the CPU model of the billboards", "[particles_render][gpu]")
{
    FOR_EACH_GPU_BACKEND(api)
    {
        PassDevice pd(api);
        Rig rig;
        REQUIRE(rig.Create(pd.device.Get()));
        ParticlePass pass;
        REQUIRE(pass.Init(nullptr, pd.device.Get()) == particles::Status::Ok);

        particles::EmitterDesc d;
        d.capacity = 2000;
        d.seed = 99;
        d.lifetime = {1.0f, 1.5f};
        d.spawn.rate = 40.0f;
        d.shape.kind = particles::ShapeKind::Cone;
        d.shape.angle = 0.9f;
        d.shape.radius = 0.5f;
        d.speed = {2.0f, 5.0f};
        d.size = {0.5f, 0.8f};
        d.start_rotation = {0.0f, 3.0f};
        d.colour_min = {0.8f, 0.4f, 0.1f, 0.6f};
        d.colour_max = {1.0f, 0.6f, 0.2f, 0.9f};
        d.force_count = 1;
        d.forces[0].kind = particles::ForceKind::Gravity;
        REQUIRE(d.size_over_life.Add(0.0f, 1.0f) == particles::Status::Ok);
        REQUIRE(d.size_over_life.Add(1.0f, 0.4f) == particles::Status::Ok);
        REQUIRE(d.alpha_over_life.Add(0.0f, 1.0f) == particles::Status::Ok);
        REQUIRE(d.alpha_over_life.Add(1.0f, 0.0f) == particles::Status::Ok);
        REQUIRE(d.colour_over_life.Add(0.0f, {1.0f, 1.0f, 1.0f, 1.0f}) == particles::Status::Ok);
        REQUIRE(d.colour_over_life.Add(1.0f, {0.5f, 0.7f, 1.0f, 1.0f}) == particles::Status::Ok);
        particles::StepParams sp;
        sp.gravity = Vec3(0.0f, -9.8f, 0.0f);
        sp.emitter_position = Vec3(0.0f, 0.0f, 0.0f);
        particles::CpuEmitterState cpu;
        REQUIRE(particles::CpuEmitterState::Create(d, &cpu) == particles::Status::Ok);
        for (u32 k = 0; k < 70; ++k)
        {
            particles::StepEmitter(&cpu, d, sp);
        }

        const Camera cam = FrontCamera(Vec3(0, 1.5f, 3.5f), Vec3(0, 1.0f, 0));
        RenderScene scene(RenderSceneDesc{});
        ParticleDraw draw;
        draw.desc = &d;
        draw.blend = particles::BlendMode::Additive;
        draw.cpu = &cpu.buffer;
        bool in_dump = false;
        const PassFrame frame = RenderParticles(rig, scene, cam, pass, &draw, 1, &in_dump);
        REQUIRE(frame.added);
        CHECK(in_dump);
        CHECK(frame.stats.draws == 1);
        CHECK(frame.stats.sorted_draws == 0);
        CHECK(frame.stats.bytes_uploaded > 0);

        // The model: every live particle's quad, summed (additive), compared where no quad edge is within 0.75 px.
        u32 compared = 0;
        u32 lit = 0;
        u32 mismatches = 0;
        for (u32 y = 0; y < kH; ++y)
        {
            for (u32 x = 0; x < kW; ++x)
            {
                const f32 px = static_cast<f32>(x) + 0.5f;
                const f32 py = static_cast<f32>(y) + 0.5f;
                f32 sum[3] = {0.0f, 0.0f, 0.0f};
                bool ambiguous = false;
                for (u32 i = 0; i < cpu.buffer.count && !ambiguous; ++i)
                {
                    const u32 s = cpu.buffer.Slot(i);
                    if ((cpu.buffer.flags[s] & particles::kParticleDead) != 0)
                    {
                        continue;
                    }
                    const particles::ParticleLook look = particles::EvaluateLook(d, cpu.buffer, s);
                    const ScreenQuad q = ModelQuad(
                        cam, Vec3(cpu.buffer.position_x[s], cpu.buffer.position_y[s], cpu.buffer.position_z[s]),
                        look.size, look.size_y, cpu.buffer.rotation[s]);
                    const f32 depth = QuadDepth(q, px, py);
                    if (depth > -0.75f && depth < 0.75f)
                    {
                        ambiguous = true;
                    }
                    else if (depth >= 0.75f)
                    {
                        sum[0] += look.colour.r * look.colour.a;
                        sum[1] += look.colour.g * look.colour.a;
                        sum[2] += look.colour.b * look.colour.a;
                    }
                }
                if (ambiguous)
                {
                    continue;
                }
                ++compared;
                lit += sum[0] > 0.0f ? 1u : 0u;
                for (u32 c = 0; c < 3; ++c)
                {
                    if (Abs(frame.At(x, y, c) - sum[c]) > 0.01f + 0.02f * sum[c])
                    {
                        ++mismatches;
                        break;
                    }
                }
            }
        }
        u32 gpu_lit = 0;
        for (u32 y = 0; y < kH; ++y)
        {
            for (u32 x = 0; x < kW; ++x)
            {
                gpu_lit += frame.At(x, y, 0) > 0.0f ? 1u : 0u;
            }
        }
        INFO("alive " << cpu.stats.spawned << " gpu pixels lit " << gpu_lit << " instances " << frame.stats.instances);
        CHECK(lit > 100);
        CHECK(gpu_lit > 400);
        CHECK(compared > 2000);
        CHECK(mismatches == 0);
        // Far from every quad nothing is drawn.
        CHECK(frame.At(0, 0, 0) == 0.0f);
        CHECK(frame.At(63, 63, 1) == 0.0f);
    }
}

TEST_CASE("Particle pass: alpha particles are drawn back to front, from either simulator, on both sides",
          "[particles_render][gpu]")
{
    FOR_EACH_GPU_BACKEND(api)
    {
        PassDevice pd(api);
        Rig rig;
        REQUIRE(rig.Create(pd.device.Get()));
        ParticlePass pass;
        REQUIRE(pass.Init(nullptr, pd.device.Get()) == particles::Status::Ok);
        particles::EmitterDesc d;  // curves empty: the particles are drawn as stored
        d.capacity = 16;

        // Red at z = -3, green at z = -5, both half transparent and 3 m wide, in this order of spawning.
        const HandParticle hand[2] = {{Vec3(0, 0, -3), 3.0f, 0.0f, {1.0f, 0.0f, 0.0f, 0.5f}},
                                      {Vec3(0, 0, -5), 3.0f, 0.0f, {0.0f, 1.0f, 0.0f, 0.5f}}};
        const particles::ParticleBuffer cpu = HandBuffer(hand, 2);
        GpuParticleBufferConfig config;
        config.capacity = 16;
        GpuParticleBuffer ring;
        REQUIRE(ring.Init(nullptr, pd.device.Get(), config) == particles::Status::Ok);
        GpuParticleSort sorter;
        REQUIRE(sorter.Init(nullptr, pd.device.Get(), &ring) == particles::Status::Ok);
        SpawnRecord record;
        REQUIRE(FillRing(pd.device.Get(), ring, cpu, &record));
        rhi::ResourceState ring_state = rhi::ResourceState::CopyDst;

        struct Side
        {
            Vec3 eye;
            Vec3 target;
            f32 red;
            f32 green;
        };
        // From the front the red is nearer: red over green (0.5, 0.25); from behind the green is: (0.25, 0.5).
        const Side sides[2] = {{Vec3(0, 0, 0), Vec3(0, 0, -1), 0.5f, 0.25f},
                               {Vec3(0, 0, -8), Vec3(0, 0, -7), 0.25f, 0.5f}};
        for (const Side& side : sides)
        {
            const Camera cam = FrontCamera(side.eye, side.target);
            RenderScene scene(RenderSceneDesc{});
            ParticleDraw cpu_draw;
            cpu_draw.desc = &d;
            cpu_draw.blend = particles::BlendMode::Alpha;
            cpu_draw.cpu = &cpu;
            const PassFrame from_cpu = RenderParticles(rig, scene, cam, pass, &cpu_draw, 1);
            REQUIRE(from_cpu.added);
            CHECK(from_cpu.stats.sorted_draws == 1);  // sorted on the CPU, which counts too
            ParticleDraw gpu_draw;
            gpu_draw.desc = &d;
            gpu_draw.blend = particles::BlendMode::Alpha;
            gpu_draw.gpu = &ring;
            gpu_draw.record = record;
            gpu_draw.sorter = &sorter;
            gpu_draw.ring_state = &ring_state;
            const PassFrame from_gpu = RenderParticles(rig, scene, cam, pass, &gpu_draw, 1);
            REQUIRE(from_gpu.added);
            CHECK(from_gpu.stats.sorted_draws == 1);
            CHECK(ring_state == rhi::ResourceState::ShaderRead);
            for (const PassFrame* f : {&from_cpu, &from_gpu})
            {
                INFO("eye z " << side.eye.z);
                CHECK(Abs(f->At(32, 32, 0) - side.red) < 0.01f);
                CHECK(Abs(f->At(32, 32, 1) - side.green) < 0.01f);
                CHECK(Abs(f->At(32, 32, 2)) < 0.01f);
            }
        }
        pd.device->WaitIdle();
    }
}

TEST_CASE("Particle pass: the ground hides the particles below it, and the draw does not write the depth",
          "[particles_render][gpu]")
{
    FOR_EACH_GPU_BACKEND(api)
    {
        PassDevice pd(api);
        Rig rig;
        REQUIRE(rig.Create(pd.device.Get()));
        ParticlePass pass;
        REQUIRE(pass.Init(nullptr, pd.device.Get()) == particles::Status::Ok);
        MeshData md;
        REQUIRE(MakePlaneMesh(40.0f, 40.0f, 1, 1, &md) == nullptr);
        GpuMesh plane;
        REQUIRE(plane.Create(pd.device.Get(), md, "ground"));
        rig.Prepare(&plane);
        const MaterialId m = CreateGBufferMaterial(rig.sys, rig.templates, GBufferOptions{}, "m");
        rig.sys->SetVec4(m, "base_color", Vec4(0.0f, 0.0f, 0.0f, 1.0f));
        RenderScene scene(RenderSceneDesc{});
        RenderObjectDesc od;
        od.mesh = &plane;
        od.material = m.index;
        scene.AddObject(od);  // black ground at y = 0, nothing lit: the accumulation is black

        // The camera looks down from above; the left particle floats above the ground, the right one is buried.
        Camera cam = MakeLookAtCamera(Vec3(0, 6, 0.01f), Vec3(0, 0, 0), Vec3(0, 0, -1));
        cam.aspect = 1.0f;
        cam.near_plane = 0.1f;
        cam.far_plane = 100.0f;
        const HandParticle hand[2] = {{Vec3(-1.5f, 1.0f, 0), 1.0f, 0.0f, {1.0f, 1.0f, 1.0f, 1.0f}},
                                      {Vec3(1.5f, -1.0f, 0), 1.0f, 0.0f, {1.0f, 1.0f, 1.0f, 1.0f}}};
        const particles::ParticleBuffer buffer = HandBuffer(hand, 2);
        particles::EmitterDesc d;
        d.capacity = 16;
        ParticleDraw draw;
        draw.desc = &d;
        draw.blend = particles::BlendMode::Additive;
        draw.cpu = &buffer;
        const PassFrame frame = RenderParticles(rig, scene, cam, pass, &draw, 1);
        REQUIRE(frame.added);
        const Pixel above = Project(cam, hand[0].position);
        const Pixel below = Project(cam, hand[1].position);
        CHECK(frame.At(above.x, above.y, 0) > 0.9f);
        CHECK(frame.At(below.x, below.y, 0) == 0.0f);
        pd.device->WaitIdle();
    }
}

TEST_CASE("Particle pass: the debug view counts hidden quads too and outlines them", "[particles_render][gpu]")
{
    FOR_EACH_GPU_BACKEND(api)
    {
        PassDevice pd(api);
        Rig rig;
        REQUIRE(rig.Create(pd.device.Get()));
        ParticlePass pass;
        REQUIRE(pass.Init(nullptr, pd.device.Get()) == particles::Status::Ok);
        MeshData md;
        REQUIRE(MakePlaneMesh(40.0f, 40.0f, 1, 1, &md) == nullptr);
        GpuMesh plane;
        REQUIRE(plane.Create(pd.device.Get(), md, "ground"));
        rig.Prepare(&plane);
        const MaterialId m = CreateGBufferMaterial(rig.sys, rig.templates, GBufferOptions{}, "m");
        rig.sys->SetVec4(m, "base_color", Vec4(0.0f, 0.0f, 0.0f, 1.0f));
        RenderScene scene(RenderSceneDesc{});
        RenderObjectDesc od;
        od.mesh = &plane;
        od.material = m.index;
        scene.AddObject(od);  // black ground at y = 0, nothing lit: the accumulation is black

        // The camera looks down from above; the left particle floats above the ground, the right one is buried.
        Camera cam = MakeLookAtCamera(Vec3(0, 6, 0.01f), Vec3(0, 0, 0), Vec3(0, 0, -1));
        cam.aspect = 1.0f;
        cam.near_plane = 0.1f;
        cam.far_plane = 100.0f;
        const HandParticle hand[2] = {{Vec3(-1.5f, 1.0f, 0), 1.0f, 0.0f, {1.0f, 1.0f, 1.0f, 1.0f}},
                                      {Vec3(1.5f, -1.0f, 0), 1.0f, 0.0f, {1.0f, 1.0f, 1.0f, 1.0f}}};
        const particles::ParticleBuffer buffer = HandBuffer(hand, 2);
        particles::EmitterDesc d;
        d.capacity = 16;
        ParticleDraw draw;
        draw.desc = &d;
        draw.blend = particles::BlendMode::Additive;
        draw.cpu = &buffer;
        pass.SetDebugView(true);
        const PassFrame frame = RenderParticles(rig, scene, cam, pass, &draw, 1);
        REQUIRE(frame.added);
        const Pixel above = Project(cam, hand[0].position);
        const Pixel below = Project(cam, hand[1].position);
        // One layer of the heat colour, above the ground and below it.
        CHECK(Abs(frame.At(above.x, above.y, 0) - 0.1f) < 0.01f);
        CHECK(Abs(frame.At(below.x, below.y, 0) - 0.1f) < 0.01f);
        // Walking left from the middle of a quad meets its outline.
        bool outline = false;
        for (u32 x = above.x; x > 0 && frame.At(x, above.y, 0) > 0.0f; --x)
        {
            outline = outline || frame.At(x, above.y, 0) > 0.4f;
        }
        CHECK(outline);
        pd.device->WaitIdle();
    }
}

namespace
{

// A 2 x 2 texture of four flat colours: red, green (top row), blue, yellow (bottom row).
renderer::GpuTexturePtr FourTileTexture(rhi::Device* device)
{
    renderer::TextureImage image;
    image.desc.width = 2;
    image.desc.height = 2;
    image.desc.format = rhi::Format::RGBA8_UNorm;
    image.desc.usage = rhi::TextureUsage::Sampled;
    const u8 tiles[4][4] = {{255, 0, 0, 255}, {0, 255, 0, 255}, {0, 0, 255, 255}, {255, 255, 0, 255}};
    image.pixels.Resize(16);
    for (u32 i = 0; i < 4; ++i)
    {
        for (u32 c = 0; c < 4; ++c)
        {
            image.pixels[i * 4 + c] = static_cast<byte>(tiles[i][c]);
        }
    }
    renderer::GpuTexturePtr texture = MakeShared<renderer::GpuTexture>();
    if (!texture->Create(device, Move(image), nullptr, "tiles"))
    {
        return renderer::GpuTexturePtr();
    }
    return texture;
}

// The extent in pixels of the pixels lit above a threshold, and how many there are.
struct LitBox
{
    u32 x0 = kW;
    u32 y0 = kH;
    u32 x1 = 0;
    u32 y1 = 0;
    u32 count = 0;
    u32 Width() const { return count == 0 ? 0 : x1 - x0 + 1; }
    u32 Height() const { return count == 0 ? 0 : y1 - y0 + 1; }
};

LitBox LitBoxOf(const PassFrame& f)
{
    LitBox b;
    for (u32 y = 0; y < kH; ++y)
    {
        for (u32 x = 0; x < kW; ++x)
        {
            if (f.At(x, y, 0) + f.At(x, y, 1) + f.At(x, y, 2) > 0.05f)
            {
                b.x0 = x < b.x0 ? x : b.x0;
                b.y0 = y < b.y0 ? y : b.y0;
                b.x1 = x > b.x1 ? x : b.x1;
                b.y1 = y > b.y1 ? y : b.y1;
                ++b.count;
            }
        }
    }
    return b;
}

// Draws one hand-made buffer with a look over a black empty scene.
PassFrame DrawLook(Rig& rig, ParticlePass& pass, const Camera& cam, const HandParticle* hand, u32 n,
                   const particles::LookDesc& look, particles::BlendMode blend,
                   const renderer::GpuTexturePtr& texture = renderer::GpuTexturePtr())
{
    RenderScene scene(RenderSceneDesc{});
    const particles::ParticleBuffer buffer = HandBuffer(hand, n);
    particles::EmitterDesc d;
    d.capacity = 16;
    ParticleDraw draw;
    draw.desc = &d;
    draw.blend = blend;
    draw.look = look;
    draw.texture = texture;
    draw.cpu = &buffer;
    PassFrame frame = RenderParticles(rig, scene, cam, pass, &draw, 1);
    REQUIRE(frame.added);
    return Move(frame);
}

}  // namespace

TEST_CASE("Particle pass: a flipbook shows the frame of the age, and blends two", "[particles_render][gpu]")
{
    FOR_EACH_GPU_BACKEND(api)
    {
        PassDevice pd(api);
        Rig rig;
        REQUIRE(rig.Create(pd.device.Get()));
        ParticlePass pass;
        REQUIRE(pass.Init(nullptr, pd.device.Get()) == particles::Status::Ok);
        const renderer::GpuTexturePtr tiles = FourTileTexture(pd.device.Get());
        REQUIRE(tiles);
        const Camera cam = FrontCamera(Vec3(0, 0, 5), Vec3(0, 0, 0));
        particles::LookDesc look;
        look.flipbook.columns = 2;
        look.flipbook.rows = 2;
        // Ages of a ten-second life: 0.5 s is 0.05 of it (frame 0), 3 s frame 1, 5.5 s frame 2, 9.9 s frame 3.
        const HandParticle hand[4] = {{Vec3(-1.5f, 0, 0), 0.8f, 0.0f, {1, 1, 1, 1}, Vec3(0, 0, 0), 0.5f},
                                      {Vec3(-0.5f, 0, 0), 0.8f, 0.0f, {1, 1, 1, 1}, Vec3(0, 0, 0), 3.0f},
                                      {Vec3(0.5f, 0, 0), 0.8f, 0.0f, {1, 1, 1, 1}, Vec3(0, 0, 0), 5.5f},
                                      {Vec3(1.5f, 0, 0), 0.8f, 0.0f, {1, 1, 1, 1}, Vec3(0, 0, 0), 9.9f}};
        {
            const PassFrame frame = DrawLook(rig, pass, cam, hand, 4, look, particles::BlendMode::Alpha, tiles);
            const f32 want[4][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1, 1, 0}};
            for (u32 i = 0; i < 4; ++i)
            {
                const Pixel p = Project(cam, hand[i].position);
                INFO("frame " << i);
                for (u32 c = 0; c < 3; ++c)
                {
                    CHECK(Abs(frame.At(p.x, p.y, c) - want[i][c]) <
                          0.1f);  // the linear filter bleeds a little off the tile's centre
                }
            }
        }
        {
            // Half way through frame 1 (age 3.75 s = 0.375): the mix of green and blue.
            look.flipbook.blend = true;
            const HandParticle one[1] = {{Vec3(0, 0, 0), 0.8f, 0.0f, {1, 1, 1, 1}, Vec3(0, 0, 0), 3.75f}};
            const PassFrame frame = DrawLook(rig, pass, cam, one, 1, look, particles::BlendMode::Alpha, tiles);
            const Pixel p = Project(cam, one[0].position);
            CHECK(Abs(frame.At(p.x, p.y, 0)) < 0.1f);
            CHECK(Abs(frame.At(p.x, p.y, 1) - 0.5f) < 0.1f);
            CHECK(Abs(frame.At(p.x, p.y, 2) - 0.5f) < 0.1f);
        }
        {
            // Without a texture the sprite is white, whatever the flipbook says.
            look.flipbook.blend = false;
            const PassFrame frame = DrawLook(rig, pass, cam, hand, 4, look, particles::BlendMode::Alpha);
            const Pixel p = Project(cam, hand[2].position);
            CHECK(Abs(frame.At(p.x, p.y, 0) - 1.0f) < 0.02f);
            CHECK(Abs(frame.At(p.x, p.y, 2) - 1.0f) < 0.02f);
        }
        pd.device->WaitIdle();
    }
}

TEST_CASE("Particle pass: a soft particle fades in with its distance from the surface behind it",
          "[particles_render][gpu]")
{
    FOR_EACH_GPU_BACKEND(api)
    {
        PassDevice pd(api);
        Rig rig;
        REQUIRE(rig.Create(pd.device.Get()));
        ParticlePass pass;
        REQUIRE(pass.Init(nullptr, pd.device.Get()) == particles::Status::Ok);
        MeshData md;
        REQUIRE(MakePlaneMesh(40.0f, 40.0f, 1, 1, &md) == nullptr);
        GpuMesh plane;
        REQUIRE(plane.Create(pd.device.Get(), md, "ground"));
        rig.Prepare(&plane);
        const MaterialId m = CreateGBufferMaterial(rig.sys, rig.templates, GBufferOptions{}, "m");
        rig.sys->SetVec4(m, "base_color", Vec4(0.0f, 0.0f, 0.0f, 1.0f));
        RenderScene scene(RenderSceneDesc{});
        RenderObjectDesc od;
        od.mesh = &plane;
        od.material = m.index;
        scene.AddObject(od);
        Camera cam = MakeLookAtCamera(Vec3(0, 6, 0.01f), Vec3(0, 0, 0), Vec3(0, 0, -1));
        cam.aspect = 1.0f;
        cam.near_plane = 0.1f;
        cam.far_plane = 100.0f;
        // Flat white quads at heights over the ground: 0.4 and 0.1 (soft 0.4), 0.1 (hard), 0.02 (soft).
        const HandParticle hand[4] = {{Vec3(-2.5f, 0.4f, 0), 1.0f, 0.0f, {1, 1, 1, 1}},
                                      {Vec3(-0.8f, 0.1f, 0), 1.0f, 0.0f, {1, 1, 1, 1}},
                                      {Vec3(0.8f, 0.02f, 0), 1.0f, 0.0f, {1, 1, 1, 1}},
                                      {Vec3(2.5f, 0.1f, 0), 1.0f, 0.0f, {1, 1, 1, 1}}};
        const particles::ParticleBuffer buffer = HandBuffer(hand, 4);
        particles::EmitterDesc d;
        d.capacity = 16;
        for (u32 hard = 0; hard < 2; ++hard)
        {
            ParticleDraw draw;
            draw.desc = &d;
            draw.blend = particles::BlendMode::Additive;
            draw.look.alignment = particles::ParticleAlignment::Horizontal;
            draw.look.soft_distance = hard == 0 ? 0.4f : 0.0f;
            draw.cpu = &buffer;
            const PassFrame frame = RenderParticles(rig, scene, cam, pass, &draw, 1);
            REQUIRE(frame.added);
            const f32 soft_want[4] = {1.0f, 0.25f, 0.05f, 0.25f};
            for (u32 i = 0; i < 4; ++i)
            {
                const Pixel p = Project(cam, hand[i].position);
                INFO((hard == 0 ? "soft " : "hard ") << i);
                if (hard == 0)
                {
                    CHECK(Abs(frame.At(p.x, p.y, 0) - soft_want[i]) < 0.04f);
                }
                else
                {
                    CHECK(frame.At(p.x, p.y, 0) > 0.95f);  // a hard edge is not faded
                }
            }
        }
        pd.device->WaitIdle();
    }
}

TEST_CASE("Particle pass: velocity stretch and the alignments turn the quad", "[particles_render][gpu]")
{
    FOR_EACH_GPU_BACKEND(api)
    {
        PassDevice pd(api);
        Rig rig;
        REQUIRE(rig.Create(pd.device.Get()));
        ParticlePass pass;
        REQUIRE(pass.Init(nullptr, pd.device.Get()) == particles::Status::Ok);
        const Camera front = FrontCamera(Vec3(0, 0, 5), Vec3(0, 0, 0));
        const Camera top = MakeLookAtCamera(Vec3(0, 5, 0.01f), Vec3(0, 0, 0), Vec3(0, 0, -1));

        SECTION("a spark stretched along its velocity, up to the limit")
        {
            particles::LookDesc look;
            look.alignment = particles::ParticleAlignment::Velocity;
            look.stretch = 0.5f;
            look.stretch_limit = 3.0f;
            // Along x at 4 m/s: 1 + 0.5 * 4 = 3 times as long as wide.
            HandParticle hand[1] = {{Vec3(0, 0, 0), 0.5f, 1.0f, {1, 1, 1, 1}, Vec3(4, 0, 0)}};
            LitBox box = LitBoxOf(DrawLook(rig, pass, front, hand, 1, look, particles::BlendMode::Additive));
            INFO("box " << box.Width() << " x " << box.Height());
            REQUIRE(box.count > 20);
            CHECK(Abs(static_cast<f32>(box.Width()) / static_cast<f32>(box.Height()) - 3.0f) < 0.4f);
            // At 100 m/s the limit holds it at three, and a vertical velocity turns it.
            hand[0].velocity = Vec3(0, 100, 0);
            box = LitBoxOf(DrawLook(rig, pass, front, hand, 1, look, particles::BlendMode::Additive));
            REQUIRE(box.count > 20);
            CHECK(Abs(static_cast<f32>(box.Height()) / static_cast<f32>(box.Width()) - 3.0f) < 0.4f);
            // No stretch: the same quad, turned to the velocity, with no growth.
            look.stretch = 0.0f;
            box = LitBoxOf(DrawLook(rig, pass, front, hand, 1, look, particles::BlendMode::Additive));
            CHECK(Abs(static_cast<f32>(box.Height()) / static_cast<f32>(box.Width()) - 1.0f) < 0.25f);
        }

        SECTION("a horizontal quad lies flat and a vertical one stands")
        {
            const HandParticle hand[1] = {{Vec3(0, 0, 0), 1.5f, 0.0f, {1, 1, 1, 1}}};
            particles::LookDesc look;
            const u32 camera_from_top = LitBoxOf(
                                            DrawLook(rig, pass, top, hand, 1, look, particles::BlendMode::Additive))
                                            .count;
            look.alignment = particles::ParticleAlignment::Horizontal;
            const u32 flat_from_top = LitBoxOf(DrawLook(rig, pass, top, hand, 1, look, particles::BlendMode::Additive))
                                          .count;
            const u32 flat_from_side = LitBoxOf(
                                           DrawLook(rig, pass, front, hand, 1, look, particles::BlendMode::Additive))
                                           .count;
            look.alignment = particles::ParticleAlignment::Vertical;
            const u32 upright_from_top = LitBoxOf(
                                             DrawLook(rig, pass, top, hand, 1, look, particles::BlendMode::Additive))
                                             .count;
            const u32 upright_from_side = LitBoxOf(
                                              DrawLook(rig, pass, front, hand, 1, look, particles::BlendMode::Additive))
                                              .count;
            INFO("camera " << camera_from_top << " flat " << flat_from_top << "/" << flat_from_side << " upright "
                           << upright_from_top << "/" << upright_from_side);
            CHECK(camera_from_top > 100);
            CHECK(flat_from_top > 100);
            CHECK(flat_from_side < 10);    // edge on
            CHECK(upright_from_top < 10);  // edge on from above
            CHECK(upright_from_side > 100);
        }

        SECTION("a tint and an intensity multiply the colour, above one")
        {
            particles::LookDesc look;
            look.tint = Vec3(1.0f, 0.5f, 0.25f);
            look.intensity = 4.0f;
            const HandParticle hand[1] = {{Vec3(0, 0, 0), 1.0f, 0.0f, {1, 1, 1, 1}}};
            const PassFrame frame = DrawLook(rig, pass, front, hand, 1, look, particles::BlendMode::Additive);
            const Pixel p = Project(front, hand[0].position);
            CHECK(Abs(frame.At(p.x, p.y, 0) - 4.0f) < 0.05f);
            CHECK(Abs(frame.At(p.x, p.y, 1) - 2.0f) < 0.05f);
            CHECK(Abs(frame.At(p.x, p.y, 2) - 1.0f) < 0.05f);
        }
        pd.device->WaitIdle();
    }
}

TEST_CASE("Particle pass: a draw with no particles records nothing, and the draw order follows the priority",
          "[particles_render][gpu]")
{
    FOR_EACH_GPU_BACKEND(api)
    {
        PassDevice pd(api);
        Rig rig;
        REQUIRE(rig.Create(pd.device.Get()));
        ParticlePass pass;
        REQUIRE(pass.Init(nullptr, pd.device.Get()) == particles::Status::Ok);
        particles::EmitterDesc d;
        d.capacity = 16;
        RenderScene scene(RenderSceneDesc{});
        const Camera cam = FrontCamera(Vec3(0, 0, 0), Vec3(0, 0, -1));
        {
            particles::ParticleBuffer empty;
            REQUIRE(particles::ParticleBuffer::Create(4, &empty) == particles::Status::Ok);
            ParticleDraw draw;
            draw.desc = &d;
            draw.cpu = &empty;
            const PassFrame frame = RenderParticles(rig, scene, cam, pass, &draw, 1);
            CHECK_FALSE(frame.added);
            CHECK(frame.stats.draws == 0);
            CHECK(frame.stats.skipped == 1);
            const PassFrame none = RenderParticles(rig, scene, cam, pass, nullptr, 0);
            CHECK_FALSE(none.added);
        }
        // Two opaque-looking alpha particles at one depth: the later priority is drawn over the earlier, whatever the
        // order they are given in.
        const HandParticle red[1] = {{Vec3(0, 0, -4), 3.0f, 0.0f, {1.0f, 0.0f, 0.0f, 1.0f}}};
        const HandParticle blue[1] = {{Vec3(0, 0, -4), 3.0f, 0.0f, {0.0f, 0.0f, 1.0f, 1.0f}}};
        const particles::ParticleBuffer red_buffer = HandBuffer(red, 1);
        const particles::ParticleBuffer blue_buffer = HandBuffer(blue, 1);
        ParticleDraw draws[2];
        draws[0].desc = &d;
        draws[0].cpu = &red_buffer;
        draws[0].priority = 5;
        draws[1].desc = &d;
        draws[1].cpu = &blue_buffer;
        draws[1].priority = 1;
        const PassFrame frame = RenderParticles(rig, scene, cam, pass, draws, 2);
        REQUIRE(frame.added);
        CHECK(frame.stats.draws == 2);
        CHECK(Abs(frame.At(32, 32, 0) - 1.0f) < 0.01f);  // red (priority 5) over blue (priority 1)
        CHECK(Abs(frame.At(32, 32, 2)) < 0.01f);
        pd.device->WaitIdle();
    }
}

TEST_CASE("Particle pass: a device reset rebuilds the pass and it draws again", "[particles_render][gpu]")
{
    FOR_EACH_GPU_BACKEND(api)
    {
        gpu_test::BackendValidation validation(api);
        renderer::DeviceResources registry;
        rhi::DeviceHost host;
        host.AddObserver(&registry, 0);
        rhi::DeviceCreateInfo info;
        info.backend = api;
        info.validation = rhi::ValidationSetting::On;
        info.pipeline_cache = false;
        if (!host.Create(info, rhi::SwapchainDesc{}))
        {
            SKIP("no suitable device");
        }
        {
            ParticlePass pass;
            REQUIRE(pass.Init(&registry, host.GetDevice()) == particles::Status::Ok);
            const rhi::ResourceCounts before = host.GetDevice()->Resources();
            for (u32 round = 0; round < 2; ++round)
            {
                REQUIRE(host.Recreate(info, rhi::SwapchainDesc{}));
                CHECK(pass.Live());
                const rhi::ResourceCounts now = host.GetDevice()->Resources();
                CHECK(now.pipelines == before.pipelines);
                CHECK(now.shaders == before.shaders);
                CHECK(now.bind_group_layouts == before.bind_group_layouts);
                CHECK(now.buffers == before.buffers);
            }
            Rig rig;
            REQUIRE(rig.Create(host.GetDevice()));
            const HandParticle hand[1] = {{Vec3(0, 0, -4), 3.0f, 0.0f, {1.0f, 0.5f, 0.25f, 1.0f}}};
            const particles::ParticleBuffer buffer = HandBuffer(hand, 1);
            particles::EmitterDesc d;
            d.capacity = 16;
            ParticleDraw draw;
            draw.desc = &d;
            draw.blend = particles::BlendMode::Additive;
            draw.cpu = &buffer;
            RenderScene scene(RenderSceneDesc{});
            const PassFrame frame = RenderParticles(rig, scene, FrontCamera(Vec3(0, 0, 0), Vec3(0, 0, -1)), pass, &draw,
                                                    1);
            REQUIRE(frame.added);
            CHECK(Abs(frame.At(32, 32, 0) - 1.0f) < 0.01f);
            CHECK(Abs(frame.At(32, 32, 1) - 0.5f) < 0.01f);
            host.GetDevice()->WaitIdle();
        }
    }
}

TEST_CASE("Particle pass: the GPU simulator and the CPU simulator draw the same picture", "[particles_render][gpu]")
{
    FOR_EACH_GPU_BACKEND(api)
    {
        PassDevice pd(api);
        Rig rig;
        REQUIRE(rig.Create(pd.device.Get()));
        ParticlePass pass;
        REQUIRE(pass.Init(nullptr, pd.device.Get()) == particles::Status::Ok);

        particles::EmitterDesc d;
        d.capacity = 2000;
        d.seed = 7;
        d.lifetime = {1.0f, 1.5f};
        d.spawn.rate = 40.0f;
        d.shape.kind = particles::ShapeKind::Cone;
        d.shape.angle = 0.9f;
        d.shape.radius = 0.5f;
        d.speed = {2.0f, 5.0f};
        d.size = {0.5f, 0.8f};
        d.colour_min = {0.8f, 0.4f, 0.1f, 0.6f};
        d.colour_max = {1.0f, 0.6f, 0.2f, 0.9f};
        d.force_count = 1;
        d.forces[0].kind = particles::ForceKind::Gravity;
        REQUIRE(d.alpha_over_life.Add(0.0f, 1.0f) == particles::Status::Ok);
        REQUIRE(d.alpha_over_life.Add(1.0f, 0.0f) == particles::Status::Ok);
        particles::StepParams sp;
        sp.gravity = Vec3(0.0f, -9.8f, 0.0f);

        particles::CpuEmitterState cpu;
        REQUIRE(particles::CpuEmitterState::Create(d, &cpu) == particles::Status::Ok);
        GpuSimParams params;
        REQUIRE(MakeGpuSimParams(d, nullptr, nullptr, &params) == particles::Status::Ok);
        GpuParticleSimulator sim;
        REQUIRE(sim.Init(nullptr, pd.device.Get()) == particles::Status::Ok);
        GpuParticleBufferConfig config;
        config.capacity = d.capacity;
        config.seed = d.seed;
        config.lifetime_max = d.lifetime.max;
        GpuParticleBuffer ring;
        REQUIRE(ring.Init(nullptr, pd.device.Get(), config) == particles::Status::Ok);
        REQUIRE(ring.SetSimulation(&sim, params) == particles::Status::Ok);
        GpuParticleSort sorter;
        REQUIRE(sorter.Init(nullptr, pd.device.Get(), &ring) == particles::Status::Ok);
        GpuStepInputs inputs;
        inputs.gravity[1] = -9.8f;
        Vector<SpawnRecord> records;
        for (u32 k = 0; k < 70; ++k)
        {
            const u64 before = cpu.stats.spawned;
            particles::StepEmitter(&cpu, d, sp);
            SpawnRecord record;
            ring.PlanStep(static_cast<u32>(cpu.stats.spawned - before), &record);
            records.Push(record);
        }
        // The GPU steps, from an empty ring, in a frame of their own; the ring is left in ShaderWrite.
        {
            Vector<u32> zeros;
            zeros.Resize(static_cast<usize>(ring.Layout().total_bytes / 4));
            MemSet(zeros.Data(), 0, zeros.Size() * 4);
            REQUIRE(pd.device->UploadBuffer(ring.Storage(), 0, zeros.Data(), zeros.Size() * 4).ok);
            pd.device->BeginFrame();
            rhi::CommandList* list = pd.device->CreateCommandList();
            list->Begin();
            list->Barrier(ring.Storage(), rhi::ResourceState::Undefined, rhi::ResourceState::CopyDst);
            rhi::ResourceState state = rhi::ResourceState::CopyDst;
            for (usize k = 0; k < records.Size(); ++k)
            {
                if (sim.Record(list, ring, records[k], inputs, state))
                {
                    state = rhi::ResourceState::ShaderWrite;
                }
            }
            list->End();
            rhi::CommandList* lists[] = {list};
            REQUIRE(pd.device->Submit(lists, 1) != 0);
            pd.device->EndFrame();
            pd.device->WaitIdle();
        }
        rhi::ResourceState ring_state = rhi::ResourceState::ShaderWrite;

        const Camera cam = FrontCamera(Vec3(0, 1.5f, 3.5f), Vec3(0, 1.0f, 0));
        RenderScene scene(RenderSceneDesc{});
        for (particles::BlendMode blend : {particles::BlendMode::Additive, particles::BlendMode::Alpha})
        {
            ParticleDraw cpu_draw;
            cpu_draw.desc = &d;
            cpu_draw.blend = blend;
            cpu_draw.cpu = &cpu.buffer;
            const PassFrame from_cpu = RenderParticles(rig, scene, cam, pass, &cpu_draw, 1);
            ParticleDraw gpu_draw;
            gpu_draw.desc = &d;
            gpu_draw.blend = blend;
            gpu_draw.gpu = &ring;
            gpu_draw.record = records[records.Size() - 1];
            gpu_draw.sorter = &sorter;
            gpu_draw.ring_state = &ring_state;
            const PassFrame from_gpu = RenderParticles(rig, scene, cam, pass, &gpu_draw, 1);
            REQUIRE(from_cpu.added);
            REQUIRE(from_gpu.added);
            u32 lit = 0;
            u32 differ = 0;
            for (u32 y = 0; y < kH; ++y)
            {
                for (u32 x = 0; x < kW; ++x)
                {
                    lit += from_cpu.At(x, y, 0) > 0.0f ? 1u : 0u;
                    for (u32 c = 0; c < 3; ++c)
                    {
                        if (Abs(from_cpu.At(x, y, c) - from_gpu.At(x, y, c)) > 0.02f + 0.02f * from_cpu.At(x, y, c))
                        {
                            ++differ;
                            break;
                        }
                    }
                }
            }
            INFO("blend " << static_cast<u32>(blend) << " lit " << lit << " differing " << differ);
            CHECK(lit > 400);
            // Edge pixels may move by a hair between the simulators (the oracle tolerance of the step is 1e-4 metres).
            CHECK(differ * 50 <= lit);
        }
        pd.device->WaitIdle();
    }
}

TEST_CASE("Particle pass: the cost of overlapping layers at 1080p", "[.][particles_render][gpu][bench]")
{
    FOR_EACH_GPU_BACKEND(api)
    {
        PassDevice pd(api);
        Rig rig;
        REQUIRE(rig.Create(pd.device.Get()));
        ParticlePass pass;
        REQUIRE(pass.Init(nullptr, pd.device.Get()) == particles::Status::Ok);
        constexpr u32 kBenchW = 1920;
        constexpr u32 kBenchH = 1080;
        particles::EmitterDesc d;
        d.capacity = 128;
        Camera cam = FrontCamera(Vec3(0, 0, 0), Vec3(0, 0, -1));
        cam.aspect = static_cast<f32>(kBenchW) / static_cast<f32>(kBenchH);
        RenderScene scene(RenderSceneDesc{});
        rhi::BufferDesc bd;
        bd.size = static_cast<u64>(kBenchW) * kBenchH * 8;
        bd.location = rhi::MemoryLocation::GpuOnly;
        bd.usage = rhi::BufferUsage::CopyDst | rhi::BufferUsage::CopySrc;
        const rhi::BufferHandle sink = pd.device->CreateBuffer(bd);
        REQUIRE(sink.IsValid());
        f64 baseline_ms = 0.0;
        for (particles::BlendMode blend : {particles::BlendMode::Additive, particles::BlendMode::Alpha})
        {
            for (u32 layers : {0u, 1u, 10u, 100u})
            {
                if (layers == 0 && blend == particles::BlendMode::Alpha)
                {
                    continue;
                }
                // Each particle is a square wide enough to cover the whole picture, one behind the other.
                HandParticle hand[100];
                for (u32 i = 0; i < 100; ++i)
                {
                    hand[i] = {
                        Vec3(0, 0, -3.0f - 0.001f * static_cast<f32>(i)), 8.0f, 0.0f, {0.01f, 0.01f, 0.01f, 0.1f}};
                }
                const particles::ParticleBuffer buffer = HandBuffer(hand, layers == 0 ? 1 : layers);
                ParticleDraw draw;
                draw.desc = &d;
                draw.blend = blend;
                draw.cpu = &buffer;
                u64 best = ~0ull;
                for (u32 r = 0; r < 11; ++r)
                {
                    GBufferPass gbuffer(rig.device, rig.sys, rig.frame);
                    LightingPass lighting(rig.device, rig.sys, rig.frame);
                    const u64 f = rig.frame_index++;
                    rig.device->BeginFrame();
                    rig.sys->BeginFrame(f);
                    rig.sys->FlushMaterials();
                    rig.frame->BeginFrame(f);
                    const FrameData frame_data = MakeFrameData(cam, kBenchW, kBenchH, 0, 0, f);
                    rig.frame->WriteFrameData(frame_data);
                    REQUIRE(gbuffer.Prepare(scene, Frustum::FromViewProjection(cam.ViewProjection())));
                    lighting.Prepare(scene, frame_data);
                    rig.frame->Flush();
                    pass.Prepare(MakeParticleView(cam), &draw, layers == 0 ? 0 : 1, f);
                    ArenaAllocator arena(1 << 20);
                    RenderGraph graph(&arena, RenderGraphDesc{});
                    rig.pool->BeginFrame(f);
                    const GBufferTargets targets = gbuffer.AddToGraph(&graph, kBenchW, kBenchH);
                    const GraphResource accum = lighting.AddToGraph(&graph, targets, kBenchW, kBenchH);
                    CHECK(pass.AddToGraph(&graph, targets, accum) == (layers != 0));
                    CopyAccum job;  // keeps the frame's passes alive (a graph culls what nothing reads)
                    job.accum = accum;
                    job.buffer = graph.ImportBuffer("sink", sink, rhi::ResourceState::Undefined,
                                                    rhi::ResourceState::CopySrc, false);
                    graph.AddPass("sink", &CopyAccumPass, &job, PassFlags::SideEffects)
                        .Read(accum, GraphUsage::CopySrc)
                        .Write(job.buffer, GraphUsage::CopyDst);
                    REQUIRE(graph.Compile());
                    rhi::CommandList* list = rig.device->CreateCommandList();
                    list->Begin();
                    REQUIRE(graph.Execute(rig.pool, list));
                    list->End();
                    rhi::CommandList* lists[] = {list};
                    const u64 start = os::MonotonicTimeNanos();
                    REQUIRE(rig.device->Submit(lists, 1) != 0);
                    rig.device->EndFrame();
                    rig.device->WaitIdle();
                    const u64 nanos = os::MonotonicTimeNanos() - start;
                    if (r > 0 && nanos < best)
                    {
                        best = nanos;
                    }
                }
                const f64 ms = static_cast<f64>(best) / 1.0e6;
                if (layers == 0)
                {
                    baseline_ms = ms;
                }
                WARN(
                    (blend == particles::BlendMode::Additive ? "additive " : "alpha ")
                    << layers << " layers at 1080p: " << ms << " ms for the frame, " << ms - baseline_ms
                    << " ms over the frame without particles (G-buffer, lighting and a copy included, submit to idle)");
            }
        }
        pd.device->DestroyBuffer(sink);
    }
}

namespace
{

struct SceneHook
{
    ParticlePass* pass = nullptr;
    const ParticleDraw* draw = nullptr;
    u32 calls = 0;
    bool added = false;
};

void SceneHookAfterLighting(const renderer::FrameContext& context, void* user, const renderer::GBufferTargets& targets,
                            renderer::GraphResource accum)
{
    SceneHook* hook = static_cast<SceneHook*>(user);
    ++hook->calls;
    hook->pass->Prepare(MakeParticleView(*context.camera), hook->draw, 1, context.frame_index);
    hook->added = hook->pass->AddToGraph(context.graph, targets, accum);
}

}  // namespace

TEST_CASE("Particle pass: the scene frame hands the lighting result to the host's pass", "[particles_render][gpu]")
{
    FOR_EACH_GPU_BACKEND(api)
    {
        PassDevice pd(api);
        renderer::SceneFrame frame;
        renderer::SceneFrameSetup fs;
        fs.device = pd.device.Get();
        fs.max_objects = 16;
        fs.max_lights = 4;
        REQUIRE(frame.Create(fs));
        ParticlePass pass;
        REQUIRE(pass.Init(nullptr, pd.device.Get()) == particles::Status::Ok);
        const HandParticle hand[1] = {{Vec3(0, 0, -4), 2.0f, 0.0f, {1.0f, 1.0f, 1.0f, 1.0f}}};
        const particles::ParticleBuffer buffer = HandBuffer(hand, 1);
        particles::EmitterDesc d;
        d.capacity = 16;
        ParticleDraw draw;
        draw.desc = &d;
        draw.blend = particles::BlendMode::Additive;
        draw.cpu = &buffer;
        SceneHook hook;
        hook.pass = &pass;
        hook.draw = &draw;
        renderer::SceneFrameCompose compose;
        compose.after_lighting = &SceneHookAfterLighting;
        compose.user = &hook;
        frame.SetCompose(compose);

        renderer::RenderScene scene(renderer::RenderSceneDesc{});
        const Camera cam = FrontCamera(Vec3(0, 0, 0), Vec3(0, 0, -1));
        constexpr u32 kShot = 64;
        rhi::TextureDesc td;
        td.width = kShot;
        td.height = kShot;
        td.format = rhi::Format::RGBA8_SRGB;
        td.usage = rhi::TextureUsage::ColorAttachment | rhi::TextureUsage::CopySrc;
        const rhi::TextureHandle target = pd.device->CreateTexture(td);
        REQUIRE(target.IsValid());
        renderer::FrameTarget ft;
        ft.texture = target;
        ft.width = kShot;
        ft.height = kShot;
        ft.format = rhi::Format::RGBA8_SRGB;
        ft.initial = rhi::ResourceState::Undefined;
        ft.final_state = rhi::ResourceState::CopySrc;
        frame.SetTime(0.5f, 0.016f);
        REQUIRE(frame.Render(&scene, &cam, &ft) == renderer::FrameStatus::Ok);
        pd.device->WaitIdle();
        Vector<byte> pixels;
        pixels.Resize(static_cast<usize>(kShot) * kShot * 4);
        REQUIRE(pd.device->ReadbackTexture(target, 0, 0, pixels.Data(), pixels.Size(), rhi::ResourceState::CopySrc));
        pd.device->DestroyTexture(target);
        CHECK(hook.calls == 1);
        CHECK(hook.added);
        const byte* centre = pixels.Data() + (static_cast<usize>(kShot / 2) * kShot + kShot / 2) * 4;
        const byte* corner = pixels.Data();
        CHECK(centre[0] > 200);  // the white particle, tone mapped
        CHECK(corner[0] == corner[1]);
        CHECK(corner[0] < 40);  // the background
        pd.device->WaitIdle();
    }
}

namespace particle_shadow_test
{

constexpr u32 kShot = 128;

struct LitHook
{
    ParticlePass* pass = nullptr;
    const ParticleDraw* draw = nullptr;
    bool added = false;
};

void DrawLit(const renderer::FrameContext& context, void* user, const renderer::GBufferTargets& targets,
             renderer::GraphResource accum)
{
    LitHook* hook = static_cast<LitHook*>(user);
    ParticleView view = MakeParticleView(*context.camera);
    view.lighting = MakeParticleLighting(*context.scene, context.camera->position);
    hook->pass->Prepare(view, hook->draw, 1, context.frame_index);
    hook->added = hook->pass->AddToGraph(context.graph, targets, accum);
}

// The red of the two puffs' centres: one under a board, one in the open, lit from above by a sun or a lamp.
struct Puffs
{
    int under = 0;
    int open = 0;
    Vector<byte> pixels;  // the whole picture
};

bool SamePicture(const Puffs& a, const Puffs& b)
{
    return a.pixels.Size() == b.pixels.Size() && MemCompare(a.pixels.Data(), b.pixels.Data(), a.pixels.Size()) == 0;
}

Puffs Shoot(rhi::Device* device, renderer::ShadowQuality quality, renderer::LightType light_type, bool lit,
            bool from_ring)
{
    renderer::DeviceResources resources;
    renderer::RenderSettings settings;
    settings.SetEnum(renderer::settings::kShadows, static_cast<u32>(quality));
    renderer::SceneFrame frame;
    renderer::SceneFrameSetup fs;
    fs.device = device;
    fs.resources = &resources;
    fs.max_objects = 16;
    fs.max_lights = 4;
    fs.initial_settings = &settings;
    REQUIRE(frame.Create(fs));
    ParticlePass pass;
    REQUIRE(pass.Init(nullptr, device) == particles::Status::Ok);

    renderer::GpuMesh board;
    {
        renderer::MeshData data;
        REQUIRE(renderer::MakePlaneMesh(1.6f, 1.6f, 1, 1, &data) == nullptr);
        REQUIRE(board.Create(device, data, "board"));
        device->BeginFrame();
        rhi::CommandList* list = device->CreateCommandList();
        list->Begin();
        board.RecordPrepare(list);
        list->End();
        rhi::CommandList* lists[] = {list};
        REQUIRE(device->Submit(lists, 1) != 0);
        device->EndFrame();
        device->WaitIdle();
        board.MarkReady();
    }
    renderer::RenderScene scene(renderer::RenderSceneDesc{});
    renderer::RenderObjectDesc od;
    od.mesh = &board;
    od.material = renderer::CreateGBufferMaterial(frame.Materials(), frame.Templates(), renderer::GBufferOptions{},
                                                  "board")
                      .index;
    od.transform = Mat4::Identity();
    od.transform.col[3] = Vec4(-1.6f, 1.5f, -8.0f, 1.0f);
    REQUIRE(scene.AddObject(od).IsValid());
    renderer::Light light;
    light.type = light_type;
    light.direction = Vec3(0.05f, 1.0f, 0.02f).Normalized();
    light.position = Vec3(0.0f, 4.0f, -8.0f);
    light.radius = 20.0f;
    light.intensity = light_type == renderer::LightType::Point ? 20.0f : 1.0f;
    REQUIRE(scene.AddLight(light).IsValid());

    const HandParticle hand[2] = {{Vec3(-2, 0, -8), 1.5f, 0.0f, {1.0f, 1.0f, 1.0f, 1.0f}},
                                  {Vec3(2, 0, -8), 1.5f, 0.0f, {1.0f, 1.0f, 1.0f, 1.0f}}};
    const particles::ParticleBuffer buffer = HandBuffer(hand, 2);
    particles::EmitterDesc d;
    d.capacity = 16;
    ParticleDraw draw;
    draw.desc = &d;
    draw.blend = particles::BlendMode::Alpha;
    draw.look.lit = lit;
    GpuParticleBuffer ring;
    rhi::ResourceState ring_state = rhi::ResourceState::CopyDst;
    if (from_ring)
    {
        GpuParticleBufferConfig config;
        config.capacity = 16;
        REQUIRE(ring.Init(nullptr, device, config) == particles::Status::Ok);
        REQUIRE(FillRing(device, ring, buffer, &draw.record));
        draw.gpu = &ring;
        draw.ring_state = &ring_state;
    }
    else
    {
        draw.cpu = &buffer;
    }
    LitHook hook;
    hook.pass = &pass;
    hook.draw = &draw;
    renderer::SceneFrameCompose compose;
    compose.after_lighting = &DrawLit;
    compose.user = &hook;
    frame.SetCompose(compose);

    const Camera cam = FrontCamera(Vec3(0, 0, 0), Vec3(0, 0, -1));
    rhi::TextureDesc td;
    td.width = kShot;
    td.height = kShot;
    td.format = rhi::Format::RGBA8_SRGB;
    td.usage = rhi::TextureUsage::ColorAttachment | rhi::TextureUsage::CopySrc;
    const rhi::TextureHandle target = device->CreateTexture(td);
    REQUIRE(target.IsValid());
    renderer::FrameTarget ft;
    ft.texture = target;
    ft.width = kShot;
    ft.height = kShot;
    ft.format = rhi::Format::RGBA8_SRGB;
    ft.initial = rhi::ResourceState::Undefined;
    ft.final_state = rhi::ResourceState::CopySrc;
    frame.SetTime(0.5f, 0.016f);
    REQUIRE(frame.Render(&scene, &cam, &ft) == renderer::FrameStatus::Ok);
    device->WaitIdle();
    REQUIRE(hook.added);
    Vector<byte> pixels;
    pixels.Resize(static_cast<usize>(kShot) * kShot * 4);
    REQUIRE(device->ReadbackTexture(target, 0, 0, pixels.Data(), pixels.Size(), rhi::ResourceState::CopySrc));
    device->DestroyTexture(target);
    const auto red_at = [&](f32 x)
    {
        const Vec4 clip = cam.ViewProjection() * Vec4(x, 0.0f, -8.0f, 1.0f);
        const u32 column = static_cast<u32>((clip.x / clip.w * 0.5f + 0.5f) * static_cast<f32>(kShot));
        return static_cast<int>(pixels[(static_cast<usize>(kShot / 2) * kShot + column) * 4]);
    };
    device->WaitIdle();
    const int under = red_at(-2.0f);
    const int open = red_at(2.0f);
    return Puffs{under, open, Move(pixels)};
}

TEST_CASE("Particle pass: a lit particle takes the shadow of the place it is in", "[particles_render][gpu][shadows]")
{
    FOR_EACH_GPU_BACKEND(api)
    {
        PassDevice pd(api);
        rhi::Device* device = pd.device.Get();
        if (!renderer::HasShadowShaders(device->Caps().shader_format))
        {
            continue;
        }
        for (const renderer::LightType type : {renderer::LightType::Directional, renderer::LightType::Point})
        {
            INFO("light type " << static_cast<int>(type));
            const Puffs off = Shoot(device, renderer::ShadowQuality::Off, type, true, false);
            const Puffs on = Shoot(device, renderer::ShadowQuality::Medium, type, true, false);
            const Puffs ring = Shoot(device, renderer::ShadowQuality::Medium, type, true, true);
            CHECK(off.under > 40);  // both lit without shadows
            CHECK(off.open > 40);
            CHECK(on.under < off.under / 4);
            CHECK(on.open == off.open);
            CHECK(SamePicture(ring, on));
            // An unlit particle looks the same either way.
            const Puffs plain_off = Shoot(device, renderer::ShadowQuality::Off, type, false, false);
            const Puffs plain_on = Shoot(device, renderer::ShadowQuality::Medium, type, false, false);
            CHECK(SamePicture(plain_on, plain_off));
        }
    }
}

}  // namespace particle_shadow_test

TEST_CASE("Particle pass: a premultiplied particle fades with its alpha curve, and a shared sorter sorts once",
          "[particles_render][gpu]")
{
    FOR_EACH_GPU_BACKEND(api)
    {
        PassDevice pd(api);
        Rig rig;
        REQUIRE(rig.Create(pd.device.Get()));
        ParticlePass pass;
        REQUIRE(pass.Init(nullptr, pd.device.Get()) == particles::Status::Ok);
        particles::EmitterDesc d;
        d.capacity = 16;
        REQUIRE(d.alpha_over_life.Add(0.0f, 0.5f) == particles::Status::Ok);  // half faded from the start
        REQUIRE(d.alpha_over_life.Add(1.0f, 0.5f) == particles::Status::Ok);
        const HandParticle hand[1] = {{Vec3(0, 0, -4), 3.0f, 0.0f, {0.8f, 0.4f, 0.2f, 1.0f}}};
        const particles::ParticleBuffer buffer = HandBuffer(hand, 1);
        ParticleDraw draw;
        draw.desc = &d;
        draw.blend = particles::BlendMode::Premultiplied;
        draw.cpu = &buffer;
        RenderScene scene(RenderSceneDesc{});
        const PassFrame frame = RenderParticles(rig, scene, FrontCamera(Vec3(0, 0, 0), Vec3(0, 0, -1)), pass, &draw, 1);
        REQUIRE(frame.added);
        CHECK(Abs(frame.At(32, 32, 0) - 0.4f) < 0.01f);  // 0.8 * 0.5 over black, not 0.8
        CHECK(Abs(frame.At(32, 32, 1) - 0.2f) < 0.01f);

        // Two GPU draws on one sorter: the second is drawn in the ring's order and counted as not sorted.
        const particles::ParticleBuffer two = HandBuffer(hand, 1);
        GpuParticleBufferConfig config;
        config.capacity = 16;
        GpuParticleBuffer ring_a;
        GpuParticleBuffer ring_b;
        REQUIRE(ring_a.Init(nullptr, pd.device.Get(), config) == particles::Status::Ok);
        REQUIRE(ring_b.Init(nullptr, pd.device.Get(), config) == particles::Status::Ok);
        GpuParticleSort sorter;
        REQUIRE(sorter.Init(nullptr, pd.device.Get(), &ring_a) == particles::Status::Ok);
        SpawnRecord ra;
        SpawnRecord rb;
        REQUIRE(FillRing(pd.device.Get(), ring_a, two, &ra));
        REQUIRE(FillRing(pd.device.Get(), ring_b, two, &rb));
        rhi::ResourceState sa = rhi::ResourceState::CopyDst;
        rhi::ResourceState sb = rhi::ResourceState::CopyDst;
        ParticleDraw draws[2];
        for (u32 i = 0; i < 2; ++i)
        {
            draws[i].desc = &d;
            draws[i].blend = particles::BlendMode::Alpha;
            draws[i].gpu = i == 0 ? &ring_a : &ring_b;
            draws[i].record = i == 0 ? ra : rb;
            draws[i].sorter = &sorter;
            draws[i].ring_state = i == 0 ? &sa : &sb;
        }
        const PassFrame shared = RenderParticles(rig, scene, FrontCamera(Vec3(0, 0, 0), Vec3(0, 0, -1)), pass, draws,
                                                 2);
        REQUIRE(shared.added);
        CHECK(shared.stats.draws == 2);
        CHECK(shared.stats.sorted_draws == 1);
        pd.device->WaitIdle();
    }
}

namespace
{

// A cube of `edge` metres as a mesh on the device, ready to draw.
renderer::GpuMeshPtr CubeMesh(rhi::Device* device, f32 edge)
{
    renderer::MeshData data;
    REQUIRE(renderer::MakeCubeMesh(edge, &data) == nullptr);
    renderer::GpuMeshPtr mesh = MakeShared<renderer::GpuMesh>();
    REQUIRE(mesh->Create(device, data, "particle cube"));
    // The host's part: the prepare barriers in a list of their own, then MarkReady after the submit.
    device->BeginFrame();
    rhi::CommandList* list = device->CreateCommandList();
    list->Begin();
    mesh->RecordPrepare(list);
    list->End();
    rhi::CommandList* lists[] = {list};
    REQUIRE(device->Submit(lists, 1) != 0);
    device->EndFrame();
    device->WaitIdle();
    mesh->MarkReady();
    return mesh;
}

// Draws hand-made particles as meshes over a black empty scene; the host's MarkReady follows the submit.
PassFrame DrawMeshes(Rig& rig, ParticlePass& pass, const Camera& cam, const HandParticle* hand, u32 n,
                     const particles::LookDesc& look, particles::BlendMode blend, const renderer::GpuMeshPtr& mesh,
                     const renderer::GpuTexturePtr& texture = renderer::GpuTexturePtr(), bool through_ring = false)
{
    RenderScene scene(RenderSceneDesc{});
    const particles::ParticleBuffer buffer = HandBuffer(hand, n);
    particles::EmitterDesc d;
    d.capacity = 16;
    ParticleDraw draw;
    draw.desc = &d;
    draw.blend = blend;
    draw.look = look;
    draw.texture = texture;
    draw.mesh = mesh;
    GpuParticleBuffer ring;
    rhi::ResourceState ring_state = rhi::ResourceState::CopyDst;
    if (through_ring)
    {
        GpuParticleBufferConfig config;
        config.capacity = 16;
        REQUIRE(ring.Init(nullptr, rig.device, config) == particles::Status::Ok);
        REQUIRE(FillRing(rig.device, ring, buffer, &draw.record));
        draw.gpu = &ring;
        draw.ring_state = &ring_state;
    }
    else
    {
        draw.cpu = &buffer;
    }
    PassFrame frame = RenderParticles(rig, scene, cam, pass, &draw, 1);
    REQUIRE(frame.added);
    return Move(frame);
}

// The pixel extent of a cube of half-extents `half` (x, y, z in the mesh's own axes), turned by the axes ax, ay, az and
// placed at `position`.
LitBox ModelCube(const Camera& cam, const Vec3& position, const Vec3& half, const Vec3& ax, const Vec3& ay,
                 const Vec3& az)
{
    LitBox box;
    for (int i = 0; i < 8; ++i)
    {
        const Vec3 local((i & 1) ? half.x : -half.x, (i & 2) ? half.y : -half.y, (i & 4) ? half.z : -half.z);
        const Vec3 w = position + ax * local.x + ay * local.y + az * local.z;
        const Vec4 c = cam.ViewProjection() * Vec4(w.x, w.y, w.z, 1.0f);
        const u32 px = static_cast<u32>((c.x / c.w * 0.5f + 0.5f) * static_cast<f32>(kW));
        const u32 py = static_cast<u32>((c.y / c.w * 0.5f + 0.5f) * static_cast<f32>(kH));
        box.x0 = px < box.x0 ? px : box.x0;
        box.y0 = py < box.y0 ? py : box.y0;
        box.x1 = px > box.x1 ? px : box.x1;
        box.y1 = py > box.y1 ? py : box.y1;
        box.count = 1;
    }
    return box;
}

u32 Diff(u32 a, u32 b)
{
    return a > b ? a - b : b - a;
}

}  // namespace

TEST_CASE("Particle pass: a mesh particle is placed, turned and stretched like the model says",
          "[particles_render][gpu]")
{
    FOR_EACH_GPU_BACKEND(api)
    {
        PassDevice pd(api);
        Rig rig;
        REQUIRE(rig.Create(pd.device.Get()));
        ParticlePass pass;
        REQUIRE(pass.Init(nullptr, pd.device.Get()) == particles::Status::Ok);
        const Camera front = FrontCamera(Vec3(0, 0, 5), Vec3(0, 0, 0));
        const renderer::GpuMeshPtr cube = CubeMesh(pd.device.Get(), 1.0f);
        const Vec3 X(1, 0, 0);
        const Vec3 Y(0, 1, 0);
        const Vec3 Z(0, 0, 1);

        SECTION("a cube of size two fills the box the projection of its corners gives, in the particle's colour")
        {
            const HandParticle hand[1] = {{Vec3(0.5f, -0.25f, 0), 2.0f, 0.0f, {1, 0.5f, 0.25f, 1}}};
            const PassFrame frame = DrawMeshes(rig, pass, front, hand, 1, particles::LookDesc(),
                                               particles::BlendMode::Additive, cube);
            CHECK(frame.stats.mesh_draws == 1);
            const LitBox box = LitBoxOf(frame);
            const LitBox model = ModelCube(front, hand[0].position, Vec3(1, 1, 1), X, Y, Z);
            INFO("box " << box.x0 << "," << box.y0 << " - " << box.x1 << "," << box.y1 << " model " << model.x0 << ","
                        << model.y0 << " - " << model.x1 << "," << model.y1);
            REQUIRE(box.count > 100);
            CHECK(Diff(box.x0, model.x0) <= 2);
            CHECK(Diff(box.x1, model.x1) <= 2);
            CHECK(Diff(box.y0, model.y0) <= 2);
            CHECK(Diff(box.y1, model.y1) <= 2);
            const Pixel p = Project(front, hand[0].position);
            CHECK(Abs(frame.At(p.x, p.y, 0) - 1.0f) < 0.02f);
            CHECK(Abs(frame.At(p.x, p.y, 1) - 0.5f) < 0.02f);
            CHECK(Abs(frame.At(p.x, p.y, 2) - 0.25f) < 0.02f);
        }

        SECTION("the rotation turns the cube about the world's Y axis")
        {
            const f32 angle = 0.6f;
            const HandParticle hand[1] = {{Vec3(0, 0, 0), 2.0f, angle, {1, 1, 1, 1}}};
            const PassFrame frame = DrawMeshes(rig, pass, front, hand, 1, particles::LookDesc(),
                                               particles::BlendMode::Additive, cube);
            const LitBox box = LitBoxOf(frame);
            const LitBox model = ModelCube(front, hand[0].position, Vec3(1, 1, 1), Vec3(Cos(angle), 0, -Sin(angle)), Y,
                                           Vec3(Sin(angle), 0, Cos(angle)));
            const LitBox unturned = ModelCube(front, hand[0].position, Vec3(1, 1, 1), X, Y, Z);
            INFO("box " << box.x0 << "-" << box.x1 << " model " << model.x0 << "-" << model.x1);
            REQUIRE(box.count > 100);
            CHECK(Diff(box.x0, model.x0) <= 2);
            CHECK(Diff(box.x1, model.x1) <= 2);
            CHECK(Diff(box.y0, model.y0) <= 2);
            CHECK(Diff(box.y1, model.y1) <= 2);
            CHECK(model.Width() > unturned.Width() + 2);  // the model really is wider: the check is not vacuous
        }

        SECTION("the velocity alignment points +Z along the velocity and stretches it")
        {
            particles::LookDesc look;
            look.alignment = particles::ParticleAlignment::Velocity;
            look.stretch = 0.5f;
            look.stretch_limit = 3.0f;
            const HandParticle hand[1] = {{Vec3(0, 0, 0), 1.0f, 0.0f, {1, 1, 1, 1}, Vec3(4, 0, 0)}};
            const PassFrame frame = DrawMeshes(rig, pass, front, hand, 1, look, particles::BlendMode::Additive, cube);
            const LitBox box = LitBoxOf(frame);
            // z along +x (x0 = reference y cross z = (0,0,-1)... the basis of the shader), grown threefold along it.
            const Vec3 z(1, 0, 0);
            const Vec3 x0 = Vec3(0, 0, -1);  // normalize(cross((0,1,0), (1,0,0)))
            const Vec3 y0 = Vec3(0, 1, 0);   // cross(z, x0)
            const LitBox model = ModelCube(front, hand[0].position, Vec3(0.5f, 0.5f, 1.5f), x0, y0, z);
            INFO("box " << box.x0 << "-" << box.x1 << " model " << model.x0 << "-" << model.x1);
            REQUIRE(box.count > 50);
            CHECK(Diff(box.x0, model.x0) <= 2);
            CHECK(Diff(box.x1, model.x1) <= 2);
            CHECK(Diff(box.y0, model.y0) <= 2);
            CHECK(Diff(box.y1, model.y1) <= 2);
            CHECK(box.Width() > box.Height() * 2);
        }

        SECTION("back faces are culled: a half-transparent cube shows its front face once")
        {
            const HandParticle hand[1] = {{Vec3(0, 0, 0), 2.0f, 0.0f, {1, 1, 1, 0.5f}}};
            const PassFrame frame = DrawMeshes(rig, pass, front, hand, 1, particles::LookDesc(),
                                               particles::BlendMode::Alpha, cube);
            CHECK(Abs(frame.At(32, 32, 0) - 0.5f) < 0.02f);  // 0.75 if the back face were drawn too
        }

        SECTION("the GPU ring and the CPU feed draw the same cube")
        {
            const HandParticle hand[2] = {{Vec3(-0.6f, 0, 0), 1.0f, 0.3f, {1, 0.2f, 0.2f, 1}},
                                          {Vec3(0.6f, 0.2f, -1.0f), 1.2f, 1.0f, {0.2f, 0.4f, 1, 1}}};
            const PassFrame cpu = DrawMeshes(rig, pass, front, hand, 2, particles::LookDesc(),
                                             particles::BlendMode::Additive, cube);
            const PassFrame gpu = DrawMeshes(rig, pass, front, hand, 2, particles::LookDesc(),
                                             particles::BlendMode::Additive, cube, renderer::GpuTexturePtr(), true);
            REQUIRE(cpu.accum.Size() == gpu.accum.Size());
            u32 differing = 0;
            for (u32 i = 0; i < kW * kH * 4; ++i)
            {
                differing += cpu.accum[i] != gpu.accum[i] ? 1 : 0;
            }
            CHECK(differing == 0);
            CHECK(LitBoxOf(cpu).count > 100);
        }

        SECTION("two emitters share one mesh, and a mesh that was never prepared is not drawn")
        {
            const HandParticle left[1] = {{Vec3(-1.0f, 0, 0), 1.0f, 0.0f, {1, 0, 0, 1}}};
            const HandParticle right[1] = {{Vec3(1.0f, 0, 0), 1.0f, 0.0f, {0, 0, 1, 1}}};
            RenderScene scene(RenderSceneDesc{});
            const particles::ParticleBuffer a = HandBuffer(left, 1);
            const particles::ParticleBuffer b = HandBuffer(right, 1);
            particles::EmitterDesc d;
            d.capacity = 16;
            ParticleDraw draws[2];
            for (ParticleDraw& draw : draws)
            {
                draw.desc = &d;
                draw.blend = particles::BlendMode::Additive;
                draw.mesh = cube;
            }
            draws[0].cpu = &a;
            draws[1].cpu = &b;
            PassFrame frame = RenderParticles(rig, scene, front, pass, draws, 2);
            CHECK(frame.stats.mesh_draws == 2);
            CHECK(frame.At(Project(front, left[0].position).x, 32, 0) > 0.9f);
            CHECK(frame.At(Project(front, right[0].position).x, 32, 2) > 0.9f);
            renderer::MeshData data;
            REQUIRE(renderer::MakeCubeMesh(1.0f, &data) == nullptr);
            renderer::GpuMeshPtr unprepared = MakeShared<renderer::GpuMesh>();
            REQUIRE(unprepared->Create(pd.device.Get(), data, "unprepared cube"));
            draws[0].mesh = unprepared;
            frame = RenderParticles(rig, scene, front, pass, draws, 2);
            CHECK(frame.stats.mesh_draws == 1);
            CHECK(frame.stats.skipped == 1);
            draws[1].mesh = unprepared;
            draws[0].mesh = cube;
            pd.device->WaitIdle();
        }

        SECTION("a mesh that cannot be drawn skips the draw, and a quad draw still works after it")
        {
            const HandParticle hand[1] = {{Vec3(0, 0, 0), 2.0f, 0.0f, {1, 1, 1, 1}}};
            RenderScene scene(RenderSceneDesc{});
            const particles::ParticleBuffer buffer = HandBuffer(hand, 1);
            particles::EmitterDesc d;
            d.capacity = 16;
            ParticleDraw draw;
            draw.desc = &d;
            draw.blend = particles::BlendMode::Additive;
            draw.cpu = &buffer;
            draw.mesh = MakeShared<renderer::GpuMesh>();  // empty: not valid
            PassFrame frame = RenderParticles(rig, scene, front, pass, &draw, 1);
            CHECK(!frame.added);
            CHECK(frame.stats.skipped == 1);
            CHECK(frame.stats.draws == 0);
            draw.mesh = renderer::GpuMeshPtr();
            frame = RenderParticles(rig, scene, front, pass, &draw, 1);
            CHECK(frame.added);
            CHECK(LitBoxOf(frame).count > 100);
        }
        pd.device->WaitIdle();
    }
}

TEST_CASE("Particle pass: a mesh reads the sprite texture through its uv, and a reset rebuilds the mesh pipelines",
          "[particles_render][gpu]")
{
    FOR_EACH_GPU_BACKEND(api)
    {
        PassDevice pd(api);
        Rig rig;
        REQUIRE(rig.Create(pd.device.Get()));
        ParticlePass pass;
        REQUIRE(pass.Init(nullptr, pd.device.Get()) == particles::Status::Ok);
        const Camera front = FrontCamera(Vec3(0, 0, 5), Vec3(0, 0, 0));
        const renderer::GpuMeshPtr cube = CubeMesh(pd.device.Get(), 1.0f);
        const renderer::GpuTexturePtr tiles = FourTileTexture(pd.device.Get());
        REQUIRE(tiles);
        // A 2 x 2 flipbook with one cycle, at age 0: the first tile (red) covers the whole face of the cube.
        particles::LookDesc look;
        look.flipbook.columns = 2;
        look.flipbook.rows = 2;
        const HandParticle hand[1] = {{Vec3(0, 0, 0), 2.0f, 0.0f, {1, 1, 1, 1}}};
        PassFrame frame = DrawMeshes(rig, pass, front, hand, 1, look, particles::BlendMode::Additive, cube, tiles);
        CHECK(Abs(frame.At(32, 32, 0) - 1.0f) < 0.1f);
        CHECK(frame.At(32, 32, 1) < 0.1f);
        CHECK(frame.At(32, 32, 2) < 0.1f);

        // The pass released and rebuilt (as a reset does): the mesh pipelines come back on the next draw.
        pass.Release();
        REQUIRE(pass.Recreate(pd.device.Get()));
        frame = DrawMeshes(rig, pass, front, hand, 1, look, particles::BlendMode::Additive, cube, tiles);
        CHECK(Abs(frame.At(32, 32, 0) - 1.0f) < 0.1f);
        pd.device->WaitIdle();
    }
}

TEST_CASE("Particle pass: a ribbon follows a circling particle without a gap, from either simulator",
          "[particles_render][gpu]")
{
    FOR_EACH_GPU_BACKEND(api)
    {
        PassDevice pd(api);
        Rig rig;
        REQUIRE(rig.Create(pd.device.Get()));
        ParticlePass pass;
        REQUIRE(pass.Init(nullptr, pd.device.Get()) == particles::Status::Ok);
        // One particle pulled towards a point 1 m to its side at speed squared over radius: a circle facing the camera.
        particles::EmitterDesc d;
        d.capacity = 4;
        d.lifetime = {10.0f, 10.0f};
        d.spawn.rate = 0.0f;
        d.spawn.bursts[0].count = 1;
        d.spawn.burst_count = 1;
        d.spawn.looping = false;
        d.shape.kind = particles::ShapeKind::Edge;
        d.shape.extent = Vec3(0.0f, 0.0f, 0.0f);
        d.speed = {3.0f, 3.0f};
        d.size = {0.25f, 0.25f};
        d.force_count = 1;
        d.forces[0].kind = particles::ForceKind::Attractor;
        d.forces[0].origin = Vec3(0.0f, -1.0f, 0.0f);
        d.forces[0].strength = 9.0f;
        d.forces[0].radius = 100.0f;
        d.trail.points = 16;
        d.trail.step = 0.05f;
        REQUIRE(d.Validate() == particles::Status::Ok);
        particles::CpuEmitterState cpu;
        REQUIRE(particles::CpuEmitterState::Create(d, &cpu) == particles::Status::Ok);
        particles::StepParams sp;
        sp.emitter_position = Vec3(0.0f, 1.0f, 0.0f);
        particles::StepEmitter(&cpu, d, sp);  // the spawn
        cpu.buffer.velocity_x[0] = 3.0f;      // sideways, so the pull turns it into a circle
        cpu.buffer.velocity_y[0] = 0.0f;
        cpu.buffer.velocity_z[0] = 0.0f;
        for (u32 k = 0; k < 40; ++k)
        {
            particles::StepEmitter(&cpu, d, sp);
        }
        const particles::ParticleBuffer& b = cpu.buffer;
        REQUIRE(b.count == 1);
        REQUIRE(Abs(b.position_x[0]) > 0.5f);
        REQUIRE(b.position_y[0] < 0.5f);

        const Camera front = FrontCamera(Vec3(0, 0, 5), Vec3(0, 0, 0));
        RenderScene scene(RenderSceneDesc{});
        ParticleDraw draw;
        draw.desc = &d;
        draw.blend = particles::BlendMode::Additive;
        draw.cpu = &cpu.buffer;
        draw.look.trail_tail_width = 1.0f;
        draw.look.trail_tail_alpha = 1.0f;
        const PassFrame frame = RenderParticles(rig, scene, front, pass, &draw, 1);
        REQUIRE(frame.added);
        CHECK(frame.stats.trail_draws == 1);

        // Every point of the path between two remembered positions is covered: the samples and the midpoints between
        // them.
        const u32 newest = b.ticks[0] / b.trail_stride;
        REQUIRE(newest == 13);  // 40 updates, 3 a sample: all of samples 0 to 13 are kept
        Vec3 previous(b.position_x[0], b.position_y[0], b.position_z[0]);
        u32 checked = 0;
        for (u32 k = newest + 1; k-- > 0;)
        {
            const u32 at = (k % b.trail_points) * b.capacity;
            const Vec3 sample(b.trail_x[at], b.trail_y[at], b.trail_z[at]);
            for (const Vec3& point : {(previous + sample) * 0.5f, (previous * 3.0f + sample) * 0.25f})
            {
                const Vec4 c = front.ViewProjection() * Vec4(point.x, point.y, point.z, 1.0f);
                const u32 x = static_cast<u32>((c.x / c.w * 0.5f + 0.5f) * static_cast<f32>(kW));
                const u32 y = static_cast<u32>((c.y / c.w * 0.5f + 0.5f) * static_cast<f32>(kH));
                INFO("sample " << k << " pixel " << x << " " << y);
                CHECK(frame.At(x, y, 0) > 0.5f);
                ++checked;
            }
            previous = sample;
        }
        CHECK(checked == 28);
        const LitBox box = LitBoxOf(frame);
        CHECK(box.count < kW * kH / 3);  // a ribbon, not a filled disc

        // The same history in a GPU buffer draws the same picture.
        GpuParticleBufferConfig config;
        config.capacity = d.capacity;
        config.lifetime_max = 10.0f;
        config.trail = d.trail;
        GpuParticleBuffer buffer;
        REQUIRE(buffer.Init(nullptr, pd.device.Get(), config) == particles::Status::Ok);
        SpawnRecord record;
        REQUIRE(FillRing(pd.device.Get(), buffer, b, &record));
        ParticleDraw gpu = draw;
        gpu.cpu = nullptr;
        gpu.gpu = &buffer;
        gpu.record = record;
        const PassFrame other = RenderParticles(rig, scene, front, pass, &gpu, 1);
        REQUIRE(other.added);
        u32 different = 0;
        for (u32 i = 0; i < kW * kH * 4; i += 4)
        {
            different += Abs(HalfToFloat(other.accum[i]) - HalfToFloat(frame.accum[i])) > 0.01f ? 1 : 0;
        }
        CHECK(different == 0);

        // A buffer made without the trail is not read as one with it.
        config.trail = particles::TrailDesc();
        REQUIRE(buffer.Init(nullptr, pd.device.Get(), config) == particles::Status::Ok);
        const PassFrame skipped = RenderParticles(rig, scene, front, pass, &gpu, 1);
        CHECK(!skipped.added);
        CHECK(skipped.stats.skipped == 1);
        pd.device->WaitIdle();
    }
}

TEST_CASE("Particle pass: a full ribbon keeps its length, and a standing piece of one has no area",
          "[particles_render][gpu]")
{
    FOR_EACH_GPU_BACKEND(api)
    {
        PassDevice pd(api);
        Rig rig;
        REQUIRE(rig.Create(pd.device.Get()));
        ParticlePass pass;
        REQUIRE(pass.Init(nullptr, pd.device.Get()) == particles::Status::Ok);
        const Camera front = FrontCamera(Vec3(0, 0, 5), Vec3(0, 0, 0));
        RenderScene scene(RenderSceneDesc{});
        auto pixel = [&front](const PassFrame& f, const Vec3& point)
        {
            const Vec4 c = front.ViewProjection() * Vec4(point.x, point.y, point.z, 1.0f);
            return f.At(static_cast<u32>((c.x / c.w * 0.5f + 0.5f) * static_cast<f32>(kW)),
                        static_cast<u32>((c.y / c.w * 0.5f + 0.5f) * static_cast<f32>(kH)), 0);
        };
        // Draws one particle at `head` whose trail took `samples` and has run `ticks` steps, three steps a sample.
        auto draw_trail = [&](u32 points, u32 ticks, const Vec3& head, const Vec3* samples, u32 count, f32 size)
        {
            particles::ParticleBuffer b;
            REQUIRE(particles::ParticleBuffer::Create(1, &b, points) == particles::Status::Ok);
            b.position_x[0] = head.x;
            b.position_y[0] = head.y;
            b.lifetime[0] = 10.0f;
            b.inv_lifetime[0] = 0.1f;
            b.size[0] = size;
            b.colour_r[0] = 1.0f;
            b.colour_a[0] = 1.0f;
            b.ticks[0] = ticks;
            b.trail_stride = 3;
            for (u32 k = 0; k < count; ++k)
            {
                b.trail_x[k % points] = samples[k].x;
                b.trail_y[k % points] = samples[k].y;
            }
            b.count = 1;
            particles::EmitterDesc d;
            d.capacity = 1;
            d.trail.points = points;
            ParticleDraw draw;
            draw.desc = &d;
            draw.blend = particles::BlendMode::Additive;
            draw.cpu = &b;
            draw.look.trail_tail_width = 1.0f;
            draw.look.trail_tail_alpha = 1.0f;
            return RenderParticles(rig, scene, front, pass, &draw, 1);
        };

        // Two positions kept, two steps after the second sample: the tail has moved two thirds of the way up.
        const Vec3 moving[2] = {Vec3(-1.5f, 0, 0), Vec3(0, 0, 0)};
        const PassFrame slid = draw_trail(2, 5, Vec3(1.0f, 0, 0), moving, 2, 0.3f);
        CHECK(pixel(slid, Vec3(-0.25f, 0, 0)) > 0.5f);
        CHECK(pixel(slid, Vec3(-1.0f, 0, 0)) < 0.1f);

        // A particle that came from the left and has stood at the origin for two samples: nothing to its right.
        const Vec3 stuck[4] = {Vec3(-1.5f, 0, 0), Vec3(0, 0, 0), Vec3(0, 0, 0), Vec3(0, 0, 0)};
        const PassFrame standing = draw_trail(8, 9, Vec3(0, 0, 0), stuck, 4, 1.0f);
        CHECK(pixel(standing, Vec3(-0.75f, 0, 0)) > 0.5f);
        CHECK(pixel(standing, Vec3(0.2f, 0.1f, 0)) < 0.1f);
        CHECK(pixel(standing, Vec3(0.2f, -0.1f, 0)) < 0.1f);
        pd.device->WaitIdle();
    }
}

TEST_CASE("Particle pass: a lit particle is a ball in the frame's lights, and an unlit one ignores them",
          "[particles_render][gpu]")
{
    FOR_EACH_GPU_BACKEND(api)
    {
        PassDevice pd(api);
        Rig rig;
        REQUIRE(rig.Create(pd.device.Get()));
        ParticlePass pass;
        REQUIRE(pass.Init(nullptr, pd.device.Get()) == particles::Status::Ok);
        const Camera front = FrontCamera(Vec3(0, 0, 5), Vec3(0, 0, 0));
        RenderScene scene(RenderSceneDesc{});
        const HandParticle hand[1] = {{Vec3(0, 0, 0), 3.0f, 0.0f, {1.0f, 1.0f, 1.0f, 1.0f}}};
        const particles::ParticleBuffer buffer = HandBuffer(hand, 1);
        particles::EmitterDesc d;
        d.capacity = 16;
        ParticleDraw draw;
        draw.desc = &d;
        draw.blend = particles::BlendMode::Additive;
        draw.cpu = &buffer;
        auto render = [&](const ParticleLighting& lighting)
        {
            ParticleView view = MakeParticleView(front);
            view.lighting = lighting;
            return RenderParticlesView(rig, scene, front, view, pass, &draw, 1);
        };
        // A sun from the right.
        ParticleLighting sun;
        sun.ambient = Vec3(0, 0, 0);
        sun.sun_direction = Vec3(1, 0, 0);
        sun.sun_radiance = Vec3(1, 1, 1);

        PassFrame frame = render(sun);
        CHECK(frame.stats.lit_draws == 0);
        CHECK(Abs(frame.At(22, 32, 0) - 1.0f) < 0.01f);
        CHECK(Abs(frame.At(42, 32, 0) - 1.0f) < 0.01f);

        draw.look.lit = true;
        frame = render(sun);
        CHECK(frame.stats.lit_draws == 1);
        CHECK(frame.At(42, 32, 0) > 0.7f);                        // toward the sun
        CHECK(frame.At(22, 32, 0) < 0.25f);                       // away from it
        CHECK(frame.At(32, 32, 0) > frame.At(22, 32, 0) + 0.1f);  // the wrap: the middle is between
        CHECK(Abs(frame.At(32, 32, 0) - 1.0f / 3.0f) < 0.08f);    // (0 + 0.5) / 1.5

        frame = render(ParticleLighting());  // white ambient: as unlit
        CHECK(Abs(frame.At(22, 32, 0) - 1.0f) < 0.01f);

        // A green point light to the left of the ball and no other light.
        ParticleLighting lamp;
        lamp.ambient = Vec3(0, 0, 0);
        lamp.point_count = 1;
        lamp.points[0] = {Vec3(-3, 0, 0), 20.0f, Vec3(0, 20, 0)};
        frame = render(lamp);
        CHECK(frame.At(22, 32, 1) > frame.At(42, 32, 1) + 0.5f);
        CHECK(frame.At(22, 32, 0) < 0.01f);

        // Emissive: intensity 4 is over white in the light target, and the tone map clips the strong channel while the
        // weak one keeps the hue.
        draw.look.lit = false;
        draw.look.intensity = 4.0f;
        draw.look.tint = Vec3(1.0f, 0.3f, 0.05f);
        frame = render(sun);
        CHECK(Abs(frame.At(32, 32, 0) - 4.0f) < 0.05f);
        CHECK(renderer::TonemapAces(frame.At(32, 32, 0)) > 0.97f);
        CHECK(renderer::TonemapAces(frame.At(32, 32, 2)) < 0.35f);
        pd.device->WaitIdle();
    }
}

TEST_CASE("Particle lighting: the scene's ambient, sun and nearest point lights", "[particles_render]")
{
    RenderScene scene(RenderSceneDesc{});
    Light light;
    light.type = LightType::Ambient;
    light.color = Vec3(0.1f, 0.2f, 0.3f);
    scene.AddLight(light);
    scene.AddLight(light);
    light.type = LightType::Directional;
    light.color = Vec3(1, 1, 1);
    light.intensity = 0.0f;  // switched off: not the sun
    light.direction = Vec3(1, 0, 0);
    scene.AddLight(light);
    light.type = LightType::Point;
    light.position = Vec3(0.5f, 0, 0);  // switched off and nearest: takes no slot
    scene.AddLight(light);
    light.type = LightType::Directional;
    light.intensity = 2.0f;
    light.direction = Vec3(0, 3, 0);
    scene.AddLight(light);
    light.type = LightType::Point;
    light.intensity = 1.0f;
    for (const f32 x : {9.0f, 2.0f, 7.0f, 1.0f, 5.0f, 3.0f})
    {
        light.position = Vec3(x, 0, 0);
        scene.AddLight(light);
    }
    const ParticleLighting out = MakeParticleLighting(scene, Vec3(0, 0, 0));
    CHECK(Abs(out.ambient.y - 0.4f) < 1.0e-6f);
    CHECK(out.sun_direction.y == 1.0f);
    CHECK(out.sun_radiance.x == 2.0f);
    REQUIRE(out.point_count == 4);
    CHECK(out.points[0].position.x == 1.0f);
    CHECK(out.points[1].position.x == 2.0f);
    CHECK(out.points[2].position.x == 3.0f);
    CHECK(out.points[3].position.x == 5.0f);
}

TEST_CASE("Particle pass: a local-space emitter's particles are drawn where the emitter is", "[particles_render][gpu]")
{
    FOR_EACH_GPU_BACKEND(api)
    {
        PassDevice pd(api);
        Rig rig;
        REQUIRE(rig.Create(pd.device.Get()));
        ParticlePass pass;
        REQUIRE(pass.Init(nullptr, pd.device.Get()) == particles::Status::Ok);
        const Camera front = FrontCamera(Vec3(0, 0, 5), Vec3(0, 0, 0));
        RenderScene scene(RenderSceneDesc{});
        const HandParticle hand[1] = {{Vec3(0, 0, 0), 0.6f, 0.0f, {1.0f, 1.0f, 1.0f, 1.0f}}};
        const particles::ParticleBuffer buffer = HandBuffer(hand, 1);
        particles::EmitterDesc d;
        d.capacity = 16;
        ParticleDraw draw;
        draw.desc = &d;
        draw.blend = particles::BlendMode::Additive;
        draw.cpu = &buffer;
        PassFrame frame = RenderParticles(rig, scene, front, pass, &draw, 1);
        CHECK(frame.At(32, 32, 0) > 0.9f);
        CHECK(frame.At(45, 32, 0) < 0.01f);
        draw.origin = Vec3(1.2f, 0.0f, 0.0f);
        frame = RenderParticles(rig, scene, front, pass, &draw, 1);
        CHECK(frame.At(32, 32, 0) < 0.01f);
        CHECK(frame.At(45, 32, 0) > 0.9f);
        pd.device->WaitIdle();
    }
}

TEST_CASE("Particle pass: a reset onto a device without the drawn sample count builds again", "[particles_render]")
{
    rhi::NullDeviceOptions options;
    options.caps.sample_counts = 1 | 4 | 8;
    rhi::NullDevicePtr first = rhi::CreateNullDevice(options);
    options.caps.sample_counts = 1 | 4;
    rhi::NullDevicePtr second = rhi::CreateNullDevice(options);
    {
        ParticlePass pass;
        REQUIRE(pass.Init(nullptr, first.Get()) == particles::Status::Ok);
        const HandParticle hand[1] = {{Vec3(0, 0, 0), 0.8f, 0.0f, {1, 1, 1, 1}}};
        const particles::ParticleBuffer buffer = HandBuffer(hand, 1);
        particles::EmitterDesc d;
        d.capacity = 16;
        ParticleDraw draw;
        draw.desc = &d;
        draw.cpu = &buffer;
        pass.Prepare(MakeParticleView(FrontCamera(Vec3(0, 0, 5), Vec3(0, 0, 0))), &draw, 1, 0);

        ArenaAllocator arena(1 << 20);
        RenderGraph graph(&arena, RenderGraphDesc{});
        rhi::TextureDesc td;
        td.width = 16;
        td.height = 16;
        td.samples = 8;
        td.format = rhi::Format::D32_Float;
        td.usage = rhi::TextureUsage::DepthAttachment | rhi::TextureUsage::Sampled;
        GBufferTargets targets;
        targets.samples = 8;
        targets.depth = graph.CreateTexture("depth", td);
        td.format = renderer::kLightAccumFormat;
        td.usage = rhi::TextureUsage::ColorAttachment | rhi::TextureUsage::Sampled;
        CHECK(pass.AddToGraph(&graph, targets, graph.CreateTexture("accum", td)));

        pass.Release();
        CHECK(pass.Recreate(second.Get()));
        CHECK(pass.Live());
        pass.Release();
    }
    CHECK(first->ErrorCount() == 0);
    CHECK(second->ErrorCount() == 0);
}
