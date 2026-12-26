# The Renderer

**Audience:** engine and game programmers who draw things. Read [The RHI](rhi.md) first for the device, buffers and command lists this page builds on.
**Covers:** the renderer core, resetting the device at run time the Direct3D 12 notes and the Metal notes.

The renderer turns a description of a world (objects with a mesh, a material and a position, plus lights, seen by a camera) into a picture. You do not call
Vulkan or Direct3D: you fill a scene, give the renderer a callback that says which passes to run, and it does the rest each frame.

A few words used throughout:

- A **pass** is one step of drawing a frame (fill the geometry targets, light them, map the result to the screen).
- A **render graph** is the list of passes for one frame, each saying which images it reads and writes. The renderer sorts them, drops the ones nobody needs and
  inserts the GPU synchronization (barriers) for you.
- A **G-buffer** is a set of images in which the geometry pass stores each pixel's material data (colour, normal, roughness, depth) so a later pass can light it.
  Drawing this way is called **deferred** rendering.
- **HDR** (high dynamic range) light may be brighter than 1.0. The **tonemap** pass squeezes it into the 0-1 range a screen can show.
- A **transient** resource is an image that exists for one frame only; the graph supplies it from a pool.

## At a glance

| I need | Use | Section |
|---|---|---|
| to draw a frame | `Renderer::RenderFrame` with a build callback | "Frames, parallel recording and the swapchain" |
| a mesh on the GPU | `MeshData` (CPU) and `GpuMesh` (GPU) | "Meshes, cameras and the scene" |
| objects and lights to draw | `RenderScene` | "Meshes, cameras and the scene" |
| a look for a surface | `MaterialSystem`: a template, then materials | "Materials" |
| the standard lit pipeline | `GBufferPass`, `LightingPass`, `TonemapPass` | "The G-buffer geometry pass", "Deferred lighting and the tonemap" |
| my own pass | `RenderGraph::AddPass` | "The render graph" |
| to change a graphics setting while running | `Renderer::ApplySettings` | "Changing settings at run time" |
| my own GPU-owning type to survive a device reset | `Recreatable` plus a registration | "Making my type survive a reset" |

## Reading order

- **Start here:** this introduction, "Overview", "Meshes, cameras and the scene", "Materials", "Frames, parallel recording and the swapchain", then
  "Rules & contracts", "Common mistakes" and the tutorial [From a Scene to a Lit Frame](../tutorials/hello-renderer.md).
- **When you write a pass:** "The render graph" and "The G-buffer geometry pass".
- **When you own GPU objects or change settings:** the reset checklist below, "Surviving a reset", "Changing settings at run time", "Device loss and recovery".
- **Reference and internals** (skip on a first read): "Deferred lighting and the tonemap" (the maths), "Point lights", "Vertex colors and primitive topology",
  "Barriers, imports and transient resources", "Failure behavior", "Performance notes", "Platform notes".

## Making my type survive a reset (checklist)

If your type owns device objects (buffers, textures, samplers, shaders, pipelines, bind groups), it must be able to make them again
when the device is replaced. Do these four things; "Surviving a reset" below has the details and a sample.

1. **Keep the CPU-side source** (pixels, mesh data, descriptors, or a loader that makes them), never only the GPU object.
2. **Register** with a `renderer::DeviceResources` at your tier (`renderer::tiers`), through a `renderer::ScopedRegistration` member.
3. **Implement `renderer::Recreatable`:** `Release` destroys your device objects and keeps the source; `Recreate` makes them again;
   `Live` says whether you hold them now.
4. **Never keep a handle past a frame** for anyone else; hold your owner (a `GpuMesh*`, a `GpuTexture*`) and read `Handle()` when you record.
   Bind textures to materials **by owner**, not by raw handle.

Then test it: reset the device with `tests/renderer/reset_rig.h` and compare `Device::Resources()` before and after
("Testing a reset" in the building-and-testing guide).

## Source of truth

- `engine/renderer/*.h`
- `docs/superpowers/specs/2026-11-04-renderer-design.md` (decisions R1-R11)

## API reference

Full reference: [The renderer](../reference/renderer.md).

- [[renderer::RenderLogV]] — logging on the render channel
- [[renderer::RendererName]] — identification of the library
- [[renderer::ShaderReflection]] — what a compiled shader says about itself (stage, bindings, block layouts, vertex inputs)
- [[renderer::BuildBindGroupLayout]] — a bind group layout from reflection
- [[renderer::BuildVertexLayout]] — a vertex layout from reflection
- [[renderer::ShaderPermutations]] — the key-to-module table of a permuted shader
- [[renderer::FindPermutation]] — choose a shader variant by key
- [[renderer::Camera]] — position, orientation and lens; view and projection matrices
- [[Frustum]] — the six planes of a view-projection, with sphere and box tests
- [[renderer::MeshData]] — CPU geometry with bounds; [[renderer::MakeCubeMesh]] and friends build shapes
- [[renderer::GpuMesh]] — a mesh's vertex and index buffers
- [[renderer::RenderScene]] — objects and lights with generation-checked ids, and [[renderer::RenderScene::Cull]]
- [[renderer::FrameResources]] — the per-frame and per-object buffers shaders read
- [[renderer::MaterialSystem]] — templates, materials, bind groups and the pipeline cache
- [[renderer::MaterialTemplateDesc]] — the shaders and fixed-function state of a template
- [[renderer::MakeDrawSortKey]] — the draw order: pipeline, then material, then mesh
- [[renderer::RenderGraph]] — passes and virtual resources, compiled into an ordered, culled schedule
- [[renderer::PassBuilder]] — declares what one pass reads and writes
- [[renderer::LightingPass]] — directional, ambient and point deferred lighting into an HDR target; [[renderer::TonemapPass]] brings it to the display
- [[renderer::GBufferPass]] — culls, sorts and draws the scene into the G-buffer; [[renderer::GBufferDebugView]] shows a layer

## Outline

### Overview

The renderer turns a [[renderer::RenderScene]] (objects with a mesh, a material and a transform, plus lights) and a
[[renderer::Camera]] into a picture on the RHI. Each frame, [[renderer::Renderer]] begins the device frame, calls your frame
callback to declare passes on a [[renderer::RenderGraph]], compiles the graph (which orders the passes, culls the unused ones and
inserts the barriers), records every pass, submits once and presents. The shipped pipeline is **deferred** (geometry first, lighting afterwards): a geometry pass fills a
G-buffer (albedo, normal, material parameters, depth), a lighting pass shades it from the lights (a full-screen pass for ambient and
directional light, one scissored sphere per point light), and a tonemap pass maps the HDR result to the target. Materials come from
Slang shaders described by reflection, so a material is a template plus parameters and textures, and its pipelines are built on
demand and cached. Nothing here names Vulkan; the Direct3D 12 and Metal backends plug in under the RHI.

