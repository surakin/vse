#pragma once

// The navigation demo's picture: the level's triangles, the navigation mesh's outline (the module's own debug draw, as
// lines), the door and the crate, and every agent as a capsule-like blob coloured by what it is doing. It reads the
// `DemoWorld` and owns the renderer's scene; the world itself holds no renderer object.

#include "containers/shared_ptr.h"
#include "containers/unique_ptr.h"
#include "containers/vector.h"
#include "nav_demo_world.h"
#include "navigation/nav_debug.h"
#include "renderer/camera.h"
#include "renderer/device_resources.h"
#include "renderer/gbuffer.h"
#include "renderer/material.h"
#include "renderer/mesh.h"
#include "renderer/render_scene.h"
#include "rhi/rhi.h"
#include "types.h"

namespace nav_demo_view
{

using namespace vse;

/// What the picture shows.
struct ViewOptions
{
    renderer::DeviceResources* resources = nullptr;  ///< Registry the meshes register with, or null.
    u32 max_agents = 1024;  ///< The most agents drawn (the world holds none until its first step).
};

class NavScene
{
public:
    NavScene();
    ~NavScene();
    NavScene(const NavScene&) = delete;
    NavScene& operator=(const NavScene&) = delete;

    /// Makes the level's mesh, the materials, the light and the agents' objects (uploading, waiting for the GPU).
    /// Call it outside a frame; returns false, logging why, on failure.
    bool Create(rhi::Device* device, renderer::MaterialSystem* materials, const renderer::GBufferTemplates& templates,
                nav_demo::DemoWorld* world, const ViewOptions& options);
    /// Points the scene at the device a reset made.
    void Rebind(rhi::Device* device) { device_ = device; }
    /// Releases everything, idling the device first.
    void Destroy();

    /// Brings the objects in line with the world: agent places and colours, the door and the crate, and the mesh's
    /// outline when its revision changed (which needs the GPU idle: call it outside a frame).
    void Update(nav_demo::DemoWorld* world);
    /// Shows or hides the outline.
    void SetOutline(bool on);

    const renderer::RenderScene& Scene() const { return *scene_; }
    u32 ObjectCount() const { return scene_ ? scene_->ObjectCount() : 0; }
    /// Lines in the outline mesh now.
    u32 OutlineLines() const { return outline_lines_; }
    /// Turns the camera `angle` radians about the level's centre at `distance` metres, looking down.
    renderer::Camera Camera(f32 angle, f32 distance, f32 aspect) const;

private:
    bool BuildOutline(nav_demo::DemoWorld* world);
    bool Upload(renderer::GpuMeshPtr* mesh, const renderer::MeshData& data, const char* name);
    void Prepare(renderer::GpuMesh* mesh);

    rhi::Device* device_ = nullptr;
    renderer::DeviceResources* resources_ = nullptr;
    renderer::GpuMeshPtr level_;
    renderer::GpuMeshPtr box_;
    renderer::GpuMeshPtr blob_;
    renderer::GpuMeshPtr outline_;
    renderer::MaterialSystem* system_ = nullptr;  // the materials below belong to it
    renderer::MaterialId ids_[16];
    u32 materials_[16] = {};
    UniquePtr<renderer::RenderScene> scene_;
    renderer::ObjectId level_object_;
    renderer::ObjectId outline_object_;
    renderer::ObjectId crate_object_;
    renderer::ObjectId door_object_;
    Vector<renderer::ObjectId> agents_;
    Vector<u8> agent_look_;
    u32 revision_ = 0;
    u32 seen_revision_ = 0;  // the revision of the last update: the outline waits until the mesh stops changing
    u32 outline_lines_ = 0;
    bool outline_on_ = true;
    ViewOptions options_;
    Vector<nav_demo::DemoAgent> scratch_;
};

}  // namespace nav_demo_view
