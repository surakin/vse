#pragma once

//! A picture of the sun's cascades and of its shadow map, for debugging.

#include "containers/span.h"
#include "math/matrix.h"
#include "math/vector.h"
#include "renderer/device_resources.h"
#include "renderer/frame_data.h"
#include "renderer/gbuffer.h"
#include "renderer/render_graph.h"
#include "rhi/rhi.h"
#include "types.h"

namespace vse::renderer
{

/// What [[renderer::ShadowDebugView]] shows: the sun, its views and its map.
///
/// - Thread-safety: thread-compatible plain data.
struct ShadowDebugInput
{
    /// The sun's map; invalid when nothing has a map, and the picture is then black.
    GraphResource sun_map;
    /// The map's width in texels.
    u32 map_width = 0;
    /// The map's height in texels.
    u32 map_height = 0;
    /// The frame's shadow views ([[renderer::FrameResources::ShadowViewRegion]]).
    BufferRegion views;
    /// The sun's among them.
    LightShadow sun;
    /// The unit direction toward the sun.
    Vec3 to_light{0.0f, 1.0f, 0.0f};
};

/// Draws the G-buffer's surfaces in the color of the sun cascade that serves them (red, green, blue, yellow, nearest
/// first; grey beyond the last), dark where the sun does not reach, and the whole map in the lower left corner as grey,
/// black nearest the sun. The layer `GBufferLayer::Shadows`.
///
/// - Thread-safety: thread-compatible.
/// - Ownership: borrows the device, which must outlive it; owns its shaders, sampler, layouts and pipeline.
class ShadowDebugView final : public Recreatable
{
public:
    /// Creates the view's shaders and sampler; on a device without [[renderer::HasShadowShaders]], nothing.
    ///
    /// - Param device: the device.
    /// - Ownership: borrowed.
    /// - Aborts: `device` is null.
    explicit ShadowDebugView(rhi::Device* device);
    /// Destroys the pipeline, shaders, layouts and sampler.
    ~ShadowDebugView() override;
    ShadowDebugView(const ShadowDebugView&) = delete;
    ShadowDebugView& operator=(const ShadowDebugView&) = delete;

    /// Registers the view with a registry so it survives a device reset.
    ///
    /// - Param resources: the registry; null does nothing.
    /// - Returns: true if registered or `resources` is null.
    /// - Fails: returns false if the registry refused.
    /// - Ownership: the registry is borrowed.
    bool RegisterWith(DeviceResources* resources) { return registration_.Attach(resources, this, tiers::kPasses); }

    /// Destroys the shaders, layouts, sampler and pipeline; nothing else is kept on the device.
    void Release() override;
    /// Makes the shaders, layouts and sampler again, and the pipeline on first use.
    ///
    /// - Param device: the new device.
    /// - Returns: true; a missing object is reported by `Valid`.
    /// - Ownership: the device is borrowed.
    bool Recreate(rhi::Device* device) override;
    bool Live() const override { return device_ != nullptr; }
    const char* RecreatableName() const override { return "shadow debug view"; }

    /// Returns whether the view can draw; without it the picture is black.
    /// - Fails: never.
    bool Valid() const;

    /// Declares a pass that draws the picture into `output`.
    ///
    /// - Param graph: the frame's graph.
    /// - Param targets: the G-buffer; its normal and depth are read as `Sampled`. They must have one sample a pixel.
    /// - Param frame: the frame block of the view; its viewport size is the G-buffer's and the output's.
    /// - Param input: the sun, its views and its map.
    /// - Param output: a color texture the pass writes, cleared to black first.
    /// - Param output_format: its format.
    /// - Fails: a pipeline the device cannot make is logged, and the picture is black.
    /// - Aborts: `graph` is null or the format is undefined.
    /// - Ownership: `graph` is borrowed; the pass keeps a pointer to this object until the graph is executed.
    void AddToGraph(RenderGraph* graph, const GBufferTargets& targets, const FrameData& frame,
                    const ShadowDebugInput& input, GraphResource output, rhi::Format output_format);

private:
    struct Params
    {
        Mat4 inverse_view_projection = Mat4::Identity();
        Vec4 axis;
        Vec4 to_light;
        u32 first_view = 0;
        u32 view_count = 0;
        u32 corner_width = 0;
        u32 corner_height = 0;
    };
    static void Record(const PassExecuteContext& context, void* user);
    void Build();

    ScopedRegistration registration_;
    rhi::Device* device_ = nullptr;
    rhi::ShaderHandle vertex_;
    rhi::ShaderHandle fragment_;
    rhi::SamplerHandle sampler_;
    rhi::BindGroupLayoutHandle layouts_[2];  // the G-buffer; the shadow bindings
    rhi::PipelineHandle pipeline_;
    rhi::Format pipeline_format_ = rhi::Format::Undefined;
    GBufferTargets targets_;
    GraphResource output_;
    ShadowDebugInput input_;
    Params params_;
    f32 width_ = 0.0f;
    f32 height_ = 0.0f;
};

}  // namespace vse::renderer
