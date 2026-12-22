#pragma once

//! The pass that brings the picture drawn at the render scale to the output's size.

#include "renderer/device_resources.h"
#include "renderer/render_graph.h"
#include "rhi/rhi.h"
#include "types.h"

namespace vse::renderer
{

/// Draws one texture over a target of another size: a tent filter that covers every source texel when the source is
/// larger, bilinear when it is smaller, in linear light for sRGB targets.
///
/// - Thread-safety: thread-compatible.
/// - Ownership: borrows the device; owns its shaders, layout and the pipeline for the last output format.
class ScalePass final : public Recreatable
{
public:
    /// Creates the shaders and the bind group layout.
    ///
    /// - Param device: the device; must outlive this object.
    /// - Ownership: `device` is borrowed.
    /// - Aborts: `device` is null.
    explicit ScalePass(rhi::Device* device);
    /// Destroys the pipeline, shaders and layout.
    ~ScalePass() override;
    ScalePass(const ScalePass&) = delete;
    ScalePass& operator=(const ScalePass&) = delete;

    /// Registers the pass with a registry so it survives a device reset.
    ///
    /// - Param resources: the registry; null does nothing.
    /// - Returns: true if registered or `resources` is null.
    /// - Fails: returns false if the registry refused.
    /// - Ownership: the registry is borrowed.
    bool RegisterWith(DeviceResources* resources) { return registration_.Attach(resources, this, tiers::kPasses); }

    void Release() override;
    bool Recreate(rhi::Device* device) override;
    bool Live() const override { return device_ != nullptr && vertex_.IsValid(); }
    const char* RecreatableName() const override { return "scale pass"; }

    /// Returns whether the shaders and layout were created.
    /// - Fails: never.
    bool Valid() const;

    /// Declares the pass.
    ///
    /// - Param graph: the frame's graph.
    /// - Param source: the picture, read as `Sampled`.
    /// - Param source_width: its width (an import carries no description).
    /// - Param source_height: its height.
    /// - Param output: the target, written as a color attachment over its whole extent.
    /// - Param width: the output's width.
    /// - Param height: the output's height.
    /// - Param output_format: the format of `output`.
    /// - Aborts: `graph` is null or `output_format` is undefined.
    /// - Ownership: the graph keeps a pointer to this object until it is executed.
    void AddToGraph(RenderGraph* graph, GraphResource source, u32 source_width, u32 source_height, GraphResource output,
                    u32 width, u32 height, rhi::Format output_format);

private:
    struct Push
    {
        f32 ratio[2] = {1.0f, 1.0f};
        f32 size[2] = {1.0f, 1.0f};
    };
    static void Record(const PassExecuteContext& context, void* user);
    void Build();

    ScopedRegistration registration_;
    rhi::Device* device_ = nullptr;
    rhi::ShaderHandle vertex_;
    rhi::ShaderHandle fragment_;
    rhi::BindGroupLayoutHandle layout_;
    rhi::PipelineHandle pipeline_;
    rhi::Format pipeline_format_ = rhi::Format::Undefined;
    GraphResource source_;
    GraphResource output_;
    u32 source_width_ = 0;
    u32 source_height_ = 0;
    u32 width_ = 0;
    u32 height_ = 0;
};

}  // namespace vse::renderer
