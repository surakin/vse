#pragma once

//! The camera's motion for the pixels of the motion target that no surface was drawn to.

#include "math/matrix.h"
#include "renderer/device_resources.h"
#include "renderer/render_graph.h"
#include "rhi/rhi.h"
#include "types.h"

namespace vse::renderer
{

/// Fills the background of `GBufferTargets::motion` from the camera alone.
///
/// - Thread-safety: thread-compatible; one view per object.
/// - Ownership: owns its device objects; the device is borrowed.
class MotionBackgroundPass final : public Recreatable
{
public:
    /// Makes the pass.
    ///
    /// - Param device: the device.
    /// - Aborts: `device` is null.
    /// - Ownership: the device is borrowed.
    explicit MotionBackgroundPass(rhi::Device* device);
    /// Destroys the device objects.
    ~MotionBackgroundPass() override;
    MotionBackgroundPass(const MotionBackgroundPass&) = delete;
    MotionBackgroundPass& operator=(const MotionBackgroundPass&) = delete;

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
    const char* RecreatableName() const override { return "motion background pass"; }

    /// Says whether the pass can run; it has no Metal shaders yet.
    ///
    /// - Fails: never.
    bool Valid() const { return pipeline_.IsValid(); }

    /// Declares the pass.
    ///
    /// - Param graph: the graph.
    /// - Param depth: the frame's depth, after every surface was drawn.
    /// - Param motion: the motion target.
    /// - Param width: its width.
    /// - Param height: its height.
    /// - Param reproject: from this frame's clip space to the previous one's, for a point infinitely far away.
    /// - Aborts: `graph` is null.
    /// - Ownership: the graph and the matrix are borrowed for the call; the pass is used until the graph ran.
    void AddToGraph(RenderGraph* graph, GraphResource depth, GraphResource motion, u32 width, u32 height,
                    const Mat4& reproject);

private:
    struct Push
    {
        Mat4 reproject = Mat4::Identity();
        f32 texel[4] = {};
    };
    static void Record(const PassExecuteContext& context, void* user);
    void Build();

    ScopedRegistration registration_;
    rhi::Device* device_ = nullptr;
    rhi::ShaderHandle vertex_;
    rhi::ShaderHandle fragment_;
    rhi::BindGroupLayoutHandle layout_;
    rhi::PipelineHandle pipeline_;
    GraphResource depth_;
    GraphResource motion_;
    u32 width_ = 0;
    u32 height_ = 0;
    Push push_;
};

}  // namespace vse::renderer
