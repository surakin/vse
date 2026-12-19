// Throwaway spike for Phase 31 Day 569 (not repo code): the cost of a particle step on the CPU and the GPU, the random
// source on both, the float equality, the atomic append. Vulkan, headless.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>

#include "rhi/rhi.h"
#include "rhi/vulkan/vulkan_device.h"
#include "sim_plain.inc"
#include "sim_precise.inc"
static bool g_precise = false;

using namespace vse;
using namespace vse::rhi;
using namespace vse::rhi::vulkan;
typedef std::chrono::steady_clock Clk;
static double Ms(Clk::time_point a)
{
    return std::chrono::duration<double, std::milli>(Clk::now() - a).count();
}

struct Push
{
    u32 n, mode, seed, stream;
    float dt, gravity, drag;
    u32 pad;
};

static u32 PHash(u32 seed, u32 idx, u32 stream)
{
    u32 x = seed ^ (idx * 0x9E3779B1u) ^ (stream * 0x85EBCA6Bu);
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}
static float PUnit(u32 seed, u32 idx, u32 stream)
{
    return static_cast<float>(PHash(seed, idx, stream) >> 8) * (1.0f / 16777216.0f);
}

struct Parts
{
    std::vector<float> p, v;
};  // 4 floats each
static void Spawn(Parts* s, u32 n, u32 seed)
{
    s->p.assign(n * 4, 0);
    s->v.assign(n * 4, 0);
    for (u32 i = 0; i < n; ++i)
    {
        float* p = &s->p[i * 4];
        float* v = &s->v[i * 4];
        p[0] = PUnit(seed, i, 0) - 0.5f;
        p[1] = 0.0f;
        p[2] = PUnit(seed, i, 1) - 0.5f;
        p[3] = 0.0f;
        v[0] = (PUnit(seed, i, 2) - 0.5f) * 4.0f;
        v[1] = 5.0f + PUnit(seed, i, 3) * 5.0f;
        v[2] = (PUnit(seed, i, 4) - 0.5f) * 4.0f;
        v[3] = 1000.0f + PUnit(seed, i, 5) * 2.0f;
    }
}
static void StepRange(Parts* s, u32 a, u32 b, float dt, float g, float drag)
{
    for (u32 i = a; i < b; ++i)
    {
        float* p = &s->p[i * 4];
        float* v = &s->v[i * 4];
        if (p[3] >= v[3])
        {
            continue;
        }
        v[1] = v[1] - g * dt;
        const float k = 1.0f - drag * dt;
        v[0] = v[0] * k;
        v[1] = v[1] * k;
        v[2] = v[2] * k;
        p[0] = p[0] + v[0] * dt;
        p[1] = p[1] + v[1] * dt;
        p[2] = p[2] + v[2] * dt;
        p[3] = p[3] + dt;
    }
}
static void StepMT(Parts* s, u32 n, u32 threads, float dt)
{
    if (threads == 1)
    {
        StepRange(s, 0, n, dt, 9.8f, 0.5f);
        return;
    }
    std::vector<std::thread> th;
    const u32 per = (n + threads - 1) / threads;
    for (u32 t = 0; t < threads; ++t)
    {
        th.emplace_back([=] { StepRange(s, t * per, std::min(n, (t + 1) * per), dt, 9.8f, 0.5f); });
    }
    for (auto& t : th)
    {
        t.join();
    }
}