Shader reflection (what a compiled shader says about its own inputs) is described in [Shaders](rhi-shaders.md#reflection-shaders-describe-themselves), and shader variants in [Shaders](rhi-shaders.md#permutations-one-source-several-modules).

### Meshes, cameras and the scene

A [[renderer::RenderScene]] is a fixed-capacity list of objects (a `GpuMesh`, a material index, a world matrix) and lights.
`AddObject` returns an id that carries a generation, so an id outliving its object is detected rather than reused.
`Cull` fills a caller-provided array with the slots of the objects that are not hidden and whose world-space bounds touch
the camera's [[Frustum]]; the array must hold `SlotCount()` entries. `FrameResources::WriteObjects` then packs
the world and normal matrices of exactly those slots into one buffer, and a draw picks its entry with `first_instance`.

The conventions are right-handed, Y up, camera looking down -Z, depth 0 at the near plane and 1 at the far plane.

```cpp compile standalone run
#include <cstdio>

#include "renderer/camera.h"
#include "renderer/render_scene.h"
#include "rhi/null/null_device.h"

using namespace vse;
using namespace vse::renderer;

int main() {
    rhi::NullDevicePtr device = rhi::CreateNullDevice();

    {
        MeshData data;
        if (MakeCubeMesh(1.0f, &data) != nullptr) return 1;
        GpuMesh mesh;
        if (!mesh.Create(device.Get(), data, "cube")) return 1;

        RenderScene scene(RenderSceneDesc{});
        RenderObjectDesc front;
        front.mesh = &mesh;
        front.transform = ModelMatrix(Vec3(0, 0, -10), 1.0f, 0.0f);
        RenderObjectDesc behind = front;
        behind.transform = ModelMatrix(Vec3(0, 0, 10), 1.0f, 0.0f);
        scene.AddObject(front);
        scene.AddObject(behind);

        Camera camera = MakeLookAtCamera(Vec3(0, 0, 0), Vec3(0, 0, -1), Vec3(0, 1, 0));
        u32 visible[2];
        u32 count = scene.Cull(Frustum::FromViewProjection(camera.ViewProjection()), visible, 2);
        std::printf("%u of %u objects visible\n", count, scene.ObjectCount());
    } // the mesh and scene go before the device

    device.Reset();
    return 0;
}
```

```output
1 of 2 objects visible
```

### Materials

A material is a shader permutation plus a parameter block and textures. A `MaterialSystem` holds templates (a vertex
module, a fragment module or permuted fragment shader, and render state) and materials made from them. Descriptor sets
follow one convention, which creation checks against the shaders' reflection:

| Set | Contents | Bound |
|---|---|---|
| 0 | `FrameData` uniform, binding 0 | once per pass |
| 1 | the material: one uniform block, sampled textures, samplers | when the material changes |
| 2 | the per-object storage buffer, binding 0 | once per pass |

Parameter names are the members of the set-1 uniform block; texture and sampler names are the shader's variable names. A
setter whose type or size does not match the reflected member returns false and logs, so a typo fails at the call and
not as a wrong color. Writes go to a CPU copy and reach the GPU once per frame in `FlushMaterials`; the buffer has three
frame regions, so a change is copied three times and then costs nothing. Changing a texture rebuilds only that
material's bind groups, at the next flush. A texture slot left unset shows a default: the one the template lists in
`texture_defaults`, otherwise one chosen by name (`normal...` flat normal, `emissive...` and `black...` black, anything
else white), so name slots to match or list them. A shader with nothing in set 1 is also a valid material.

Pipelines are cached by (template, permutation, target formats, vertex layout): two materials of one template and key
share one. `GetPipeline` creates on a miss, so call it (or `Warmup`) before recording starts; the counters in `Stats()`
show hits and misses. `MakeDrawSortKey` packs pipeline, material and mesh into one integer: sorting by it keeps pipeline
changes rarest and material changes next.

```cpp compile standalone run
#include <cstdio>

#include "material_test.frag.perm.inc"
#include "material_test.vert.refl.inc"
#include "material_test.vert.spv.inc"
#include "renderer/material.h"
#include "rhi/null/null_device.h"

using namespace vse;
using namespace vse::renderer;

int main() {
    rhi::NullDevicePtr device = rhi::CreateNullDevice();
    {
        MaterialSystem system(device.Get(), MaterialSystemDesc{});

        MaterialTemplateDesc desc;
        desc.name = "material_test";
        desc.vertex.words = shaders::kMaterialTestVertSpv; // the SPIR-V of the module; `dxil` holds its DXIL when minted
        desc.vertex.word_count = shaders::kMaterialTestVertSpvWordCount;
        desc.vertex.reflection = shaders::kMaterialTestVertRefl;
        desc.vertex.reflection_size = shaders::kMaterialTestVertReflByteCount;
        desc.fragment_permutations = &shaders::kMaterialTestFragPermutations;
        const TemplateId tmpl = system.CreateTemplate(desc);

        const MaterialId red = system.CreateMaterial(tmpl, PermutationKey{}, "red");
        const MaterialId blue = system.CreateMaterial(tmpl, PermutationKey{}, "blue");
        system.SetVec4(red, "base_color", Vec4(1, 0, 0, 1));
        system.SetVec4(blue, "base_color", Vec4(0, 0, 1, 1));
        const bool typo = system.SetVec4(blue, "base_colour", Vec4(0, 0, 1, 1));

        PipelineTarget target;
        target.color_formats[0] = rhi::Format::RGBA8_UNorm;
        const PipelineLookup a = system.GetPipeline(red, target, StandardVertexLayout());
        const PipelineLookup b = system.GetPipeline(blue, target, StandardVertexLayout());
        std::printf("typo accepted: %s\n", typo ? "yes" : "no");
        std::printf("one pipeline shared: %s (hits %u, misses %u)\n", a.pipeline == b.pipeline ? "yes" : "no", system.Stats().pipeline_hits,
                    system.Stats().pipeline_misses);
    }
    device.Reset();
    return 0;
}
```

```output
[LogRender] ERROR: material 'blue': the parameter block has no member 'base_colour'
typo accepted: no
one pipeline shared: yes (hits 1, misses 1)
```

### The render graph

A frame is described as passes that declare what they read and write, and compiled into an ordered schedule. Resources
are virtual: `CreateTexture`/`CreateBuffer` give a transient one (a descriptor, allocated later), and `ImportTexture`/
`ImportBuffer` wrap something that outlives the frame, with the state it starts in and the state it must end in
(`Present` for the swapchain image). A pass is a name, a callback (function pointer plus context pointer) and its
accesses: `Read`, `Write` (the old contents are not needed) or `ReadWrite`, each with a usage that fixes the resource
state it needs (`GraphUsage`, mapped by `StateForUsage`).

Meaning follows declaration order: a read sees the latest earlier write. From that, `Compile` derives edges (raw =
read-after-write, waw, war, and `after` for `AddDependency`), orders the passes with the smallest declaration index first
among those ready (so the schedule is stable), and culls passes whose results nothing needs. A pass is a root, and stays,
if it has `PassFlags::SideEffects` or writes an import; a live pass keeps the passes it reads from. Every mistake
(a read of something nobody wrote, a write to a read-only import, a usage that does not fit, a cycle) is stored as a named
message and `Compile` returns false; nothing is checked while executing. All graph storage comes from the arena you pass
in, so a frame's graph allocates nothing from the heap; reset the arena after the frame.

```cpp compile standalone run
#include <cstdio>

#include "mem/arena_allocator.h"
#include "renderer/render_graph.h"

using namespace vse;
using namespace vse::renderer;

int main() {
    ArenaAllocator arena(1u << 20);
    RenderGraph graph(&arena, RenderGraphDesc{});

    rhi::TextureHandle swapchain_image;
    swapchain_image.index = 1;
    swapchain_image.generation = 1;
    const GraphResource backbuffer =
        graph.ImportTexture("backbuffer", swapchain_image, rhi::ResourceState::Undefined, rhi::ResourceState::Present, false);
    rhi::TextureDesc shadow_desc;
    shadow_desc.usage = rhi::TextureUsage::DepthAttachment | rhi::TextureUsage::Sampled;
    rhi::TextureDesc color_desc;
    color_desc.usage = rhi::TextureUsage::ColorAttachment | rhi::TextureUsage::Sampled;
    const GraphResource shadow = graph.CreateTexture("shadow_map", shadow_desc);
    const GraphResource hdr = graph.CreateTexture("hdr", color_desc);
    const GraphResource unused = graph.CreateTexture("debug_view", color_desc);

    graph.AddPass("shadow", nullptr, nullptr).Write(shadow, GraphUsage::DepthAttachment);
    graph.AddPass("lighting", nullptr, nullptr).Read(shadow, GraphUsage::Sampled).Write(hdr, GraphUsage::ColorAttachment);
    graph.AddPass("debug", nullptr, nullptr).Read(hdr, GraphUsage::Sampled).Write(unused, GraphUsage::ColorAttachment);
    graph.AddPass("tonemap", nullptr, nullptr).Read(hdr, GraphUsage::Sampled).Write(backbuffer, GraphUsage::ColorAttachment);

    if (!graph.Compile()) {
        for (u32 i = 0; i < graph.ErrorCount(); ++i) std::printf("%s\n", graph.Error(i));
        return 1;
    }
    char text[2048];
    graph.Dump(text, sizeof(text));
    std::printf("%s", text);
    return 0;
}
```

```output
graph passes=4 resources=4 scheduled=3 culled=1
schedule: shadow, lighting, tonemap
culled: debug
pass 0 "shadow" at 0
  write "shadow_map" depth
pass 1 "lighting" at 1
  read "shadow_map" sampled
  write "hdr" color
pass 2 "debug" culled
  read "hdr" sampled
  write "debug_view" color
pass 3 "tonemap" at 2
  read "hdr" sampled
  write "backbuffer" color
resource 0 "backbuffer" texture import use=2..2
resource 1 "shadow_map" texture transient use=0..1
resource 2 "hdr" texture transient use=1..2
resource 3 "debug_view" texture transient unused
edge "shadow" -> "lighting" raw "shadow_map"
edge "lighting" -> "debug" raw "hdr"
edge "lighting" -> "tonemap" raw "hdr"
```

The first line of `Dump` gives the counts, `schedule:` and `culled:` list the passes, each `pass` block lists its
accesses, each `resource` line shows its first and last use as schedule positions (`unused` if every user was culled), and
each `edge` line names its kind and resource. `WriteDot` writes the same graph for Graphviz, with culled passes dashed.

#### Barriers, imports and transient resources

The graph owns every state transition, so a pass callback records no `Barrier` for a resource it declared. `Compile`
walks the scheduled passes and, per resource, tracks its state: an import starts in the state you gave it, a transient
resource in `Undefined`. A use needs the state of its usage; a barrier `before -> after` is recorded when that differs
from the current state, or when the previous use wrote the resource (a same-state barrier then orders the write against
what follows, as a compute pass writing a storage image twice needs). Consecutive reads in one state, such as `Sampled`
followed by `StorageRead`, share it and need nothing. All barriers a pass needs precede it, in the order of its accesses,
so its color and depth attachments change state together and always before its rendering pass begins. After the last pass
an import not in its final state gets an exit barrier, which is how the swapchain image ends in `Present`. `BarrierCount`,
`BarrierAt` and `DumpBarriers` expose the plan, so a test can compare it as text.

A transient texture must be declared with the usage flags every use needs (a sampled use needs `Sampled`, a storage write
`Storage`, and so on); `Compile` reports a missing flag by pass and resource name.

```cpp compile standalone run
#include <cstdio>

#include "mem/arena_allocator.h"
#include "renderer/render_graph.h"

using namespace vse;
using namespace vse::renderer;

int main() {
    ArenaAllocator arena(1u << 20);
    RenderGraph graph(&arena, RenderGraphDesc{});
    rhi::TextureHandle swapchain_image;
    swapchain_image.index = 1;
    swapchain_image.generation = 1;
    const GraphResource backbuffer =
        graph.ImportTexture("backbuffer", swapchain_image, rhi::ResourceState::Undefined, rhi::ResourceState::Present, false);
    rhi::TextureDesc scene_desc;
    scene_desc.usage = rhi::TextureUsage::ColorAttachment | rhi::TextureUsage::Sampled;
    const GraphResource scene = graph.CreateTexture("scene", scene_desc);

    graph.AddPass("draw", nullptr, nullptr).Write(scene, GraphUsage::ColorAttachment);
    graph.AddPass("present", nullptr, nullptr).Read(scene, GraphUsage::Sampled).Write(backbuffer, GraphUsage::ColorAttachment);

    if (!graph.Compile()) return 1;
    char text[512];
    graph.DumpBarriers(text, sizeof(text));
    std::printf("%s", text);
    return 0;
}
```

```output
barrier at 0 "scene" undefined -> color
barrier at 1 "scene" color -> shader-read
barrier at 1 "backbuffer" undefined -> color
barrier at exit "backbuffer" color -> present
```

`RenderGraph::Execute(pool, list)` runs a compiled graph: for each scheduled pass it takes the transient resources whose
first use is that pass from a `TransientPool`, records the pass's barriers, calls its callback (which finds its textures
with `context.graph->ResolvedTexture(resource)`) and gives back each transient resource after its last use. The pool
matches by description, so a steady-state frame creates nothing, and two transient resources whose lifetimes do not
overlap share one texture even inside a frame (pooling by description, not memory aliasing). The pool remembers the
state a texture was left in and the graph starts the next user's first barrier from it, which also orders the new
writes after the old user's. A pooled resource unused for more than `max_idle_frames` frames is destroyed at
`EndFrame`; `Stats` reports created, reused, destroyed, live and idle counts.

The null device is the oracle for all of this: it tracks every resource's state and counts a barrier whose `before` does
not match as an error, so a graph that executes with `ErrorCount() == 0` has a consistent state machine. The real-device
test (`tests/rhi/render_graph_gpu_test.cpp`) runs a clear, a sampling draw, a compute write and a combining draw with
validation and synchronization validation on and expects no messages.

### Frames, parallel recording and the swapchain

`Renderer` is the frame loop. It owns what lives across frames (the transient pool and the per-frame arena) and borrows the
device, an optional swapchain and an optional `jobs::Scheduler`. You give it a build callback; each `RenderFrame` then
opens a device frame, acquires the swapchain image (or imports the `FrameTarget` you pass when there is no swapchain), calls
the callback with a fresh graph that already holds the imported target, compiles, records, submits once and presents.

The status says how the frame ended: `Ok`; `Skipped` when the window is minimized (nothing was submitted, try again);
`DeviceLost` for the frame in which the device or surface was found gone (the renderer then recovers, see "Device loss and recovery"; without a `DeviceHost` it stays lost and destroyable); `Failed` for
anything else, such as a callback that gave up, a bad graph or a transient the device could not create (`LastError` names
it). A failed frame never leaves the swapchain stuck: an acquired image is moved to `Present` and shown as it is, and the
transients the frame had taken go back to the pool in the state they were taken in. A resize needs no handling by
the caller: the graph is rebuilt every frame from the new `width`/`height` in the `FrameContext`, so targets sized from
it get new pool entries and the old ones are destroyed once they age out.

Recording is parallel. `RenderGraph::ExecuteParallel` resolves the transients first (serially), then records every
scheduled pass into its own command list. With a scheduler the passes record concurrently, each list created on the thread
that records it; without one they record in order on the calling thread. All lists go to a single `Submit` in schedule
order, so the GPU sees exactly what serial recording would have produced. Pass callbacks run concurrently with each other,
so they must not share mutable state without synchronization; the graph only reads its own tables meanwhile. A
pass records into its one list: splitting one pass's draw list over several lists needs the RHI to suspend and resume a
rendering pass, which it cannot do yet (see `KNOWN-ISSUES.md`).

```cpp compile standalone run
#include <cstdio>

#include "renderer/renderer.h"
#include "rhi/null/null_device.h"

using namespace vse;
using namespace vse::renderer;

namespace {

void Clear(const PassExecuteContext& pass, void* user) {
    rhi::RenderingDesc rd;
    rd.color[0].texture = pass.graph->ResolvedTexture(*static_cast<GraphResource*>(user));
    rd.color_count = 1;
    pass.list->BeginRendering(rd);
    pass.list->EndRendering();
}

GraphResource g_target;

bool Build(const FrameContext& context, void*) {
    g_target = context.target;
    context.graph->AddPass("clear", &Clear, &g_target).Write(context.target, GraphUsage::ColorAttachment);
    return true;
}

} // namespace

int main() {
    rhi::NullDevicePtr device = rhi::CreateNullDevice();
    rhi::SwapchainDesc sd;
    sd.width = 64;
    sd.height = 48;
    rhi::Swapchain* swapchain = device->CreateSwapchain(sd);
    {
        RendererDesc rd;
        rd.device = device.Get();
        rd.swapchain = swapchain;
        rd.build = &Build;
        Renderer renderer(rd);
        for (int i = 0; i < 3; ++i) std::printf("frame %d: %s\n", i, FrameStatusName(renderer.RenderFrame(nullptr, nullptr, nullptr)));
        swapchain->Resize(0, 0); // minimized
        std::printf("minimized: %s\n", FrameStatusName(renderer.RenderFrame(nullptr, nullptr, nullptr)));
        std::printf("rendered %llu, skipped %llu\n", static_cast<unsigned long long>(renderer.Stats().frames_rendered),
                    static_cast<unsigned long long>(renderer.Stats().frames_skipped));
    }
    device->DestroySwapchain(swapchain);
    device.Reset();
    return 0;
}
```

```output
frame 0: ok
frame 1: ok
frame 2: ok
minimized: skipped
rendered 3, skipped 1
```

### Packed vertex formats

