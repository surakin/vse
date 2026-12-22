#pragma once

//! Subpixel morphological anti-aliasing of the finished picture: edges, blend weights, blend.

#include "renderer/device_resources.h"
#include "renderer/render_graph.h"
#include "rhi/rhi.h"
#include "types.h"

namespace vse::renderer
{

/// The three passes of SMAA over the tone-mapped picture, with the method's two lookup tables.
///
/// - Thread-safety: thread-compatible.
/// - Ownership: borrows the device; owns its shaders, layouts, pipelines, sampler and table textures, which it makes
///   again from the compiled-in tables after a reset.
class SmaaPass final : public Recreatable
{
public:
    /// Creates everything but the pipeline of the output format.
    ///
    /// - Param device: the device; must outlive this object.
    /// - Ownership: `device` is borrowed.
    /// - Aborts: `device` is null.
    explicit SmaaPass(rhi::Device* device);
    /// Destroys what the pass made.
    ~SmaaPass() override;
    SmaaPass(const SmaaPass&) = delete;
    SmaaPass& operator=(const SmaaPass&) = delete;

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
    const char* RecreatableName() const override { return "smaa pass"; }

    /// Returns whether the shaders, layouts, sampler and tables were made.
    /// - Fails: never.
    bool Valid() const;

    /// Makes what depends on the output's format, before the frame decides to filter.
    ///
    /// - Param output_format: the format `AddToGraph` will write.
    /// - Returns: true when the filter can run.
    /// - Fails: false when the pass is not valid or its last pipeline could not be made.
    bool Prepare(rhi::Format output_format);
    /// Declares the three passes.
    ///
    /// - Param graph: the frame's graph.
    /// - Param source: the finished picture, read as `Sampled`.
    /// - Param output: where the smoothed picture goes, another texture of the same size.
    /// - Param width: their width.
    /// - Param height: their height.
    /// - Param output_format: the format of `output`.
    /// - Aborts: `graph` is null or `output_format` is undefined.
    /// - Ownership: the graph keeps a pointer to this object until it is executed.
    void AddToGraph(RenderGraph* graph, GraphResource source, GraphResource output, u32 width, u32 height,
                    rhi::Format output_format);

private:
    struct Stage
    {
        rhi::ShaderHandle fragment;
        rhi::BindGroupLayoutHandle layout;
        rhi::PipelineHandle pipeline;
    };
    struct Push
    {
        f32 metrics[4] = {};
    };
    static void RecordEdges(const PassExecuteContext& context, void* user);
    static void RecordWeights(const PassExecuteContext& context, void* user);
    static void RecordBlend(const PassExecuteContext& context, void* user);
    void Build();
    rhi::PipelineHandle MakePipeline(const Stage& stage, rhi::Format format, bool push_constants, const char* name);
    void Draw(const PassExecuteContext& context, const Stage& stage, GraphResource target,
              const rhi::BindGroupEntry* entries, u32 count, bool push_constants);

    ScopedRegistration registration_;
    rhi::Device* device_ = nullptr;
    rhi::ShaderHandle vertex_;
    Stage edges_;
    Stage weights_;
    Stage blend_;
    rhi::Format blend_format_ = rhi::Format::Undefined;
    rhi::SamplerHandle sampler_;
    rhi::TextureHandle area_;
    rhi::TextureHandle search_;
    GraphResource source_;
    GraphResource edges_target_;
    GraphResource weights_target_;
    GraphResource output_;
    u32 width_ = 0;
    u32 height_ = 0;
};

}  // namespace vse::renderer