struct Gpu
{
    DevicePtr dev;
    BindGroupLayoutHandle layout;
    PipelineHandle pipe;
    BufferHandle pv, vl, aux;
    BindGroupHandle group;
    u32 cap = 0;
    bool Init(u32 n, u64 aux_words)
    {
        cap = n;
        DeviceCreateInfo info;
        info.validation = ValidationSetting::Off;
        info.pipeline_cache = false;
        dev = VulkanDevice::Create(info);
        if (dev == nullptr)
        {
            return false;
        }
        ShaderDesc d;
        d.stage = ShaderStage::Compute;
        d.SetCode(g_precise ? SpirvBlob(kSim_precise, sizeof(kSim_precise) / 4)
                            : SpirvBlob(kSim_plain, sizeof(kSim_plain) / 4));
        ShaderHandle cs = dev->CreateShader(d);
        BindingDesc e[3] = {{0, BindingType::StorageBuffer, ShaderStage::Compute, 1, 16},
                            {1, BindingType::StorageBuffer, ShaderStage::Compute, 1, 16},
                            {2, BindingType::StorageBuffer, ShaderStage::Compute, 1, 4}};
        BindGroupLayoutDesc ld;
        ld.entries = rhi::Span<BindingDesc>(e, 3);
        layout = dev->CreateBindGroupLayout(ld);
        ComputePipelineDesc cp;
        cp.shader = cs;
        cp.bind_group_layouts[0] = layout;
        cp.bind_group_layout_count = 1;
        cp.push_constant_bytes = sizeof(Push);
        pipe = dev->CreateComputePipeline(cp);
        auto mk = [&](u64 bytes)
        {
            BufferDesc bd;
            bd.size = bytes;
            bd.usage = BufferUsage::Storage | BufferUsage::CopySrc | BufferUsage::CopyDst;
            bd.location = MemoryLocation::GpuOnly;
            return dev->CreateBuffer(bd);
        };
        pv = mk(u64(n) * 16);
        vl = mk(u64(n) * 16);
        aux = mk(aux_words * 4);
        BindGroupEntry g[3];
        for (u32 i = 0; i < 3; ++i)
        {
            g[i].binding = i;
        }
        g[0].buffer = pv;
        g[1].buffer = vl;
        g[2].buffer = aux;
        BindGroupDesc gd;
        gd.layout = layout;
        gd.entries = rhi::Span<BindGroupEntry>(g, 3);
        group = dev->CreateBindGroup(gd);
        return pipe.IsValid() && group.IsValid();
    }
    // Records `steps` dispatches of `mode` over n particles (mode 0 once first when spawn), returns wall ms for submit
    // + wait.
    double Run(u32 n, u32 mode, u32 steps, bool spawn_first, float dt, u32 seed = 7)
    {
        dev->BeginFrame();
        CommandList* l = dev->CreateCommandList();
        l->Begin();
        l->Barrier(pv, ResourceState::Undefined, ResourceState::ShaderWrite);
        l->Barrier(vl, ResourceState::Undefined, ResourceState::ShaderWrite);
        l->Barrier(aux, ResourceState::Undefined, ResourceState::ShaderWrite);
        l->SetPipeline(pipe);
        l->SetBindGroup(0, group);
        const u32 groups = (n + 63) / 64;
        auto dispatch = [&](u32 m)
        {
            Push p{n, m, seed, 1, dt, 9.8f, 0.5f, 0};
            l->SetPushConstants(0, &p, sizeof(p));
            l->Dispatch(groups, 1, 1);
        };
        if (spawn_first)
        {
            dispatch(0);
            l->Barrier(pv, ResourceState::ShaderWrite, ResourceState::ShaderWrite);
            l->Barrier(vl, ResourceState::ShaderWrite, ResourceState::ShaderWrite);
        }
        for (u32 s = 0; s < steps; ++s)
        {
            dispatch(mode);
            l->Barrier(pv, ResourceState::ShaderWrite, ResourceState::ShaderWrite);
            l->Barrier(vl, ResourceState::ShaderWrite, ResourceState::ShaderWrite);
            l->Barrier(aux, ResourceState::ShaderWrite, ResourceState::ShaderWrite);
        }
        l->Barrier(pv, ResourceState::ShaderWrite, ResourceState::CopySrc);
        l->Barrier(vl, ResourceState::ShaderWrite, ResourceState::CopySrc);
        l->Barrier(aux, ResourceState::ShaderWrite, ResourceState::CopySrc);
        l->End();
        CommandList* ls[] = {l};
        const auto t0 = Clk::now();
        dev->Submit(ls, 1);
        dev->EndFrame();
        dev->WaitIdle();
        return Ms(t0);
    }
};