Besides `Float1`-`Float4`, `UInt1`-`UInt4` and `UNorm8x4`, an attribute can be stored packed: `Float16x2`/`Float16x4` (half), `UNorm16x2`/`UNorm16x4`, `SNorm16x2`/`SNorm16x4`, `SNorm8x4` (packed normals and tangents) and, for joint indices, `UInt8x4` and `UInt16x4`. The shader still declares a `float2`/`float4` (or `uint4`) input and the hardware converts as it fetches, so a minted mesh holds the compact bytes and nothing is converted at load. `rhi::VertexFormatFeedsInput` is the rule the material system applies when it builds a pipeline: float-class storage feeds a float input of the same width, integer storage a uint input of the same width. An attribute's offset must be a multiple of 4 bytes, whatever its component size (`rhi::VertexFormatAlignment`): Direct3D 12 refuses a 16-bit or 8-bit attribute aligned only to its component size, and Metal documents 4 as well; `GraphicsPipelineDesc::Validate` checks it. All of these are mandatory vertex-buffer formats in Vulkan, Direct3D 12 and Metal; the Vulkan device reports them through `VulkanDevice::SupportsVertexFormat` and a test checks every one.

### Vertex colors and primitive topology

A mesh is a list of triangles by default; `MeshData::Set` takes a [[rhi::PrimitiveTopology]] to make it a strip, a line
list or a point list instead, and the index count must then make whole primitives of that topology. In a strip the
all-ones index (`0xFFFF` for 16-bit indices, `0xFFFFFFFF` for 32-bit) ends the current strip and starts the next one;
`MeshData::HasPrimitiveRestart` says whether the indices contain one. A 16-bit strip addresses at most 65535 vertices,
because `0xFFFF` is taken. `GpuMesh` carries both facts, and `MaterialSystem::GetPipeline` and `Warmup` take them as
arguments, so a strip and a list of the same material get different pipelines (restart is part of the pipeline in Vulkan).
A pipeline asks for restart only on a strip topology; `rhi::PipelineDesc` rejects it otherwise.

Per-vertex colors are a fifth attribute in a separate layout, `ColorVertexLayout` (location 4, `UNorm8x4`, 52 bytes per
vertex), so a mesh without colors pays nothing. `MakeColoredMesh` adds a color array to a standard-layout mesh and
`MakeUniformColoredMesh` gives every vertex one color; the colors are 8-bit sRGB-encoded values and the shader
converts them to linear. The color is interleaved with the other attributes rather than in a second stream, which
keeps one vertex buffer per mesh.

`MakePlaneStripMesh` builds the same grid as `MakePlaneMesh` as one strip with a restart between rows, which needs about
two thirds of the indices. `ListToStrip` turns any triangle list into a strip (greedy walk over shared edges, joined by a
restart or by degenerate triangles, as you choose) and `StripToList` reverses it; both keep every triangle and its winding.

```cpp compile standalone run
#include <cstdio>

#include "renderer/mesh.h"

using namespace vse;
using namespace vse::renderer;

int main() {
    MeshData list, strip, back;
    if (MakePlaneMesh(2.0f, 2.0f, 8, 8, &list) != nullptr) return 1;
    if (ListToStrip(list, StripJoin::Restart, &strip) != nullptr) return 1;
    if (StripToList(strip, &back) != nullptr) return 1;
    std::printf("list %u indices, strip %u indices, back %u indices, restart %s\n", list.IndexCount(), strip.IndexCount(),
                back.IndexCount(), strip.HasPrimitiveRestart() ? "yes" : "no");
    return 0;
}
```

```output
list 384 indices, strip 151 indices, back 384 indices, restart yes
```

### The G-buffer geometry pass

`GBufferPass` is the first real pass of the deferred renderer. It draws every visible object once, with its material, into
five targets (the library is `renderer_passes`; the shaders are `gbuffer.vert` and `gbuffer.frag`):

| Target | Format | Contents |
|---|---|---|
| albedo | `RGBA8_SRGB` | rgb linear albedo (the attachment encodes sRGB on write), a = baked occlusion |
| normal | `RG16_Float` | world-space normal, octahedral (`OctEncode` / `OctDecode`) |
| material | `RGBA8_UNorm` | r roughness, g metallic, b free (written 0), a flags / 255 (bit 0: unlit) |
| emissive | `RGBA16_Float` | rgb emitted radiance, linear and not limited to 1; the fullscreen lighting pass adds it once |
| depth | `D32_Float` | 0 at the near plane, 1 at the far plane, no reverse-Z |

`CheckGBufferFormats` asks the device for every format with the usage the pass needs and names the first one it lacks; call
it when the renderer is created. `FitCameraDepthRange` sets a camera's near and far planes from the scene's bounding spheres.

A frame uses the pass in two steps. `Prepare(scene, frustum)` runs on the frame's thread, after `FrameResources::BeginFrame`
and before `Flush`: it culls the scene, sorts the visible objects by `MakeDrawSortKey` (pipeline, then material, then mesh,
with the scene slot breaking ties, so the order objects were added never matters), writes the per-object data in that order
and builds the draw list. Runs of the same mesh and material become one instanced draw. `AddToGraph(graph, width, height)`
declares the four targets as transients and the pass that renders them. Recording binds the pipeline and the material group
only when they change and creates nothing; the frame and object bind groups are cached by the material system
(`FrameBindGroup`, `ObjectBindGroup`).

Materials come from `CreateGBufferMaterial(materials, templates, options, name)`. The options (`normal_map`, `alpha_test`,
`vertex_color`) pick the fragment permutation, and `vertex_color` also picks the vertex shader that reads the mesh's color, so
the two stages cannot disagree. Per-vertex colors are authored in sRGB; the shader converts them to linear and multiplies
the albedo. The parameters are `base_color`, `roughness`, `metallic`, `emissive_color` (linear rgb, the strength in alpha), `alpha_cutoff`, `occlusion`, `occlusion_strength` and `flags` (bit `kMaterialFlagUnlit`: the pixel shows its base colour, no ambient, light or emissive term, and the point lights skip it; tone mapping still applies),
and the textures `albedo_tex`, `normal_tex`, `metallic_roughness_tex`, `occlusion_tex` and `emissive_tex` (sRGB; the emitted radiance is `emissive_color.rgb * emissive_color.a * emissive_tex.rgb`, white when unset). The last two are glTF's maps, linear and sampled at the mesh's coordinates: roughness is multiplied by the green channel, metallic by the blue, and occlusion by `1 + occlusion_strength * (red - 1)`. Left unset they are white, so the scalars alone decide, as before the maps existed. `Prepare` leaves an object out and names it in `LastError` when its mesh was
never prepared (`GpuMesh::RecordPrepare`, then `MarkReady` after the submit), its material does not exist, no pipeline fits
the mesh, or the mesh and the material disagree about vertex colors (a colored mesh through a material that ignores them is
refused, not drawn plain). The rest of the frame is still drawn and `Prepare` returns false.

The later passes read the targets as `Sampled`: a depth texture read through a sampler is `Sampled`, while `DepthRead` is for
the depth test without writes (the two need different image layouts). `GBufferDebugView` draws one layer (albedo, normal,
material or linear depth) into a color target for debugging; it creates one bind group per frame and is not part of the
per-frame cost budget.

```cpp compile standalone run
#include <cstdio>

#include "renderer/gbuffer.h"
#include "rhi/null/null_device.h"

using namespace vse;
using namespace vse::renderer;

int main() {
    rhi::NullDevicePtr device = rhi::CreateNullDevice();
    int rc = 0;
    {
        char error[128];
        if (!CheckGBufferFormats(device.Get(), error, sizeof(error))) return 1;

        // A direction survives the trip through two octahedral coordinates.
        const Vec3 n(0.36f, -0.48f, -0.8f);
        const Vec2 e = OctEncode(n);
        const Vec3 d = OctDecode(e);
        std::printf("octahedral (%.3f, %.3f) -> (%.3f, %.3f, %.3f)\n", e.x, e.y, d.x, d.y, d.z);

        MaterialSystem materials(device.Get(), MaterialSystemDesc{});
        const GBufferTemplates templates = CreateGBufferTemplates(&materials);
        GBufferOptions options;
        options.vertex_color = true;
        const MaterialId material = CreateGBufferMaterial(&materials, templates, options, "painted");
        std::printf("a vertex color material reads the color attribute: %s\n", materials.ReadsVertexInput(material, 4) ? "yes" : "no");
        rc = material.IsValid() ? 0 : 1;
    }
    device.Reset();
    return rc;
}
```

```output
octahedral (0.707, -0.780) -> (0.360, -0.480, -0.800)
a vertex color material reads the color attribute: yes
```

### Morph targets

A mesh with morph targets (the blob's sections 40 and 41, read by the GPU loader into
`MeshGeometry::morph_*`) keeps one read-only storage buffer, `GpuMesh::MorphBuffer`: its base vertices followed by its deltas
(`kMorphDeltaBytes` each). It is uploaded from the blob's bytes where they are, and again after a device reset. An object
draws its morphed shape when its render object has `morph_weights` (`RenderObjectDesc::morph_weights`,
`RenderScene::SetMorphWeights`; borrowed until the frame is prepared, like a joint palette).

- **The morph pass.** `GBufferPass::Prepare` gives each morphed object a job: the up to `kMaxActiveMorphTargets` (8) largest
  `|weight|`, ties by target, zero weights skipped. Further weights are counted in `GBufferStats::morph_targets_dropped`. The slots
  of one entity (the same mesh and weights) share one job. `AddToGraph` declares a transient buffer of the frame's morphed vertices
  (at most 256 MiB; past that an object draws its base shape, counted) and a compute pass, `morph`, before the G-buffer pass.
  `shaders/morph.comp` runs one thread per vertex: it copies the base vertex and adds each active target's weighted delta (found by
  a binary search, since a target's deltas are sorted by vertex) to the position, normal and tangent.
- **The draw.** It reads binding 0 from that buffer (`GpuMesh::DrawWithVertices`); the indices and the skin stream are the mesh's,
  so a skinned mesh is morphed first and skinned after, as glTF orders them. A morphed object is never instanced with another.
- **The layout:** the morph pass writes `f32` attributes, so morph targets need the full layout (the minter refuses them on
  a packed mesh). The culling box is the blob's, which holds every target at weights from -1 to 1.
- The pipeline is the material system's (`MaterialSystem::MorphPipeline`), rebuilt on a reset. Where the device cannot build it, a
  warning is logged and morphed objects show their base shape.

### Skinned meshes

A skinned mesh is a rigid mesh plus a **skin stream**: vertex binding 1 holds eight bytes per vertex, four joint indices (`UInt8x4`, shader
location 5) and four weights (`UNorm8x4`, location 6) that sum to exactly 255. `MeshData::SetSkin(bytes, joint_count)` adds it to a mesh made with
`Set` (it refuses weights that do not sum to 255 and weighted joints past `joint_count`), and `GpuMesh` uploads it as a second vertex buffer; the mesh's
`Layout()` then has `skin_stride` 8 and the two attributes (`SkinnedVertexLayout`). A mesh without the stream is rigid and unchanged.

