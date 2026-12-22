#pragma once

// What the night scene looks like: the ground, the mound and the ball in the G-buffer, the campfire's light, and the
// particles drawn after the lighting from whichever simulator has them.

#include "containers/unique_ptr.h"
#include "containers/vector.h"
#include "demo_world.h"
#include "particles_render/gpu_world_backend.h"
#include "particles_render/particle_draws.h"
#include "particles_render/particle_pass.h"
#include "renderer/camera.h"
#include "renderer/device_resources.h"
#include "renderer/gbuffer.h"
#include "renderer/material.h"
#include "renderer/mesh.h"
#include "renderer/render_scene.h"
#include "renderer/scene_frame.h"
#include "renderer/texture.h"
#include "rhi/device.h"

namespace particles_demo
{

/// Records and submits the steps the world has planned on the GPU since the last call. Call it inside a frame.
void SubmitSteps(rhi::Device* device, particles_render::GpuWorldBackend* backend);

/// The night camera.
renderer::Camera DemoCamera(f32 aspect);

class DemoGpu
{
public:
    DemoGpu() = default;
    ~DemoGpu() { Destroy(); }
    DemoGpu(const DemoGpu&) = delete;
    DemoGpu& operator=(const DemoGpu&) = delete;

    /// Makes the scene and the particle pass and puts the pass into the frame. `resources` may be null (no resets);
    /// `backend` may be null (every emitter on the CPU).
    bool Create(rhi::Device* device, renderer::DeviceResources* resources, renderer::SceneFrame* frame,
                DemoWorld* world, particles_render::GpuWorldBackend* backend);
    void Rebind(rhi::Device* device) { device_ = device; }
    void Destroy();

    /// Moves the ball to where the world has it.
    void Sync();

    const renderer::RenderScene& Scene() const { return *scene_; }
    particles_render::ParticlePass& Pass() { return pass_; }
    const char* Error() const { return error_; }

private:
    bool Fail(const char* what);
    static void Draw(const renderer::FrameContext& context, void* user, const renderer::GBufferTargets& targets,
                     renderer::GraphResource accum);
    static void Assets(void* user, const particles::EmitterEntry& entry, renderer::GpuTexturePtr* texture,
                       renderer::GpuMeshPtr* mesh);

    const char* error_ = "";
    rhi::Device* device_ = nullptr;
    DemoWorld* world_ = nullptr;
    particles_render::GpuWorldBackend* backend_ = nullptr;
    UniquePtr<renderer::RenderScene> scene_;
    renderer::GpuMesh ground_;
    renderer::GpuMesh sphere_;
    renderer::GpuTexturePtr sprite_;
    particles_render::ParticlePass pass_;
    Vector<particles_render::ParticleDraw> draws_;
    renderer::ObjectId ball_;
};

}  // namespace particles_demo