int main(int argc, char** argv)
{
    const char* which = argc > 1 ? argv[1] : "all";
    g_precise = argc > 2 && !std::strcmp(argv[2], "precise");
    std::printf("shader: %s\n", g_precise ? "fp-mode precise" : "default");
    auto want = [&](const char* w) { return !std::strcmp(which, "all") || !std::strcmp(which, w); };
    const float dt = 1.0f / 60.0f;
    if (want("cpu"))
    {
        for (u32 n : {10000u, 100000u, 1000000u})
        {
            Parts s;
            Spawn(&s, n, 7);
            for (u32 th : {1u, 4u, 16u})
            {
                Spawn(&s, n, 7);
                StepMT(&s, n, th, dt);
                const auto t0 = Clk::now();
                for (int i = 0; i < 20; ++i)
                {
                    StepMT(&s, n, th, dt);
                }
                std::printf("cpu step n=%u threads=%u: %.3f ms per step\n", n, th, Ms(t0) / 20);
            }
        }
    }
    if (want("gpu"))
    {
        for (u32 n : {10000u, 100000u, 1000000u})
        {
            Gpu g;
            if (!g.Init(n, 1 + n))
            {
                std::printf("no gpu\n");
                return 1;
            }
            g.Run(n, 1, 4, true, dt);  // warm up
            const double t = g.Run(n, 1, 200, true, dt);
            std::printf("gpu step n=%u: %.4f ms per step (200 dispatches, submit+wait %.2f ms)\n", n, t / 200, t);
            const double t2 = g.Run(n, 2, 200, true, dt);
            std::printf("gpu step+append n=%u: %.4f ms per step\n", n, t2 / 200);
            // feed cost of the CPU fallback: upload 32 bytes (p,v) per particle per frame
            std::vector<float> data(u64(n) * 8, 1.0f);
            auto t0 = Clk::now();
            for (int i = 0; i < 20; ++i)
            {
                UploadTicket tk = g.dev->UploadBuffer(g.pv, 0, data.data(), u64(n) * 16);
                (void)tk;
                UploadTicket tk2 = g.dev->UploadBuffer(g.vl, 0, data.data(), u64(n) * 16);
                g.dev->WaitFence(tk2.fence, 1000000000ull);
            }
            std::printf("upload 32 B x n=%u: %.3f ms per frame\n", n, Ms(t0) / 20);
            g.dev->WaitIdle();
        }
    }
    if (want("rng"))
    {
        const u32 n = 10000000;
        Gpu g;
        if (!g.Init(64, n))
        {
            return 1;
        }
        // aux holds n words: dump from the shader (mode 3) in one dispatch over n; pv/vl are unused here.
        g.cap = n;
        g.Run(n, 3, 1, false, dt, 12345);
        std::vector<u32> out(n);
        g.dev->ReadbackBuffer(g.aux, 0, out.data(), u64(n) * 4);
        u32 bad = 0;
        for (u32 i = 0; i < n; ++i)
        {
            bad += out[i] != PHash(12345, i, 1);
        }
        std::printf("rng: %u of %u draws differ between C++ and Slang\n", bad, n);
        u32 fbad = 0;
        for (u32 i = 0; i < n; ++i)
        {
            const float a = static_cast<float>(out[i] >> 8) * (1.0f / 16777216.0f);
            fbad += a != PUnit(12345, i, 1);
        }
        std::printf("rng: %u float conversions differ\n", fbad);
    }
    if (want("equal"))
    {
        const u32 n = 100000;
        Gpu g;
        if (!g.Init(n, 1 + n))
        {
            return 1;
        }
        Parts c;
        Spawn(&c, n, 7);
        // the GPU spawn must equal the CPU spawn bit for bit (same integer hash, exact float conversions)
        g.Run(n, 1, 0, true, dt);
        std::vector<float> gp(n * 4), gv(n * 4);
        g.dev->ReadbackBuffer(g.pv, 0, gp.data(), u64(n) * 16);
        g.dev->ReadbackBuffer(g.vl, 0, gv.data(), u64(n) * 16);
        u32 sbad = 0;
        for (u32 i = 0; i < n * 4; ++i)
        {
            sbad += (gp[i] != c.p[i]) + (gv[i] != c.v[i]);
        }
        std::printf("spawn: %u of %u values differ from the CPU spawn\n", sbad, n * 8);
        for (u32 steps : {60u, 120u, 240u})
        {
            Spawn(&c, n, 7);
            for (u32 s = 0; s < steps; ++s)
            {
                StepMT(&c, n, 1, dt);
            }
            g.Run(n, 1, steps, true, dt);
            g.dev->ReadbackBuffer(g.pv, 0, gp.data(), u64(n) * 16);
            g.dev->ReadbackBuffer(g.vl, 0, gv.data(), u64(n) * 16);
            double maxp = 0, maxv = 0;
            u32 agebad = 0, over1e3 = 0;
            for (u32 i = 0; i < n; ++i)
            {
                for (int k = 0; k < 3; ++k)
                {
                    maxp = std::max(maxp, double(std::fabs(gp[i * 4 + k] - c.p[i * 4 + k])));
                    maxv = std::max(maxv, double(std::fabs(gv[i * 4 + k] - c.v[i * 4 + k])));
                }
                agebad += gp[i * 4 + 3] != c.p[i * 4 + 3];
                double d = 0;
                for (int k = 0; k < 3; ++k)
                {
                    d = std::max(d, double(std::fabs(gp[i * 4 + k] - c.p[i * 4 + k])));
                }
                over1e3 += d > 1e-3;
            }
            std::printf(
                "equal after %u steps: max |dp| %.3g m, max |dv| %.3g m/s, ages differing %u, particles over 1e-3 m: %u\n",
                steps, maxp, maxv, agebad, over1e3);
        }
    }
    return 0;
}
