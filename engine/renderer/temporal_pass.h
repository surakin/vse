#pragma once

//! The temporal resolve: this frame's jittered light blended with the frames before it.

#include "renderer/device_resources.h"
#include "renderer/render_graph.h"
#include "renderer/view_history.h"
#include "rhi/rhi.h"
#include "types.h"

namespace vse::renderer
{

/// What the resolve reads and writes. The input (the scene as drawn) and the output (the history) have their own
/// sizes, equal today.
///
/// - Thread-safety: thread-compatible plain data.
struct TemporalInputs
{
    GraphResource light;     ///< This frame's light, in linear HDR.
    GraphResource motion;    ///< The motion target.
    GraphResource reactive;  ///< The reactive mask.
    u32 input_width = 0;     ///< The width of the three.
    u32 input_height = 0;    ///< Their height.
};

/// Blends into a view's history and hands the result on.
///
/// - Thread-safety: thread-compatible.
/// - Ownership: owns its device objects; the device is borrowed.
class TemporalPass final : public Recreatable
{
public:
    /// Makes the pass.
    ///
    /// - Param device: the device.
    /// - Aborts: `device` is null.
    /// - Ownership: the device is borrowed.
    explicit TemporalPass(rhi::Device* device);
    /// Destroys the device objects.
    ~TemporalPass() override;
    TemporalPass(const TemporalPass&) = delete;
    TemporalPass& operator=(const TemporalPass&) = delete;

    /// Registers for device resets.
    ///
    /// - Param resources: the registry; may be null.
    /// - Returns: false when registering failed.
    /// - Fails: by return value.
    /// - Ownership: the registry is borrowed until the pass is destroyed.
    bool RegisterWith(DeviceResources* resources) { return registration_.Attach(resources, this, tiers::kPasses); }

    /// Destroys the device objects.
    ///
    /// - Fails: never.
    void Release() override;
    /// Makes them on a new device.
    ///
    /// - Param device: the new device.
    /// - Returns: true; a missing object shows in `Valid`.
    /// - Fails: never.
    /// - Ownership: the device is borrowed.
    bool Recreate(rhi::Device* device) override;
    /// Says whether it holds device objects.
    ///
    /// - Fails: never.
    bool Live() const override { return device_ != nullptr && vertex_.IsValid(); }
    /// Names it in reports.
    ///
    /// - Fails: never.
    /// - Ownership: a static string.
    const char* RecreatableName() const override { return "temporal pass"; }

    /// Says whether the pass can run; it has SPIR-V shaders only.
    ///
    /// - Fails: never.
    bool Valid() const { return pipeline_.IsValid(); }

    /// Declares the resolve into the view's other image and makes that the current one.
    ///
    /// - Param graph: the graph.
    /// - Param inputs: what to read.
    /// - Param view: the view, with images of the output's size.
    /// - Returns: the image written, for the tone map.
    /// - Aborts: `graph` or `view` is null, or the view has no images.
    /// - Ownership: borrowed for the call; the pass is used until the graph ran.
    GraphResource AddToGraph(RenderGraph* graph, const TemporalInputs& inputs, ViewHistory* view);

private:
    struct Push
    {
        f32 sizes[4] = {};
        f32 params[4] = {};
    };
    static void Record(const PassExecuteContext& context, void* user);
    void Build();

    ScopedRegistration registration_;
    rhi::Device* device_ = nullptr;
    rhi::ShaderHandle vertex_;
    rhi::ShaderHandle fragment_;
    rhi::BindGroupLayoutHandle layout_;
    rhi::SamplerHandle sampler_;
    rhi::PipelineHandle pipeline_;
    TemporalInputs inputs_;
    GraphResource history_;
    GraphResource output_;
    ViewHistory* view_ = nullptr;  // of the last declaration
    u32 width_ = 0;
    u32 height_ = 0;
    Push push_;
};

}  // namespace vse::renderer