The **joint palette** is one storage buffer per frame slot of 48-byte matrices (row-major 3x4: the layout of the skeleton's inverse bind matrices and of the
animation runtime's `SkeletonInstance::palette`), owned by `FrameResources`. Its room is `renderer.joint_palette_bytes` (default 16 MiB, about 350,000
joints, read when the program makes its `FrameResources`; the constructor takes it as a matrix count). An object gives `RenderObjectDesc::joint_matrices`
and `joint_count` (borrowed memory: the G-buffer pass copies the matrices into the frame's palette when it prepares, and keeps no pointer after; the pointer must stay valid from `RenderSync` until `GBufferPass::Prepare`, so make no structural ECS change between them) and
`RenderScene::SetJointMatrices` changes them. A skinned mesh loaded from a blob carries each joint's bind-pose box of its vertices (`MeshGeometry::joint_bounds_offset`), and the scene bounds and culls such an object by its pose: those boxes moved by the palette's matrices (`GpuMesh::PosedBounds`), grown by what its morph targets add, under its transform; `SetJointMatrices` and `UpdatePoseBounds` (which `scene::RenderSync` calls each frame, since the animation system rewrites the matrices in place) read the palette, and `SetTransform` reuses the bounds they computed. A mesh without joint bounds keeps its bind-pose bounds scaled by `skin_bounds_scale` (2026-11-20: a file's rest pose need not be its bind pose). A palette with fewer matrices than the mesh has joints (`GpuMesh::SkinJointCount`) is rejected and counted in `rejected`. An object whose palette does not fit is **not drawn**, counted in `GBufferStats::skinned_dropped` with one
warning per frame: never a crash, never a stale or half-written pose. `skin_bounds_scale` inflates the bind-pose bounds used for culling (a pose can reach
outside them).

A skinned draw needs a skinned material: `GBufferOptions::skinned` selects the `SKINNED` permutation of `gbuffer.vert`, which blends the position, normal
and tangent by the weighted sum of the four joint matrices (the 3x3 part for normals and tangents: correct for uniform scale per joint) before the object
transform. A rigid material on a skinned mesh, or the reverse, is refused when the pipeline is built, with a message naming both. Every instance of a
mesh and material shares one pipeline and one instanced draw; each instance finds its palette through an offset kept in the translation column of its
normal matrix (`FrameResources::WriteObjects`). On Direct3D 12 the object index stream follows the skin stream (`MaterialSystem::ObjectIndexSlotFor`).
`scene::RenderSync` points an entity's skinned object at its `animation::SkeletonInstance` palette and rewrites that pointer only when the palette's
address or length changes.

### Deferred lighting and the tonemap

`LightingPass` turns the G-buffer into linear HDR light. `Prepare(scene, frame_data)` writes the scene's lights through
`FrameResources::WriteLights` (directional lights first, then the visible point lights, ambient lights summed) and plans the
point light draws. `AddToGraph(graph, targets, width, height)` declares the `RGBA16_Float` accumulation target and a pass that
reads the four G-buffer layers as `Sampled`, draws one fullscreen triangle for the ambient and directional light, and then
draws the point light volumes (see "Point lights" below). Light types are `Directional` (the unit vector `direction` points
from the surface toward the light), `Ambient` (`color * intensity` from everywhere) and `Point`. A light's radiance is
`color * intensity`.

Per pixel the shader reads the depth; a value of 1.0 is background and is discarded, leaving the cleared black. Otherwise it
rebuilds the world position from the pixel and the depth: `ndc = (2 (pixel + 0.5) / size - 1, depth)`, then
`world = inverse_view_projection * (ndc, 1)` divided by `w`. The projection's Y flip (clip Y points down) is already inside
that inverse, so the pixel row is used as it is: row 0 is the top of the picture, as in Vulkan's framebuffer. On Direct3D 12 the
same holds: the D3D12 build of every vertex shader negates clip-space Y once more (`ENGINE_CLIP`, `shaders/README.md`), so the
projection, this reconstruction and the light scissor rectangles keep one convention on every backend, and the renderer never
chooses a projection per backend. Using the
OpenGL convention here would mirror the picture, which the world-position debug layer (`GBufferLayer::WorldPosition`) and a
test against known geometry catch. `ReconstructWorldPosition` is the CPU twin.

The lighting model lives in one function, `ShadeLight` in `lighting_common.slang` (CPU twin `renderer::ShadeLight`), so a later
phase can change it. For a unit normal `N`, view vector `V` and light vector `L`:

- `a = max(roughness, 0.045)^2`, `H = normalize(V + L)`;
- `D = a^2 / (pi (dot(N,H)^2 (a^2 - 1) + 1)^2)` (Trowbridge-Reitz GGX);
- `Vis = 0.5 / (NL sqrt(NV^2 (1 - a^2) + a^2) + NV sqrt(NL^2 (1 - a^2) + a^2))` (height-correlated Smith, with the `1 / (4 NL NV)`);
- `F = F0 + (1 - F0) (1 - dot(V,H))^5` with `F0 = lerp(0.04, albedo, metallic)` (Schlick);
- one light adds `(albedo (1 - metallic) + pi D Vis F) * radiance * max(dot(N, L), 0)`;
- the ambient light adds `albedo (1 - metallic) * ambient * occlusion`;
- emission adds the emissive target, `emissive_color.rgb * emissive_color.a * emissive_tex.rgb`, once, in the fullscreen pass (not
  per light, and not on an unlit material).

The diffuse BRDF is the albedo itself: the `1/pi` of a Lambertian surface is folded into the intensity, so a white surface
facing a light of intensity 1 comes out at 1 (the same convention as the older forward shader), and the specular lobe carries
a factor `pi` to match.

`TonemapPass` reads the accumulation target and writes a display target: `x = hdr * exposure`, then Narkowicz's ACES fit
`clamp(x (2.51 x + 0.03) / (x (2.43 x + 0.59) + 0.14), 0, 1)` (`TonemapAces`). It does not encode sRGB itself; the target
must be an `*_SRGB` format, which is what the swapchain format is chosen to be, so the hardware does the encoding.

### Shadow views

`engine/renderer/shadow_views.h` says where the depth pictures of a shadow look. Its functions need no device; [[renderer::ShadowPass]] draws with them.

- **Directions are the light's own** (`Light::direction`, from the surface toward the light): a spot light's picture looks along the negative of it.
- **The sun: `SunCascades`.** The distance shadows reach is split into the preset's cascades (`CascadeSplits`). Each one is the sphere around its part of the camera's view, so its size stays the same as the camera turns, and it is moved to a whole texel
  of a grid fixed in the world: the positions are taken with `RenderScene::RenderOrigin()` in double precision, so the grid also stays when the origin moves. A cascade covers the last tenth of the one before it too, where the two are mixed.
- **A caster above the picture** is still found: the sun's frustum has no near side (`ShadowView::open_near`, `ShadowFrustum`). The pipeline's `depth_clamp` flattens it onto the picture's near side. On a device without `DeviceCaps::depth_clamp`, give
  `SunCascades` the box around the casters, and the picture reaches back to them (10 km at most).
- **A spot light: `SpotShadowView`.** One picture of the cone. A half-angle above 80 degrees (`kMaxSpotShadowAngle`) is lit to its edge, and the part beyond 80 degrees has no shadow.
- **A point light: `PointShadowView`.** Six pictures of 90 degrees plus the filter's border (`ShadowBorder`), along +X, -X, +Y, -Y, +Z and -Z. `ShadowFaceOf(direction)` says which one a lit point is in.
- Nothing nearer to a spot or point light than 5 cm (a hundredth of a light's radius below 5 m, a ten-thousandth of one above 500 m) casts.

### Shadow casters

[[renderer::ShadowCasters]] (`engine/renderer/shadow_casters.h`) finds the objects each shadow view sees and gives every one the data its draw needs, also the objects behind the camera. Call `Gather(scene, views, gbuffer)` once a frame, after
`GBufferPass::Prepare` and before `FrameResources::Flush` and `GBufferPass::AddToGraph`.

- **Instanced sets and trees** are culled once per view, by chunk or subtree, and their visible instances are appended to the frame's instance buffer after what the camera draws (`InstancesInView(i)` lists view `i`'s draws). Their `max_distance`,
  `min_size_ratio` and levels of detail are the camera's, not the light's; a tree's level-of-detail state is read and left as the camera set it (`TreeCullParams::keep_lod_state`). Instances without room are counted in `instances_dropped`.
- **One record an object**, however many views see it: `Casters()` lists each once, in slot order, and `InView(i)` lists view `i`'s as indices into it. An object the G-buffer draws keeps its record, its palette and its morph job (`GBufferPass::DrawnAt`). The others get
  a record (`FrameResources::WriteCaster`), a palette (`WriteCasterJoints`) and a morph job (`GBufferPass::RequestMorph`).
- **Room of their own.** The last two arguments of the `FrameResources` constructor are the casters' records and joint matrices, both 0 by default. A shadow never takes a drawn object's place: without the room the casters in the highest slots are left out, counted in
  [[renderer::ShadowCasterStats]] and logged when it starts. On Direct3D 12 a record past the object index stream (`kObjectIndexStreamEntries`) is left out too. The frame's morph budget is shared, and the drawn objects come first.
- **What casts.** Not an object with `ObjectFlags::kHidden` or `kNoShadow`; one with `kShadowOnly` does. A blended material (`MaterialSystem::IsBlended`) casts nothing, and neither does what the G-buffer pass would refuse to draw. `RenderScene::Cull` takes the flags to
  leave out as its last argument.
- **Cost** (`renderer_bench --section shadows --rhi null`, Release, AMD Ryzen 9 7950X3D, one thread): the sun's 4 views over 1,000 and 10,000 objects take 0.09 and 1.4 ms, nearly every object being a caster; the 90 views of 15 point lights take 0.31 and 0.66 ms.

### The shadow depth pass

[[renderer::ShadowPass]] (`engine/renderer/shadow_pass.h`) draws those casters, depth only, into tiles of one depth texture. `SceneFrame` does so for the sun (below). To use it by itself, call `AddToGraph(graph, target, scene, casters, views, tiles)` once a frame,
after `ShadowCasters::Gather`; a [[renderer::ShadowTile]] names a view and the texels it goes to.

- **The texture** is the caller's, in the format `ShadowMapFormat(device)` gives: `D16_UNorm` where the device can draw and sample it, else `D32_Float`. With `ShadowTarget::keep_contents` only the tiles named are cleared and drawn, and every other texel stays as it was;
  the RHI clears whole textures only, so a tile is cleared by a triangle at depth 1. Without it the whole texture is cleared first, which is cheaper when every tile is drawn.
- **Pipelines** depend on what the depth of a mesh depends on: where what the vertex shader reads is in its vertices (the position; the joints of a skinned mesh; the uv and the colour's alpha for holes), the topology, the material's cull mode (`MaterialSystem::CullModeOf`) and whether the view needs depth clamp. They are made when first needed, and again when the
  target's format or bias changes. In a tile the draws are ordered by pipeline, then the material of a caster with holes, then mesh.
- **What is drawn.** Every object the G-buffer pass draws from the scene's own meshes, in the shape it is drawn with: lists and strips, whole or one index range, skinned with the frame's joint palettes, and morphed, from the vertices
  the G-buffer pass's morph pass wrote (give `AddToGraph` the pass that `Gather` was given). A two-sided material casts from both sides, a one-sided one only from its front, and a blended one not at all.
- **Holes.** An alpha-tested material casts the shadow of what is left of it: the texture's, the base colour's and the vertex colours' alpha against `alpha_cutoff`, with the material's `albedo_uv`. The shaders are the template's
  (`MaterialTemplateDesc::shadow_vertex` and `shadow_fragment_permutations`); the G-buffer templates have them. **A template of your own without them casts as if its holes were filled**; give it the modules of `shadow.vert`
  (`ALPHA_TEST`) and `shadow.frag` if its material block starts as the G-buffer's does, or modules of its own with the same bind groups. `ShadowPassStats` counts the draws that were `skinned`, `morphed` and `cut_out`.
- **Instances** are drawn in one instanced draw for each set, or each run of a tree, and view, with the `INSTANCED` permutation of `shadow.vert`.
- **Terrain.** Give `AddToGraph` a [[renderer::TerrainPass]] as its last argument and the tiles it was given for a view with `AddShadow(view, draw, tiles, camera)` are drawn into that view's picture, by a depth-only variant of the terrain's own
  vertex shader. Choose them from the camera's place and cull them by the view: where the camera and the shadow both have a surface it is then at one level of detail, with one morph.
- **One texture an object.** A pass object holds one frame's draws for one texture; two shadow textures need two objects, each with its own `ShadowTarget::name`, the name the GPU timings show (`shadows` by default).
- The pass is `Valid()` only where the shadow shaders are minted (`HasShadowShaders`, Vulkan).

### The sun's shadows

With the setting `shadows` on, [[renderer::SceneFrame]] draws the shadows of one directional light: the first in the scene that has `Light::casts_shadows` and gives light. Any other lights everything; `SceneFrame::Shadows()` counts them in
`suns_without_map`, and a warning is logged once. Meshes cast in the shape they are drawn with, skinned, morphed or with holes, and so do instanced sets, trees and terrain (`ObjectFlags::kNoShadow` on any of them turns that off);
spot and point lights have their own (below).

- **The map** is a transient texture of the frame, so every view, with its own camera, has its own. It holds a tile for each cascade (`SunTile`, `SunMapExtent`): 2 of 1024 x 1024 texels at `low` (4 MB in 16-bit depth), 3 or 4 of 2048 x 2048 at `medium` and `high` (32 MB).
- **What the shader reads.** `LightData` names a light's first shadow view and how many it has; `ShadowViewData` (`MakeShadowViewData`, `FrameResources::WriteShadowViews`) is one view: the matrix from the scene to the texture, the part of the tile a comparison may touch,
  the distances the cascade serves. `shaders/shadow_common.slang` picks the cascade by the distance along the camera's axis, moves the point along its normal by `ShadowPreset::normal_offset` texels, and compares it with the texels around it (the filter, below). Over the last tenth of a cascade
  the answer is mixed with the next one's, and the last cascade fades to no shadow. A surface facing away from the sun skips all of it. `ShadowFilter`, `ShadowCompare` and `SunShadow` (`engine/renderer/lighting.h`) are the same on the CPU.
- **The filter** (`ShadowFilter`, `ShadowPreset::filter_width`) makes the edge soft by a fixed number of texels: `low` weighs the four nearest texels bilinearly with one comparison, `medium` a tent 3 texels wide with 4, `high` a tent 5 texels wide with 9. A comparison never leaves the cascade's tile.
- **The bias** is the same in every cascade, because everything in it is measured in texels. The depth pass moves casters away from the light by the depth they change over one texel (`depth_bias_slope` 1) and one step of the format; the point is moved along its normal by 1, 2 or 3 texels (a spot light's texel grows with the distance from it, and so does the offset).
  A plane needs 0.6, 1.4 and 2.3 texels to be free of its own shadow at every tilt up to 85 degrees; the rest is margin for normal maps, which lean the normal by up to 50, 45 and 40 degrees before the margin is used up. The price is at the foot of a thin wall: more than half of the light passes
  for at most 1.25 texels. **The constant part hardly matters**: on a device with depth clamp, a step of `D16_UNorm` is at most a 32nd of a texel in the sun's views, so a Vulkan driver that counts it in double steps (see the [RHI guide](rhi.md)) gives the same picture. Without depth clamp a view reaches back to the casters and its steps grow with that distance. `tests/rhi/shadow_bias_gpu_test.cpp` checks both step sizes.
- **An edge keeps still** while the camera or the render origin moves: the texels are fixed in the world ("Shadow views").
- **Looking at it.** The debug layer `shadows` (`GBufferLayer::Shadows`, `SceneFrameSetup::gbuffer_layer`; `renderer_demo --gbuffer shadows --set renderer.shadows=high`) colors each surface by the cascade that serves it (red, green, blue, yellow, then grey beyond the shadow distance), dark where the sun does not reach, and shows
  the whole map in the lower left corner. [[renderer::ShadowDebugView]] draws it; without a sun that casts, the picture is black.
- **What a shadow takes away** is the sun's light only: ambient light, the sky's reflection and emission stay.
- **Room for casters.** While shadows are on, `FrameResources` has room for as many casters out of the picture as `max_objects`, and as many joint matrices as for the drawn ones (`FrameResources::SetCasterRoom`): 1.3 MB for 1024 objects, and 48 MB with the default
  `joint_palette_bytes`. Switched off, it is given back.
- **On a device without the shaders** (Direct3D 12 and Metal) the lighting pass has no shadow bindings and reads the first 48 bytes of each light (`LightDataStride`).

### Spot and point lights' shadows

With `shadows` on, every spot and point light in view that has `Light::casts_shadows` and gives light casts, from the same casters as the sun: meshes, instances and terrain.

- **One atlas.** A square depth texture ([[renderer::ShadowAtlasMap]]; 2048, 4096 and 8192 texels at `low`, `medium` and `high`) holds one tile for each spot light and six for each point light. It is made when a light first needs it, and made again after a device reset or a change of preset.
- **A tile is drawn again only when what it shows changed.** Each frame a tile's *signature* is put together: the light's place and shape, the tile's settings, and every caster in the view with its mesh, range, transform, morph weights, instances, terrain tiles and, for a material with holes, its parameters and bindings. Equal values keep the tile; they are compared, not hashed. A tile with a skinned caster is drawn every frame, as is one with a cut-out material bound to a texture by raw handle, whose contents can change unseen. Terrain tiles also follow the camera, which their level-of-detail morph depends on. Moving the render origin draws nothing: a kept tile can then differ from a fresh one by one step of the 16-bit map. `SceneFrame::SetShadowTileKeeping(false)` draws every tile every frame, for comparing.
- **A tile's size** follows the radius of the light's sphere on screen (`ShadowTileSize`): a power of two from 128 texels to the preset's largest (256, 512 and 1024). A light keeps its size until the radius is more than a quarter past what the size serves, and keeps its place while its size is the same.
- **A full atlas** ([[renderer::ShadowAtlasPlan]]) halves tiles one light at a time from the least important (smallest on screen) up, and when all are at 128 texels leaves lights without a shadow, again from the least important. Lights past the frame's `kMaxShadowViews` (256, shared with the sun) are left without first, so that none is made smaller for them.
  `SceneFrame::Shadows()` counts them in `atlas_halved` and `atlas_dropped`, and leaving lights out is logged when it starts.
- **A point light** has its six tiles or none. The shader picks the face from the largest axis of the direction from the light to the surface. A face the camera cannot see into (`PointFaceSeen`) has nothing drawn for it (`atlas_faces_unused`), and a face with nothing in it is only cleared.
- **The offset is in world units.** A lit point is moved along its normal by the preset's texels, measured where the point is: a texel grows with the distance along the face's axis, so near and far surfaces are treated alike.
- **Wide cones are coarse.** One picture covers the whole cone, so at a half-angle of 77 degrees and 256 texels a texel is a quarter of a metre across 7 m away, and the shadow's edge is that uncertain. A narrower cone or a higher preset sharpens it.
- **Debugging.** `SceneFrame::Shadows()` has `atlas_tiles` in use, `atlas_tiles_drawn` and `atlas_tiles_kept` (the demos show them on their overlay), and `atlas` the draws of the atlas's pass, which the GPU timings show as `light_shadows`.

### The sky

[[renderer::SkySettings]] says what shows where no surface was drawn: `SkyMode::Color` (the default; the flat colour the
accumulation target is cleared to), `Procedural` (a gradient from `ground` through `horizon` to `zenith` by the ray's
elevation, a soft band of `horizon_blend` below the horizon, and a sun disc of `sun_size` radians with a soft edge) or `None`
(black). [[renderer::SkyPass]] draws the procedural sky after the lighting pass: it rebuilds each pixel's view ray from the
frame block's inverse view-projection and draws only where the depth buffer holds the far plane, so no draw order matters.
[[renderer::SkyColor]] is the CPU twin of the shader. Set it with `SceneFrame::SetSky` (a per-frame value: nothing is rebuilt);
`SceneFrame::SetEnvironment` keeps working and sets a flat colour. A procedural sky's reflection on lit surfaces uses its horizon
colour times its exposure.

**The sky lights the scene.** With the mode `Procedural` or `Cube` the lighting pass reads an environment cube (a cube map set
with `LightingPass::SetEnvironmentCube`; `SceneFrame::SetSky` does it): the reflection samples it along the mirror direction at
the mip the surface's roughness picks (`roughness * (mips - 1)`), scaled by the sky reflection intensity and the usual Fresnel
term, and the ambient term samples a blurry mip (`mips - 3`) at the normal, times `SkySettings::ambient_intensity`, **replacing
the flat ambient lights** while that is above 0 (set it to 0 to keep them). The procedural sky makes its own small cube (16 texels
a face, a full chain, without the sun, which the directional lights carry) when its gradient changes; a minted cube map uses its
own levels, so mark an environment map `environment yes` in its texture source (see the assets guide) for a GGX-filtered chain.
With the mode `Color` or `None` nothing changes: the flat colour and the flat ambient lights apply as before.

`SkyMode::Cube` draws an environment cube map: set `SkySettings::cube` (a [[renderer::GpuTexturePtr]] of a cube texture, for
example one loaded from a minted cube asset), and the sky samples it along the view ray at mip 0, multiplied by `tint` and
`exposure`. `rotation` turns the sky about +Y (right-handed): after a quarter turn the cube's +X face looks along -Z
([[renderer::SkyCubeDirection]] is the CPU twin of the lookup). A cube that is null, not created, not a cube or on a device
without cube textures draws the procedural sky instead, never garbage. Swapping the texture between frames needs no pipeline
rebuild; the old one is released when the pass takes the next frame's settings. The faces are in the order +X, -X, +Y, -Y, +Z,
-Z, and a face texel (u, v), each -1 to 1 from the left and top edges, looks along:

| Face | Direction of texel (u, v) |
|---|---|
| +X | (1, -v, -u) |
| -X | (-1, -v, u) |
| +Y | (u, 1, v) |
| -Y | (u, -1, -v) |
| +Z | (u, -v, 1) |
| -Z | (-u, -v, -1) |

```cpp compile standalone run
#include <cstdio>

#include "renderer/lighting.h"

using namespace vse;
using namespace vse::renderer;

int main() {
    SurfacePoint surface;
    surface.albedo = Vec3(0.5f, 0.5f, 0.5f);
    surface.roughness = 1.0f;
    const Vec3 up(0, 1, 0);
    // A light straight overhead at intensity 2, seen from above: diffuse 0.5 * 2 = 1 plus a small GGX lobe.
    const Vec3 lit = ShadeLight(surface, up, up, Vec3(2, 2, 2));
    std::printf("lit %.3f, tonemapped %.3f\n", lit.x, TonemapAces(lit.x));
    // Away from the light only the ambient term remains.
    const Vec3 away = ShadeLight(surface, up, Vec3(0, -1, 0), Vec3(2, 2, 2));
    const Vec3 ambient = ShadeAmbient(surface, Vec3(0.1f, 0.1f, 0.1f));
    std::printf("away %.3f, ambient %.3f\n", away.x, ambient.x);
    return 0;
}
```

```output
lit 1.020, tonemapped 0.808
away 0.000, ambient 0.050
```

#### Point lights

A point light has a `position`, a `radius`, a `color` and an `intensity`. Its radiance at a surface point at distance `d` is
`color * intensity * PointLightAttenuation(d, radius)`, shaded by `ShadeLight` with the light vector pointing at the position:

`attenuation(d, R) = saturate(1 - (d / R)^4)^2 / (d^2 + 1)`

It is 1 at the light, behaves like an inverse square over most of its range (the `+ 1` keeps it finite), and the window makes it
reach exactly 0 at `d = R` with zero slope, staying 0 beyond. So the sphere of radius `R` is a true bound: a pixel outside it
receives exactly nothing, which is what lets the renderer light only the pixels the sphere covers.

Per frame, `WriteLights` leaves out every point light whose sphere is entirely outside the view frustum (the same sphere test as `Frustum`,
`LightSummary::point_culled`) and sorts the rest nearest-first by squared distance from the camera, ties broken by the light's
slot, so the order is the same on every run. The lights go into one storage buffer, directional lights first. There is no
per-light bind group or pipeline: the volume pass binds one pipeline and the G-buffer group once and draws one light volume per
light, selecting the light by the instance index (`first_instance`). Each light volume is a sphere of triangles, generated in the
vertex shader from the vertex index (`kLightVolumeVertexCount` = 768 vertices; `LightVolumeVertex` is the CPU twin), enlarged by
`LightVolumeScale()` so its faces stay outside the light's sphere. The pipeline blends additively into the accumulation target,
culls front faces, so a camera inside a light's sphere still draws the far side and lights everything it sees, and has no depth
test. Each draw is scissored to the light's screen rectangle (`LightScreenRect`: the projection of the sphere's bounding box,
the whole target when the box reaches the camera plane); a light whose rectangle is empty gets no draw. `PointDrawsPlanned()`
and `PointDrawsRecorded()` report the draw counts.

Limits are enforced, not silent. A scene and a `FrameResources` hold at most `kMaxLights` (16384) lights; asking for more
aborts. If the visible lights do not fit in the buffer's `max_lights`, directional lights are written first, then the nearest
point lights; the rest are counted in `LightSummary::dropped` and an error is logged. Size the buffer to the scene's capacity
and the count is always zero.

Measured on the development machine (an NVIDIA GPU, release build, 1920x1080 G-buffer + lighting + tonemap, mean wall time per
frame from submit to idle, lights of radius 2.5 spread over a 24 x 24 plane): 1 light 0.6 ms, 100 lights 1.1 ms, 1000 lights
6.0 ms, with one draw per light. The numbers are recorded, not asserted.

```cpp compile standalone run
#include <cstdio>

#include "renderer/lighting.h"

using namespace vse;
using namespace vse::renderer;

int main() {
    // A light of radius 10: full strength at the light, a quarter of the way out already much less, and nothing at the radius.
    for (f32 d : {0.0f, 2.5f, 5.0f, 9.0f, 10.0f, 12.0f}) {
        std::printf("d = %4.1f  attenuation %.5f\n", d, PointLightAttenuation(d, 10.0f));
    }
    return 0;
}
```

```output
d =  0.0  attenuation 1.00000
d =  2.5  attenuation 0.13686
d =  5.0  attenuation 0.03380
d =  9.0  attenuation 0.00144
d = 10.0  attenuation 0.00000
d = 12.0  attenuation 0.00000
```

### Terrain tiles

`renderer::TerrainTiles` is the quadtree a terrain is drawn from. The terrain is cut into tiles of 32 by 32 cells; a node of level `L` covers `2^L` tiles across and is drawn with the same 32 by 32 grid stretched over them, so a higher level is a coarser picture. `Build` takes a `TerrainTilesDesc` (the sample counts, the cell size, the height range and the box of every block of 8 by 8 cells; `asset::HeightMapView::MakeTilesDesc` fills it from a height map) and keeps a box for every node, tight in height, in plain arrays with no pointers.

`Select(camera, frustum, settings, &tiles)` chooses the tiles to draw, everything in the terrain's own space (metres from the first sample, y up; a placed terrain moves the camera and the frustum into it first). A node is split while the camera is nearer to its box than the range of the level below (`first_range * 2^(level - 1)`); a node whose box is outside the frustum, or beyond `max_distance`, is dropped with all that is under it. The chosen tiles cover each visible cell exactly once, neighbouring tiles differ by at most one level while `first_range` is at least three tile widths (`TerrainSelectSettingsValid`), and the list is sorted by level, then row, then column, so the same arguments give the same list on every thread and every run. `TerrainMorphStart` and `TerrainLevelRange` give the distances at which a tile morphs toward the next level. A selection on a 4097 by 4097 map took about 30 microseconds on the reference machine.

### Drawing the terrain

`renderer::TerrainPass` draws the chosen tiles into the G-buffer, after the mesh pass: it writes the same four colour targets and the same depth, so the lighting pass, the sky pass and everything after them treat the terrain as any other surface, and a mesh half buried in the terrain shows the intersection. A frame is one instanced draw. Each instance is a tile (its origin, its size in metres and its level, 32 bytes in a per-frame storage buffer of `kMaxTerrainDrawTiles` entries); the vertex shader makes the 32 by 32 cells of two triangles each from the vertex id, so there is no vertex or index buffer and the draw is the same for any map size.

`Prepare(draw, tiles, frame_index)` takes a `TerrainDraw` (the height texture, the sample counts, the cell size, the height range, the world transform and the selection settings the tiles were chosen with) and writes the instances; `AddToGraph(graph, targets)` adds the pass if a terrain with tiles was prepared. The height texture is `R16_UNorm` with the map's mip levels: `asset::MakeHeightTexture` makes it from a `HeightMapView`, uploading from the blob's own bytes, and, as every GPU owner, it keeps its source and is read through `Handle()` at record time, so a device reset rebuilds it. The pass is a `Recreatable` at the pass tier; on a device with no shader for it (the placeholders until the DXIL and Metal shaders are minted) `Valid()` is false and nothing is drawn.

The vertex shader reads the height in the vertex stage. A vertex of a tile of level `L` slides toward the grid of level `L + 1` as the camera distance goes from `TerrainMorphStart` to the end of the level's range (`g' = g - frac(g / 2) * 2 * m`, `m` from 0 to 1) and samples the height at mip `L + m`, so the surface changes continuously and neighbouring tiles of different levels meet on the same edge without cracks or popping. The normal comes from the height differences at the vertex. The fragment shader blends the surface from a `renderer::TerrainMaterial` (`TerrainDraw::material`).

### The terrain material

A `TerrainMaterial` has up to four layers. The layers are one 2D array texture (`RGBA8_SRGB`, two to four layers: albedo in rgb, roughness in alpha; a texture of one layer is not an array to the device, so a one-layer material pads it); each layer has a tiling (metres across one repeat of its texture over the terrain's x and z), a tint, a roughness scale and a metallic value. The weights come from the splat map, an `RGBA8_UNorm` texture across the whole terrain (bilinear, so it may be coarser than the height map). `asset::NormalizeSplatImage` makes the weights of a raw source sum to exactly 255 per pixel before the texture minter makes the texture ([[renderer::TerrainNormalizeWeights]] is the rule: largest remainder, ties to the lower channel, all zero is layer 0). The shader renormalises what it reads, ignores channels of layers the material does not use, and counts a missing splat map as layer 0 alone.

The slope rule replaces the splat weights by the slope layer's where `1 - normal.y` runs from `slope_start` to `slope_end` (a smooth step), so steep faces show rock whatever the splat map says. Past `fade_start` the detail fades to `fade_end` into each layer's last mip level, its average colour, so far terrain does not shimmer. `renderer::TerrainLayerWeights` is the CPU twin of the weights; the GPU tests compare the shader against it. `TerrainMaterialInvalid` names the first broken rule (an array of more than four layers, a splat map in another format, a slope layer that is not a layer, ...); the pass logs it and draws the default material, flat grey.

The terrain is not a mesh material. It has no emissive, no `emissive_from_albedo`, no `reflection_intensity`, no flags and no slot overrides; the G-buffer gets albedo, roughness and metallic from the layers and nothing else. There are no normal maps, no height-based blending and no triplanar sampling: the layers are plain colour textures.

### Terrains in a scene

A `RenderScene` holds terrains next to its objects and lights: `AddTerrain(TerrainObject)` returns a generation-checked `TerrainId` (invalid when the scene holds `RenderSceneDesc::max_terrains` already), `SetTerrain` replaces one (a reloaded height map, a new material, a moved terrain), `RemoveTerrain` removes it, and `TerrainSlotCount`, `TerrainSlotAlive` and `TerrainAt` iterate them as objects are. A terrain is not an object: it does not count against `max_objects` and is not in the culling hierarchy. A `TerrainObject` shares a `TerrainSource` (the quadtree and the height texture of one height map, made by `asset::MakeTerrainSource`; several terrains may share one), a `TerrainMaterial`, a world matrix and the `kHidden` flag. The world matrix is a translation and a turn about the y axis (`TerrainWorldValid`): the quadtree, the morph distances and the heights are in the terrain's own metres, so a scale or a tilt is refused.

`SceneFrame` draws every live terrain that is not hidden: for each it puts the camera and the frustum into the terrain's space, selects the tiles (`SceneFrame::SetTerrainSelect` gives the ranges; the first range is raised to three tile widths of that terrain's cell size when it is smaller) and adds them to the one `TerrainPass`, up to `kMaxTerrainsPerFrame` terrains and `kMaxTerrainDrawTiles` tiles together. Neighbouring terrains are separate draws: the engine promises no cracks inside one map, and hiding the seam between two maps is the caller's.

### Surviving a reset

The device can be destroyed and created again while the program runs (a settings change, a lost device; see the RHI guide, "Lifecycle and
reset"). Everything in the renderer that owns device objects must therefore be able to make them again. The four rules are the checklist at the top
of this page; the types involved are [[renderer::DeviceResources]] (the registry, with the tier constants in `renderer::tiers`),
[[renderer::ScopedRegistration]] (a member that registers the owner, so a destroyed owner is never called and a moved one follows its move) and
[[renderer::Recreatable]] (`Release` and `Recreate`).

The registry is the device host's observer: `OnDeviceReleasing` releases owners from the highest tier down, `OnDeviceCreated` recreates
them from the lowest up (0 textures and samplers, 1 meshes, 2 layouts and shaders, 3 materials and pipelines, 4 passes and per-frame
buffers). A `Recreate` that fails stops the sequence, releases everything that was built and names the owner
([[renderer::DeviceResources::FailedOwner]]); the host fails the reset and the caller rolls back. Any number of owners may register
(every mesh, texture and sampler is one; there was a limit of 256 before the container audit), and registering is O(1); only a registration
made during a reset is refused.

The new device is of the same backend (the `backend` setting takes effect only at start: there is no run-time switch between
graphics APIs), but it need not be on the same GPU: a change of `adapter` is the same reset. So `Recreate` reads limits, formats and
alignments from the new device's caps again rather than keeping the old ones, and still picks shader bytecode by
[[rhi::DeviceCaps::shader_format]] (a [[rhi::ShaderBlobSet]] or [[renderer::PermutationModule::Blob]]) so the same code runs on either
backend. `tests/rhi/adapter_switch_gpu_test.cpp` switches a running renderer from the Radeon to WARP and back and checks the picture
against the golden on each.

[[renderer::GpuMesh]] gets its source with `MakeRecreatable` (it copies the [[renderer::MeshData]] into a shared byte region it keeps) or is made
by `CreateFromGeometry` over a [[renderer::MeshGeometry]], which shares the bytes it was given (a loaded blob) instead of copying them; [[renderer::GpuTexture]] holds a [[renderer::TextureImage]] or a [[renderer::TextureLoader]] (an asset file is read again
at every recreate, so its pixels are not kept in memory); [[renderer::GpuSampler]] keeps its description. A device with smaller limits
(`max_texture_dimension_2d`, a missing format) makes `Recreate` fail with a log line; a texture that cannot get its mip chain
generated falls back to the levels its source holds.

```cpp compile standalone run
#include <cstdio>

#include "rhi/backends/backends.h"
#include "renderer/device_resources.h"
#include "renderer/texture.h"
#include "rhi/device_host.h"

using namespace vse;

int main() {
    rhi::RegisterCompiledBackends(); // once, before any device
    renderer::DeviceResources registry;
    rhi::DeviceHost host;
    host.AddObserver(&registry, 0);
    rhi::DeviceCreateInfo info;
    info.backend = rhi::Backend::Null;
    host.Create(info, rhi::SwapchainDesc{});

    renderer::TextureImage image;
    image.desc.width = image.desc.height = 4;
    image.desc.format = rhi::Format::RGBA8_UNorm;
    image.desc.usage = rhi::TextureUsage::Sampled;
    image.pixels.Resize(4 * 4 * 4);
    renderer::GpuTexture texture;
    texture.Create(host.GetDevice(), static_cast<renderer::TextureImage&&>(image), &registry, "checker");

    const rhi::TextureHandle before = texture.Handle();
    host.Recreate(info, rhi::SwapchainDesc{});   // the registry rebuilds the texture on the new device
    std::printf("valid: %s, handle changed: %s\n", texture.Valid() ? "yes" : "no", texture.Handle() != before ? "yes" : "no");
    texture.Destroy();
    host.Destroy();
    return 0;
}
```
```output
valid: yes, handle changed: yes
```

#### What each owner does at a reset

| Owner | `Release` | `Recreate` | Kept on the CPU |
|---|---|---|---|
| [[renderer::MaterialSystem]] (tier 3) | destroys layouts, default textures and sampler, shaders, parameter buffers, bind groups and pipelines | rebuilds them in that order; pipelines lazily on first use, or all at once with `MaterialSystemDesc::prewarm_pipelines` | template descriptors and reflection, parameter values, owner bindings, pipeline descriptors |
| [[renderer::GBufferDebugView]], [[renderer::ShadowDebugView]], [[renderer::LightingPass]], [[renderer::SkyPass]], [[renderer::TonemapPass]] (tier 4) | destroys shaders, layouts, sampler, pipelines | rebuilds them; the tonemap and debug pipelines are made by the next frame for the output format it has then | the embedded SPIR-V |
| [[renderer::FrameResources]] (tier 4) | unmaps and destroys the frame, object and light buffers | creates them again at the same capacities | nothing: every frame rewrites all of it from the scene |
| [[renderer::TransientPool]] (tier 4) | destroys every pooled texture and buffer | nothing; the next frame takes what it needs | nothing (contents are per frame) |
| [[renderer::GBufferPass]] | nothing: it holds only per-frame lists | | |

Materials bind textures and samplers **by owner** (`MaterialSystem::SetTexture` with a [[renderer::GpuTexture]] pointer), so a
material follows the owner's new handle without being told: `FlushMaterials` notices the changed handle and rebuilds the bind group. A
material given a raw handle forgets it at a reset (the handle belongs to the old device) and reads its default texture until the caller
sets it again, so use the owner overloads for anything that must survive. **Pipelines: lazy or eager?** Lazy is the default: a reset
costs only the layouts, shaders and bind groups, and each pipeline is compiled when a draw first needs it (the pipeline cache file on
disk makes that cheap). Eager moves all the compile cost into the reset, so no frame after it stutters; choose it when a reset happens
at a loading screen. After a reset call [[renderer::Renderer::Rebind]] with the new device and swapchain; the pool and the passes are
rebuilt through the registry.

### Changing settings at run time

[[renderer::Renderer::ApplySettings]] changes any rendering setting while the program runs. It diffs the request against the settings in
force and performs the **cheapest sufficient action**, the highest cost class among the changed settings:

| Class | What the renderer does | Example settings |
|---|---|---|
| `None` | stores the value | a setting nothing reads yet |
| `Dynamic` | stores it; the next frame reads it | `gbuffer_debug_layer`, `gpu_timings`, `render_scale` |
| `Swapchain` | `ReconfigureSwapchain` (and a fullscreen request to the window) | `present_mode`, `width`, `height`, `fullscreen`, `swapchain_format`, `hdr` |
| `PipelineRebuild` | releases and recreates the registry's tiers 3 and above (materials, passes); the device stays | `shader_quality`, `antialiasing` |
| `DeviceReset` | `DeviceHost::Recreate`; every registered owner rebuilds (the sequence in the RHI guide) | `backend`, `adapter`, `validation`, `sync_validation`, `frames_in_flight` |

**When it runs.** Called between frames it applies at once. Called inside a frame (from the build callback or a job) it is *queued* and
applied at the start of the next `RenderFrame`, before anything of that frame exists; a newer request replaces a pending one. It runs on
the owning thread with the device idle (`Quiesce`), so no worker is still recording; the job scheduler itself is not touched. While a
change runs, the window keeps showing its last picture, and the first frame after a swapchain change is a normal frame into the new
images (never uninitialized memory). The renderer calls the functions given to [[renderer::Renderer::SetResetCallbacks]] around any change
that touches the GPU, so the application can log a message, pause audio or drop its own GPU caches.

**Failure.** If the new device or swapchain cannot be made, or an owner cannot rebuild, the renderer puts the **previous settings** back
(it creates the previous device again). The result has `rolled_back` set and `reason` says why; the settings generation does not change.
If the rollback fails too, the renderer is in the device-lost state: `RenderFrame` returns `DeviceLost` and `ApplySettings` fails. A
rollback creates a new device, so rebind your own pointers from [[renderer::Renderer::GetDevice]] also when the end callback reports a
failure. A setting that needs a missing capability (fullscreen without a window that can do it, HDR on an SDR surface) is left as it was
and listed in `ApplyResult::change.unsupported`. A renderer built without a `DeviceHost` can apply `None` and `Dynamic` changes only.

```cpp compile standalone run
#include <cstdio>

#include "rhi/backends/backends.h"
#include "renderer/renderer.h"
#include "rhi/device_host.h"

using namespace vse;

static bool Build(const renderer::FrameContext&, void*) { return true; }

int main() {
    rhi::RegisterCompiledBackends(); // once, before any device
    renderer::DeviceResources registry;
    rhi::DeviceHost host;
    host.AddObserver(&registry, 0);
    rhi::DeviceCreateInfo info;
    info.backend = rhi::Backend::Null;
    host.Create(info, rhi::SwapchainDesc{});

    renderer::RenderSettings initial;                              // what the host's device was created with
    initial.SetEnum(renderer::settings::kBackend, 0);
    renderer::RendererDesc desc;
    desc.initial_settings = &initial;
    desc.device = host.GetDevice();
    desc.host = &host;
    desc.create_info = info;
    desc.resources = &registry;
    desc.build = &Build;
    renderer::Renderer renderer(desc);

    renderer::RenderSettings wanted = renderer.Settings();
    wanted.SetEnum(renderer::settings::kGBufferDebugLayer, 2);      // dynamic: no GPU work
    renderer::ApplyResult dynamic = renderer.ApplySettings(wanted);
    wanted.SetText(renderer::settings::kAdapter, "null-integrated"); // device reset
    renderer::ApplyResult reset = renderer.ApplySettings(wanted);
    std::printf("%s ok=%d, %s ok=%d, adapter %s\n", renderer::CostClassName(dynamic.performed), dynamic.ok,
                renderer::CostClassName(reset.performed), reset.ok, host.GetDevice()->Adapter().id);
    return 0;
}
```
```output
dynamic ok=1, device-reset ok=1, adapter null-integrated
```

### Device loss and recovery

A lost device is not terminal any more. When a frame ends `DeviceLost` and the renderer has a `DeviceHost`
([[renderer::RendererDesc::host]]), it runs the same reset as a device-reset settings change with the settings in force, following
[[renderer::RecoveryPolicy]]:

- the **first attempt** is made at once, in the frame that found the loss, which still returns `DeviceLost` (so the frame counters add up);
- if it fails, the frames that follow return `Skipped` while the renderer waits (`delay_frames`, doubling for each further attempt, up to
  `max_delay_frames`; counted in frames, not seconds), then it tries again, up to `max_attempts` (default 3);
- from the **second attempt** on, with `fallback_adapter` set, a saved adapter that keeps failing is replaced by the best one (the
  `adapter` setting is cleared and the change logged);
- after the last attempt the renderer gives up: it is device-lost for good (`IsBroken`), every frame returns `DeviceLost`, and `GetDevice`
  returns null. `max_attempts = 0` turns recovery off.

A **lost surface** on a healthy device (the swapchain returns `Lost` but `DeviceLost` is false) is repaired first with
`DeviceHost::RecreateSurface`, which keeps the device. Each attempt logs on `LogRender`, calls the reset callbacks with the stage name
`"recovery"` (so the application can show a message and rebind its own pointers from `GetDevice` when the end callback reports
success), counts in `RendererStats::recoveries` and `recovery_failures`, and shows `recovering (attempt N)` in the crash report. A
settings change asked for during the lost frame is applied at the first frame boundary after the recovery, not lost.

On Metal the loss comes from a command buffer's error or from the system removing the GPU (the device observer), and the
recovery is the same reset: a new `MTLDevice` from `MTLCopyAllDevices`, every owner rebuilt from its CPU-side source.

**What the application should show.** While frames return `Skipped` the window keeps its last picture; show a short "graphics device
lost, recovering" line from the `"recovery"` callback and clear it when the end callback reports success. If the renderer gives up,
tell the user and offer to restart the program (a driver that cannot create a device after three attempts will not on a fourth).

### The renderer demo

`renderer_demo` goes through `Renderer::ApplySettings`: with a window open, F1-F10 change settings live (vsync, validation, GPU, fullscreen, swapchain format, shader quality, a forced reset, a simulated device loss), `--gpu` and `--list-gpus` choose the GPU, and `--script` drives the same paths without a keyboard (`demos/renderer_demo/README.md` lists the keys and the script words). The demo is built on the settings system, so it also accepts `--set KEY=VALUE`, `--settings FILE` and `--list-settings` (see its README and the [settings guide](settings.md)).

`demos/renderer_demo` puts the pieces together: a scene of 540 objects in eight materials, 300 point lights, a sun and ambient
light, drawn by `Renderer::RenderFrame` through the G-buffer, lighting (with light volumes) and tonemap passes, in a window or
offscreen. Its README lists the options and controls and the tutorial [From a Scene to a Lit Frame](../tutorials/hello-renderer.md)
walks through the same steps on the null device. Depth correctness is tested in
`tests/rhi/renderer_demo_gpu_test.cpp`: the demo scene rendered with the objects added in three shuffled orders gives the
same pixels as the natural order, and two planes crossing at a line show the nearer one on each side of it, in either draw order.

### Failure behavior

Every function in `engine/renderer` either aborts or reports. An `ENGINE_ASSERT` marks a **programming error**: a null or
out-of-range argument, a stale id, a call made out of order (`FrameResources::WriteObjects` before `BeginFrame`). It is documented
as `Aborts:` and never fires because of what the machine does. Everything that can go wrong at run time because of the **environment**
(a lost device, memory the device refuses, a shader that does not match the conventions, a full list) is logged through the
`LogRender` channel, reported through a return value, and leaves the object usable or cleanly destroyable. Each row is exercised by a test: `tests/renderer/renderer_fault_test.cpp` and `renderer_test.cpp` (null device, so a loss can land in the callback or in either pass),
`gbuffer_test.cpp` and `lighting_test.cpp` (rejected objects, dropped lights), and `tests/rhi/renderer_demo_gpu_test.cpp` (the real
device, where the injected loss fires only at the start of a frame).

| What goes wrong | What you get | Afterwards |
|---|---|---|
| The device is lost before, during or after the frame callback, or while a pass records | `RenderFrame` returns `DeviceLost`; `frames_lost` counts it | With a `DeviceHost` the renderer recovers (below); otherwise every later frame returns `DeviceLost` at once and you destroy the renderer and the device |
| The device is lost while the scene is being created | `DemoScene::Create` / `GpuMesh::Create` return false, logging why | The partly built scene frees what it made |
| `CreateCommandList` returns null (device lost, out of memory) | `RenderFrame` returns `DeviceLost` or `Failed`; a caller of `RenderGraph::Execute` must check for null first, as a null list aborts | Nothing is submitted |
| A transient texture or buffer cannot be created | `RenderFrame` returns `Failed`; `LastError` names the resource | Pooled resources go back to the pool; the next frame is tried normally |
| The frame callback returns false | `RenderFrame` returns `Failed`; `LastError` says the callback abandoned the frame | The swapchain image is presented; the next frame is tried normally |
| A material's texture file is missing | The demo logs a warning and uses the procedural texture | The scene renders normally |
| An object has no pipeline (a mesh layout the material cannot read, an unprepared mesh, an unknown material) | The object is left out; `GBufferPass::Prepare` returns false, `LastError` names the first one, `Stats().rejected` counts them | The frame is `Ok` and draws everything else |
| A pass's pipeline could not be built | The pass logs an error and records nothing (`TonemapPass`/`LightingPass` `Valid()` is false at creation) | The frame is `Ok` but that pass draws nothing |
| More point lights than the buffer holds | The farthest are dropped and counted (`LightSummary::dropped`), logged once | The nearest are kept |
| The swapchain is minimized | `Skipped` | The next visible frame renders |

The tests also leave nothing behind: after each loss, failure and teardown the device holds no buffers, textures, bind groups or
pipelines, and `VulkanDevice::GetLeakCounts()` stays at zero.

### Performance notes

Recorded by `renderer_bench` on 2026-11-05: NVIDIA GeForce RTX 3060, AMD Ryzen 9 7950X3D, Linux, a **Release** build, validation
off, a 1280x720 offscreen target, the demo scene with 300 point lights (except where the light count varies), the device idled
after each frame outside the timer so the numbers are CPU time. Two runs agree within a few percent. They are a baseline, not
a promise, and are never asserted in CI. Do not tune on a Debug build: it is five to seven times slower here.

`renderer_bench --section gpu` times the whole frame from submission to the end of `WaitIdle`, with no
point lights, at 1,000 and 10,000 objects: the GPU work is inside the number, so a change of the geometry shader shows as a
change of these medians. The RHI has no timestamp queries, so no pass is timed alone. On the Windows PC (Release, 2026-11-19)
the two map samples the G-buffer gained left the medians where they were: 0.94-0.95 ms (Direct3D 12) and 0.84 ms (Vulkan) at
1,000 objects before and after.

| Measurement | Result |
|---|---|
| Render graph, build + compile, a chain of 10 / 100 / 1000 passes | 0.6 / 5.4 / 54 microseconds (about 0.05 us per pass) |
| Whole frame, 1000 objects | 0.11 ms |
| Whole frame, 10000 objects | 0.78 ms (0.08 us per object) |
| Whole frame, 50000 objects | 3.9 ms (0.08 us per object) |
| The same frames with a job scheduler | no faster (0.15 / 0.8 / 3.9 ms): the cost is scene preparation on one thread, and the three passes depend on each other |
| What the 10000-object frame draws | 9312 visible objects in 16 draw calls, 3 pipeline binds and 9 material binds |
| Point lights: 100 / 1000 / 4000 / 16000 | +0.01 / +0.15 / +0.9 / +3.1 ms; about 0.1-0.2 us of CPU per light |
| Transient pool, 100 frames | 5 textures created, 520 reuses (99% hit rate), none destroyed |

On macOS (Metal on the Iris Plus 645, Intel i5-8257U, Release): the graph 0.07-0.09 us per pass; a frame of 1000 objects
1.4-1.5 ms, 10000 about 7.1 ms, 50000 about 25 ms (0.5 us per object; the laptop's CPU, and Metal's encoding of the same 16 draws); 16000 point
lights 13.9 ms; the transient pool the same 99% hit rate.

The renderer instances objects that share a mesh and material, so 10000 objects cost 16 draws and the per-draw figure in
the [RHI performance notes](rhi.md#performance-notes) (about 0.5 us per draw, unique data for each draw) does not apply
to it; per object it is 0.08 us, which is culling, sorting, and writing the object's matrices. A scene in which no two objects
share a mesh and material loses the instancing and approaches one `rhi_bench` draw per object. A `perf` profile of the 10000-object
frame put the draw sort's comparator at 18%, `WriteObjects` at 8%, the per-object pipeline lookup (`ReadsVertexInput` and
`GetPipeline`) at 10%, the frustum test at 5% and the normal matrix at 3%; nothing else is above 2%. Caching the pipeline
per (mesh, material) pair rather than per object, and sorting by a precomputed key, are the first things to try when scenes grow
past 100000 objects.

### Rules & contracts

- **Order inside a frame.** `Device::BeginFrame`, then `MaterialSystem::BeginFrame` and `FlushMaterials`, `FrameResources::BeginFrame`, the
  frame block and objects/lights (`WriteFrameData`, each pass's `Prepare`), `FrameResources::Flush`, then each pass's `AddToGraph`, then
  `Compile`/`Execute`, then submit. `Renderer::RenderFrame` does the device and graph steps; your frame callback does the rest.
  Calling out of order aborts (`Aborts:` in the reference).
- **One pass object serves one view per frame.** `Prepare` then one `AddToGraph`; a second `AddToGraph`, or a different size from the
  one given to `Prepare`, aborts.
- **Ownership and order of destruction.** A `GpuMesh` must be destroyed (or go out of scope) before the device that created it; a
  scene holds meshes by pointer and does not own them, so a mesh must also outlive every object that uses it. Tear down in reverse
  order of creation: the renderer, the passes, the frame resources and material system, the meshes and textures, the device.
  Idle the device first (`WaitIdle`); `rhi::DevicePtr` does it when it releases the device.
- **Threads.** Everything is owner-thread-only except what the reference marks otherwise; pass `Prepare` and `AddToGraph` run on the
  frame's thread, and the recorded callbacks may run on scheduler participants, reading only what `Prepare` left.
- **Contract violations abort; environment failures report.** See "Failure behavior".
- **Shaders follow the set convention** (set 0 frame, set 1 material, set 2 objects) and read the object index from
  `SV_VulkanInstanceID` (Direct3D 12 and Metal from the object index stream); see `shaders/README.md`.

### Common mistakes

- **Ignoring what `Prepare` returns.** `GBufferPass::Prepare` returns false when it left objects out; `LastError` names the first and
  `Stats().rejected` counts them. The frame still renders, so nothing else tells you an object is missing.
- **Adding a pass twice or out of order** (see the rules above). The abort message names the call.
- **Drawing a mesh before it is prepared.** `GpuMesh::Create` only creates buffers; record `RecordPrepare` into a submitted list and call
  `MarkReady` once the upload completed.
- **Passing a null list to `RenderGraph::Execute`.** `CreateCommandList` returns null when the device is lost; check it.
- **Tuning on a Debug build or with validation on.** The numbers in "Performance notes" are Release without validation.
- **Naming Vulkan outside `engine/rhi/vulkan/`.** The `rhi_boundary_check` test fails the build.
- **Lights past the buffer.** More than `max_lights` point lights keep the nearest and count the rest in `LightSummary::dropped`.

### Platform notes

The renderer is written and tested on Linux with the Vulkan backend (and the null device, which every non-GPU test uses), and on Windows
with Vulkan and Direct3D 12, and on macOS with Metal (the renderer's GPU suites run through it, as on the other backends, since they run once per GPU backend). The renderer needs nothing of its own for Metal: the minted
shader libraries carry their slots, a pass is a render encoder (so a pass that samples what an earlier one wrote is ordered by the encoder
boundary), and a depth texture is sampled as `depth32_float` itself. The `backend` setting's `auto` on macOS is Metal ([[renderer::BackendForSetting]]); `renderer_demo`'s scripted and named tests on macOS run on Metal. The points that shape code are in the [renderer portability
review](../superpowers/specs/2026-11-04-renderer-portability-review.md); a deferred G-buffer is a poor fit for tile-based mobile GPUs
unless the passes are merged.

**On Direct3D 12** the renderer runs unchanged; what differs is below it:

- **Projection.** The projection functions keep Vulkan's clip space; the D3D12 build of each shader negates clip-space Y
  (`ENGINE_CLIP`, `shaders/target_common.slang`), so the same matrices, viewports and winding work on both.
- **The object index.** D3D12 shaders have no base instance: they read the index from `MaterialSystem::ObjectIndexStream`, an
  instance-rate vertex buffer of 0, 1, 2, ... at location 15 that the material pipelines (and the light volumes) bind when
  [[rhi::DeviceCaps::object_index_stream]] is set; a draw's `first_instance` then offsets into it. A frame has at most 65536 objects there.
- **Storage buffers** are structured views, so their bindings carry a stride (the object and light buffers do; reflection gives the
  materials' one), and slices of them start on the lcm of the storage alignment and the element size.
- **Tested:** the G-buffer, lighting, render-graph and demo-scene GPU tests run on both backends (`tests/rhi/*_gpu_test.cpp`); the demo
  scene's image on DX12 is within 1 level of Vulkan's on the same GPU, and both match `renderer_demo.ppm`.
- **Measured** (`renderer_bench`, Release, Radeon 860M): a 50000-object frame takes 7.1 to 7.3 ms of CPU time on DX12 against 6.4 to
  7.1 on Vulkan; 16000 point-light volume draws 4.4 ms against 3.15 (0.27 against 0.19 us a draw), the D3D12 draw call's own cost. Sanitizers: the TSan flavor excludes the `[gpu]` tests (the proprietary NVIDIA driver's threads crash it), the ASan
flavor runs them; see [the RHI guide](rhi.md#platform-notes).

Culling through a bounding-volume hierarchy (`RenderScene::SetCullMode`): see [Spatial partitioning](spatial.md), "Culling for the renderer".

## Large worlds

The renderer works in single precision, so a world far from its origin would lose precision in every matrix. The scene sync therefore keeps a **render origin**
in the [[scene::SceneLink]]: a world position that is (0, 0, 0) in the render scene. Objects, lights, terrains and the camera system's camera are written relative to
it (`(position - origin)` computed in `f64`, then narrowed), so a scene 100,000 km from the world origin draws the same picture as one at it, and two objects 1 mm apart stay distinct.

- Set `link.rebase_step` (for example 1024) and call [[scene::UpdateRenderOrigin]] once a frame, before the schedule runs, with the active camera's
  `WorldTransform::position`. When the camera has drifted more than a step from the origin on any axis, the origin moves to the camera snapped to a multiple of the step and the
  sync rewrites every object and light (the cost of one frame's transform pass). With `rebase_step` 0 (the default) the origin stays at zero and nothing changes.
- Register the camera system before the sync system, so both use the same origin in a frame.
- Precision is that of `f32` at the distance from the origin: objects within a few kilometres of the camera keep millimetres; at 100 km from it, about 8 mm.
- Code that talks to the render scene directly (a hand-built `RenderScene`, the debug drawer) works in render-origin coordinates; [[scene::RelativeMatrix]] converts a
  world transform.

## See also

- [ECS: Rendering](ecs.md#rendering): entities mirrored into a `RenderScene` by `scene::MakeRenderSyncSystem` (`engine/scene`); the renderer demo's scene is built that way (`DemoScene` keeps its interface), and the renderer's own tests still fill a `RenderScene` directly.
- Culling 100k objects costs 0.57 ms on one thread in a Release build (5.7 ns an object), 0.08 ms with eight workers as a chunk-parallel frustum test over an ECS bounds component (`scene_tests "[cost]"`); `GBufferPass::Prepare` keeps its single-thread path, and `RenderScene::Cull` can instead walk a bounding-volume hierarchy (see above); a precomputed visible-list overload was not built.
- [The RHI](rhi.md) and the [renderer design](../superpowers/specs/2026-11-04-renderer-design.md).
- [Renderer portability review](../superpowers/specs/2026-11-04-renderer-portability-review.md): what the Windows, macOS and mobile ports add.
- [Shaders: from Slang to a shader module](rhi-shaders.md) and [Tutorial: From a Scene to a Lit Frame](../tutorials/hello-renderer.md).

## What the renderer adds to a crash report

Each frame the renderer stores its frame number in a crash state counter, so a report shows `frame: <n>` next to the `gpu:` line
the RHI registers. Add your own counter with [[debug::CrashStateCounter]] and store to it as often as you like (one atomic store).

## Anti-aliasing

What each method fixes and costs, and how to choose, is in [Anti-aliasing](antialiasing.md). This section says how the methods are built into the frame.

The `antialiasing` setting picks one method. `smaa` is Subpixel Morphological Anti-Aliasing: three passes over the tone-mapped picture, at the size the scene was drawn and before the scale to the output (`smaa_edges` finds luma steps, `smaa_weights` measures each edge and looks up how much to blend, `smaa_blend` blends in linear light). Its two lookup tables are compiled into the engine. Text, labels and the UI are drawn afterwards and are not touched; the G-buffer debug view is not filtered. It runs on Vulkan, Direct3D 12 and Metal.

`taa`, the default, blends each frame with the ones before it. The first frame of a history is the picture without the filter (so a single-frame screenshot is aliased); every frame after it is drawn with the projection offset by a fraction of a pixel (a Halton (2, 3) sequence of 8, `TemporalJitter`; motion vectors and culling use the camera without it), so over a few frames each pixel is sampled in many places. The resolve runs on the light before tone mapping: it takes the history where the surface was (by the motion target), clamps it to the colours around the pixel now, and mixes in a tenth of the new frame, up to eight tenths where particles marked the reactive mask, all of it where the history is off the picture. Each view (the window, or an offscreen target) has its own history, released after 600 frames without use, at most 8 kept (`FrameTarget::view` names a picture whose texture is remade). It starts again by itself on a resize, a change of scale or method and a device reset; a program that teleports its camera calls `SceneFrame::CutHistory`. It runs on Vulkan, Direct3D 12 and Metal.

The temporal filter needs to know how each surface moved since the previous drawn frame. When it (or a pass of the program's, through `SceneFrameCompose::motion`) asks, the G-buffer pass writes a fifth target, `GBufferTargets::motion` (`RG16_Float`): the current position minus the previous one, in UV (0 to 1) of the target the scene is drawn at. Objects move by their own transform, instanced sets and trees by the set's placement, terrain and the background by the camera alone (the background by its turn only); skinned poses, morph targets and single instances give no motion of their own. A new or recycled object, one that was not drawn in the previous frame, and one marked with `RenderScene::ResetMotion` (the scene sync does that for `TransformHistory::Snap`) have the camera's motion only. A host that moves the scene's origin with the camera says so with `RenderScene::SetRenderOrigin`. A skinned object keeps the palette it was drawn with, and its previous one takes room in `renderer.joint_palette_bytes` after every current one, so asking for motion doubles the need; where it does not fit, the object has its transform's motion only. A morphed object has no motion of its morph. Particles write no motion: they write their coverage into `GBufferTargets::reactive` (`R8_UNorm`), where the temporal filter trusts its history less. It needs five color attachments (without them `taa` draws as `smaa`) and costs nothing when nobody asks.

`msaa2x`, `msaa4x` and `msaa8x` draw the scene with that many samples a pixel. The G-buffer, the depth and the light target are multisampled; the ambient, directional and point lighting and the sky run once a sample, each reading its own sample; the tone map maps every sample and averages the results, so one very bright sample does not decide a pixel. Particles are drawn into the multisampled target and test and fade against the depth of the pixel's first sample. They smooth geometry edges only, not shading inside a surface or edges inside a transparent texture, and cost that many times the G-buffer's memory and about as much more lighting work. There is no motion target under multisampling (`GBufferTargets::motion` and `reactive` are invalid), and a program's own pass after lighting reads `GBufferTargets::samples` and makes its pipelines for that count. A count the device does not have draws with the next lower one, then with `smaa`, and the log says so. The G-buffer debug view is drawn with one sample. It runs on Vulkan, Direct3D 12 and Metal.

## What a frame costs on the GPU

With the `gpu_timings` setting on (`--set renderer.gpu_timings=true`), the renderer writes a timestamp before and after every pass of the graph and `Renderer::PassTimings()` gives the name and milliseconds of each, for the newest frame whose values are in (a few frames behind). It never waits for the GPU. `renderer_demo` logs them when it ends.

## Instanced meshes

A set of instances, or a tree of them, is one `InstancedObject` in the `RenderScene`: the pass culls it in chunks (sets) or by subtree (trees), writes the visible records into the frame's instance buffer and draws one instanced draw per set or per (mesh, level, slot) run, with materials built with `GBufferOptions::instanced`. The full description is in [Instancing](instancing.md).
