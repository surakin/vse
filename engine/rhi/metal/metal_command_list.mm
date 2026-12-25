// The Metal command list (Phase 21 Day 304; metal_command_list.h).

#include "rhi/metal/metal_command_list.h"

#include "cstr/cstr.h"
#include "cstr/format.h"
#include "cstr/mem_ops.h"

#include "log/assert.h"
#include "rhi/metal/metal_format.h"
#include "rhi/rhi_log.h"

#import <Foundation/Foundation.h>

namespace vse::rhi::metal
{

namespace
{

// The slices a texture has: a cube's `arrayLength` is 1, and its six faces are the slices 0 to 5.
NSUInteger SliceCount(id<MTLTexture> t)
{
    return t.textureType == MTLTextureTypeCube ? 6 : t.arrayLength;
}

MTLLoadAction LoadOf(LoadOp op)
{
    return op == LoadOp::Load ? MTLLoadActionLoad : op == LoadOp::Clear ? MTLLoadActionClear : MTLLoadActionDontCare;
}

MTLStoreAction StoreOf(StoreOp op)
{
    return op == StoreOp::Store ? MTLStoreActionStore : MTLStoreActionDontCare;
}

}  // namespace

void MetalCommandList::Recycle(u64 frame)
{
    // What Metal autoreleases here is let go here: the caller (a job thread, a test) may have no pool that drains.
    @autoreleasepool
    {
        ENGINE_ASSERT(phase_ != Phase::Recording, "CreateCommandList: a list from this slot is still recording");
        phase_ = Phase::Idle;
        frame_ = frame;
        failed_ = false;
        buffer_ = nil;
        query_touches_.Clear();
        chained_ = false;
        chain_ = nil;
    }
}

bool MetalCommandList::Recording()
{
    ENGINE_ASSERT(phase_ == Phase::Recording, "CommandList: a command outside Begin/End");
    return phase_ == Phase::Recording && !failed_;
}

void MetalCommandList::Fail(const char* what, const char* why)
{
    RhiLog(LogVerbosity::Error, "%s: %s; the list will not be submitted", what, why);
    failed_ = true;
}

void MetalCommandList::Begin()
{
    ENGINE_ASSERT(phase_ == Phase::Idle, "Begin: the list was already begun (lists are valid for one recording)");
    phase_ = Phase::Recording;
    failed_ = false;
    counts_ = Counts{};
    graphics_ = BindPoint{};
    compute_bind_ = BindPoint{};
    compute_bound_ = false;
    index_buffer_ = nil;
    label_count_ = 0;
    label_overflow_ = 0;
    labels_on_encoder_ = 0;
    // A retained command buffer: every resource it references stays alive until the GPU is done with it. Its own
    // autorelease pool: lists are recorded on long-lived job threads, whose pools never drain on their own.
    @autoreleasepool
    {
        buffer_ = [device_->Queue() commandBuffer];
    }
    if (buffer_ == nil)
    {
        Fail("Begin", "the queue gave no command buffer");
        return;
    }
    buffer_.label = @"engine command list";
}

void MetalCommandList::End()
{
    ENGINE_ASSERT(phase_ == Phase::Recording, "End: the list is not recording");
    ENGINE_ASSERT(!in_pass_, "End: a rendering pass is still open");
    ENGINE_ASSERT(label_count_ == 0 && label_overflow_ == 0, "End: a debug label is still open");
    EndEncoder();
    phase_ = Phase::Ended;
}

// ---- encoders ----

id<MTLCommandEncoder> MetalCommandList::CurrentEncoder() const
{
    switch (kind_)
    {
    case EncoderKind::Render: return render_;
    case EncoderKind::Blit: return blit_;
    case EncoderKind::Compute: return compute_;
    case EncoderKind::None: break;
    }
    return nil;
}

void MetalCommandList::EndEncoder()
{
    if (kind_ == EncoderKind::None)
    {
        return;
    }
    id<MTLCommandEncoder> encoder = CurrentEncoder();
    for (u32 i = 0; i < labels_on_encoder_; ++i)
    {
        [encoder popDebugGroup];
    }
    labels_on_encoder_ = 0;
    ChainUpdate();
    [encoder endEncoding];
    render_ = nil;
    blit_ = nil;
    compute_ = nil;
    kind_ = EncoderKind::None;
    // A new encoder starts with nothing bound: everything is applied again at the next draw or dispatch.
    binder_.Reset();
    for (BindPoint* point : {&graphics_, &compute_bind_})
    {
        point->pipeline_dirty = point->pipeline.IsValid();
        point->groups_dirty = ~0u;
        point->push_dirty = point->push_size != 0;
    }
}

void MetalCommandList::ChainWait()
{
    if (!chained_ || chain_ == nil)
    {
        return;
    }
    switch (kind_)
    {
    case EncoderKind::Render: [render_ waitForFence:chain_ beforeStages:MTLRenderStageVertex]; break;
    case EncoderKind::Blit: [blit_ waitForFence:chain_]; break;
    case EncoderKind::Compute: [compute_ waitForFence:chain_]; break;
    case EncoderKind::None: break;
    }
}

void MetalCommandList::ChainUpdate()
{
    if (!chained_ || kind_ == EncoderKind::None)
    {
        return;
    }
    id<MTLFence> fence = [device_->Mtl() newFence];
    switch (kind_)
    {
    case EncoderKind::Render: [render_ updateFence:fence afterStages:MTLRenderStageFragment]; break;
    case EncoderKind::Blit: [blit_ updateFence:fence]; break;
    case EncoderKind::Compute: [compute_ updateFence:fence]; break;
    case EncoderKind::None: break;
    }
    chain_ = fence;
}

void MetalCommandList::ReplayLabels()
{
    id<MTLCommandEncoder> encoder = CurrentEncoder();
    @autoreleasepool
    {
        for (u32 i = 0; i < label_count_; ++i)
        {
            [encoder pushDebugGroup:[NSString stringWithUTF8String:labels_[i].Data()]];
        }
    }
    labels_on_encoder_ = label_count_;
}

id<MTLBlitCommandEncoder> MetalCommandList::Blit()
{
    if (kind_ != EncoderKind::Blit)
    {
        EndEncoder();
        @autoreleasepool
        {
            blit_ = [buffer_ blitCommandEncoder];
        }
        kind_ = EncoderKind::Blit;
        ++counts_.blit_encoders;
        ChainWait();
        ReplayLabels();
    }
    return blit_;
}

id<MTLComputeCommandEncoder> MetalCommandList::Compute()
{
    if (kind_ != EncoderKind::Compute)
    {
        EndEncoder();
        @autoreleasepool
        {
            compute_ = [buffer_ computeCommandEncoder];
        }
        kind_ = EncoderKind::Compute;
        ++counts_.compute_encoders;
        ChainWait();
        ReplayLabels();
    }
    return compute_;
}

// ---- copies, barriers, mips ----

void MetalCommandList::CopyBuffer(BufferHandle src, BufferHandle dst, u64 src_offset, u64 dst_offset, u64 size)
{
    // What Metal autoreleases here is let go here: the caller (a job thread, a test) may have no pool that drains.
    @autoreleasepool
    {
        if (!Recording())
        {
            return;
        }
        ENGINE_ASSERT(!in_pass_, "CopyBuffer: inside a rendering pass");
        // Metal on macOS copies between buffers in 4-byte units (the RHI's contract lets a backend ask it).
        ENGINE_ASSERT(src_offset % 4 == 0 && dst_offset % 4 == 0 && size % 4 == 0,
                      "CopyBuffer: Metal needs offsets and a size that are multiples of 4");
        id<MTLBuffer> s = device_->BufferObject(src);
        id<MTLBuffer> d = device_->BufferObject(dst);
        if (s == nil || d == nil)
        {
            Fail("CopyBuffer", "a buffer is invalid or destroyed");
            return;
        }
        if (size == 0)
        {
            return;
        }
        [Blit() copyFromBuffer:s sourceOffset:src_offset toBuffer:d destinationOffset:dst_offset size:size];
    }
}

void MetalCommandList::CopyBufferToTexture(BufferHandle src, TextureHandle dst, const BufferTextureCopy& region)
{
    // What Metal autoreleases here is let go here: the caller (a job thread, a test) may have no pool that drains.
    @autoreleasepool
    {
        if (!Recording())
        {
            return;
        }
        ENGINE_ASSERT(!in_pass_, "CopyBufferToTexture: inside a rendering pass");
        id<MTLBuffer> s = device_->BufferObject(src);
        Format format = Format::Undefined;
        id<MTLTexture> t = device_->TextureObject(dst, &format);
        if (s == nil || t == nil)
        {
            Fail("CopyBufferToTexture", "a buffer or texture is invalid or destroyed");
            return;
        }
        ENGINE_ASSERT(region.mip_level < t.mipmapLevelCount && region.array_layer < SliceCount(t),
                      "CopyBufferToTexture: mip or layer out of range");
        const FormatProperties& fp = FormatInfo(format);
        const u32 width = MipExtent(static_cast<u32>(t.width), region.mip_level);
        const u32 height = MipExtent(static_cast<u32>(t.height), region.mip_level);
        const u32 depth = t.textureType == MTLTextureType3D ? MipExtent(static_cast<u32>(t.depth), region.mip_level)
                                                            : 1;
        const u64 row = FormatRowBytes(format, width);
        const u64 pitch = region.buffer_row_pitch != 0 ? region.buffer_row_pitch : row;
        const u32 block_rows = (height + fp.block_height - 1) / fp.block_height;
        ENGINE_ASSERT(pitch >= row && pitch % fp.bytes_per_block == 0 && region.buffer_offset % fp.bytes_per_block == 0,
                      "CopyBufferToTexture: a row pitch or offset that is not a multiple of the texel size");
        ENGINE_ASSERT(region.buffer_offset + pitch * block_rows * depth <= s.length,
                      "CopyBufferToTexture: the buffer is too small for the level");
        [Blit() copyFromBuffer:s
                   sourceOffset:region.buffer_offset
              sourceBytesPerRow:pitch
            sourceBytesPerImage:pitch * block_rows
                     sourceSize:MTLSizeMake(width, height, depth)
                      toTexture:t
               destinationSlice:t.textureType == MTLTextureType3D ? 0 : region.array_layer
               destinationLevel:region.mip_level
              destinationOrigin:MTLOriginMake(0, 0, 0)];
    }
}

void MetalCommandList::CopyTextureToBuffer(TextureHandle src, BufferHandle dst, const BufferTextureCopy& region)
{
    // What Metal autoreleases here is let go here: the caller (a job thread, a test) may have no pool that drains.
    @autoreleasepool
    {
        if (!Recording())
        {
            return;
        }
        ENGINE_ASSERT(!in_pass_, "CopyTextureToBuffer: inside a rendering pass");
        Format format = Format::Undefined;
        id<MTLTexture> t = device_->TextureObject(src, &format);
        id<MTLBuffer> d = device_->BufferObject(dst);
        if (t == nil || d == nil)
        {
            Fail("CopyTextureToBuffer", "a buffer or texture is invalid or destroyed");
            return;
        }
        ENGINE_ASSERT(region.mip_level < t.mipmapLevelCount && region.array_layer < SliceCount(t),
                      "CopyTextureToBuffer: mip or layer out of range");
        ENGINE_ASSERT(t.sampleCount == 1, "CopyTextureToBuffer: a multisampled texture cannot be copied (resolve it)");
        const FormatProperties& fp = FormatInfo(format);
        const u32 width = MipExtent(static_cast<u32>(t.width), region.mip_level);
        const u32 height = MipExtent(static_cast<u32>(t.height), region.mip_level);
        const u32 depth = t.textureType == MTLTextureType3D ? MipExtent(static_cast<u32>(t.depth), region.mip_level)
                                                            : 1;
        const u64 row = FormatRowBytes(format, width);
        const u64 pitch = region.buffer_row_pitch != 0 ? region.buffer_row_pitch : row;
        const u32 block_rows = (height + fp.block_height - 1) / fp.block_height;
        ENGINE_ASSERT(pitch >= row && pitch % fp.bytes_per_block == 0 && region.buffer_offset % fp.bytes_per_block == 0,
                      "CopyTextureToBuffer: a row pitch or offset that is not a multiple of the texel size");
        ENGINE_ASSERT(region.buffer_offset + pitch * block_rows * depth <= d.length,
                      "CopyTextureToBuffer: the buffer is too small for the level");
        [Blit() copyFromTexture:t
                         sourceSlice:t.textureType == MTLTextureType3D ? 0 : region.array_layer
                         sourceLevel:region.mip_level
                        sourceOrigin:MTLOriginMake(0, 0, 0)
                          sourceSize:MTLSizeMake(width, height, depth)
                            toBuffer:d
                   destinationOffset:region.buffer_offset
              destinationBytesPerRow:pitch
            destinationBytesPerImage:pitch * block_rows];
    }
}

void MetalCommandList::Barrier(BufferHandle buffer, ResourceState before, ResourceState)
{
    if (!Recording())
    {
        return;
    }
    ENGINE_ASSERT(!in_pass_, "Barrier: inside a rendering pass");
    ENGINE_ASSERT(device_->BufferObject(buffer) != nil, "Barrier: the buffer is invalid or destroyed");
    // Metal orders encoders and tracks the resource's use; only writes by one dispatch read by the next one in the same
    // compute encoder need a barrier (it costs nothing when Metal would have inserted it anyway).
    if (kind_ == EncoderKind::Compute && before == ResourceState::ShaderWrite)
    {
        [compute_ memoryBarrierWithScope:MTLBarrierScopeBuffers];
        ++counts_.memory_barriers;
        return;
    }
    ++counts_.skipped_barriers;
}

void MetalCommandList::Barrier(TextureHandle texture, ResourceState before, ResourceState)
{
    if (!Recording())
    {
        return;
    }
    ENGINE_ASSERT(!in_pass_, "Barrier: inside a rendering pass");
    ENGINE_ASSERT(device_->TextureObject(texture) != nil, "Barrier: the texture is invalid or destroyed");
    if (kind_ == EncoderKind::Compute && before == ResourceState::ShaderWrite)
    {
        [compute_ memoryBarrierWithScope:MTLBarrierScopeTextures];
        ++counts_.memory_barriers;
        return;
    }
    ++counts_.skipped_barriers;
}

void MetalCommandList::GenerateMips(TextureHandle texture)
{
    // What Metal autoreleases here is let go here: the caller (a job thread, a test) may have no pool that drains.
    @autoreleasepool
    {
        if (!Recording())
        {
            return;
        }
        ENGINE_ASSERT(!in_pass_, "GenerateMips: inside a rendering pass");
        Format format = Format::Undefined;
        id<MTLTexture> t = device_->TextureObject(texture, &format);
        if (t == nil)
        {
            Fail("GenerateMips", "the texture is invalid or destroyed");
            return;
        }
        ENGINE_ASSERT(t.mipmapLevelCount > 1, "GenerateMips: the texture has one mip level");
        ENGINE_ASSERT(device_->CanGenerateMips(format),
                      "GenerateMips: the format cannot be filtered and rendered (Device::CanGenerateMips)");
        // Metal halves each level with a linear filter in a blit: no compute shader.
        [Blit() generateMipmapsForTexture:t];
    }
}

// ---- rendering ----

void MetalCommandList::BeginRendering(const RenderingDesc& desc)
{
    ENGINE_ASSERT(phase_ == Phase::Recording, "BeginRendering: outside Begin/End");
    ENGINE_ASSERT(!in_pass_, "BeginRendering: a pass is already open");
    ENGINE_ASSERT(desc.color_count != 0 || desc.depth.texture.IsValid(), "BeginRendering: no attachments");
    // The pass is open from here even when the list has failed, so EndRendering and End pair with it as on a good list.
    in_pass_ = true;
    graphics_.pipeline = {};  // a graphics pipeline binding ends with the pass (the RHI's rule); the compute one stays
    if (!Recording())
    {
        return;
    }
    EndEncoder();
    @autoreleasepool
    {
        MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
        u32 width = 0;
        u32 height = 0;
        for (u32 c = 0; c < desc.color_count; ++c)
        {
            const ColorAttachmentDesc& a = desc.color[c];
            id<MTLTexture> t = device_->TextureObject(a.texture);
            if (t == nil)
            {
                Fail("BeginRendering", "a color attachment is invalid or destroyed");
                return;
            }
            ENGINE_ASSERT((t.usage & MTLTextureUsageRenderTarget) != 0,
                          "BeginRendering: a color attachment lacks ColorAttachment usage");
            ENGINE_ASSERT(c == 0 || (t.width == width && t.height == height), "BeginRendering: mismatched extents");
            width = static_cast<u32>(t.width);
            height = static_cast<u32>(t.height);
            pass.colorAttachments[c].texture = t;
            pass.colorAttachments[c].loadAction = LoadOf(a.load);
            pass.colorAttachments[c].storeAction = StoreOf(a.store);
            pass.colorAttachments[c].clearColor = MTLClearColorMake(a.clear_color[0], a.clear_color[1],
                                                                    a.clear_color[2], a.clear_color[3]);
        }
        if (desc.depth.texture.IsValid())
        {
            Format depth_format = Format::Undefined;
            id<MTLTexture> t = device_->TextureObject(desc.depth.texture, &depth_format);
            if (t == nil)
            {
                Fail("BeginRendering", "the depth attachment is invalid or destroyed");
                return;
            }
            ENGINE_ASSERT(desc.color_count == 0 || (t.width == width && t.height == height),
                          "BeginRendering: mismatched extents");
            width = static_cast<u32>(t.width);
            height = static_cast<u32>(t.height);
            pass.depthAttachment.texture = t;
            pass.depthAttachment.loadAction = LoadOf(desc.depth.load);
            pass.depthAttachment.storeAction = StoreOf(desc.depth.store);
            pass.depthAttachment.clearDepth = desc.depth.clear_depth;
            if (FormatInfo(depth_format).has_stencil)
            {
                // The stencil aspect follows the depth ops, and a clear sets it to 0 (the RHI's rule).
                pass.stencilAttachment.texture = t;
                pass.stencilAttachment.loadAction = LoadOf(desc.depth.load);
                pass.stencilAttachment.storeAction = StoreOf(desc.depth.store);
                pass.stencilAttachment.clearStencil = 0;
            }
        }
        render_ = [buffer_ renderCommandEncoderWithDescriptor:pass];
        if (render_ == nil)
        {
            Fail("BeginRendering", "Metal gave no render encoder");
            return;
        }
        kind_ = EncoderKind::Render;
        ++counts_.render_encoders;
        pass_width_ = width;
        pass_height_ = height;
        ChainWait();
        ReplayLabels();  // bind groups and push constants are applied at the first draw (EndEncoder marked them)
        // The default viewport and scissor are the attachments' extent (Metal's default too).
    }
}

void MetalCommandList::EndRendering()
{
    ENGINE_ASSERT(in_pass_, "EndRendering: no rendering pass is open");
    in_pass_ = false;
    EndEncoder();
    graphics_.pipeline = {};  // the pass's graphics pipeline ends with it; the compute one bound before the pass stays
    graphics_.pipeline_dirty = false;
}

void MetalCommandList::SetPipeline(PipelineHandle pipeline)
{
    if (!Recording())
    {
        return;
    }
    MetalPipelineInfo info;
    if (!device_->LookupPipeline(pipeline, &info))
    {
        Fail("SetPipeline", "the pipeline is invalid or destroyed");
        return;
    }
    ENGINE_ASSERT(info.compute != in_pass_, "SetPipeline: a graphics pipeline outside a pass or a compute one inside");
    compute_bound_ = info.compute;
    BindPoint& point = Current();
    if (pipeline == point.pipeline && !point.pipeline_dirty)
    {
        return;
    }
    point.pipeline = pipeline;
    point.info = static_cast<MetalPipelineInfo&&>(info);
    point.pipeline_dirty = true;
    point.groups_dirty = ~0u;  // another pipeline may put the same groups at other slots
    point.push_dirty = point.push_size != 0;
}

void MetalCommandList::SetBindGroup(u32 slot, BindGroupHandle group)
{
    if (!Recording())
    {
        return;
    }
    ENGINE_ASSERT(slot < kMaxBindGroups, "SetBindGroup: slot out of range");
    BindPoint& point = Current();
    point.groups[slot] = group;
    point.groups_dirty |= 1u << slot;
}

void MetalCommandList::SetPushConstants(u32 offset, const void* data, u32 size)
{
    if (!Recording())
    {
        return;
    }
    BindPoint& point = Current();
    ENGINE_ASSERT(point.pipeline.IsValid(), "SetPushConstants: no pipeline bound");
    ENGINE_ASSERT(offset % 4 == 0 && size % 4 == 0 && offset + size <= kMaxPushConstantBytes && data != nullptr,
                  "SetPushConstants: a range that is not 4-byte aligned or exceeds the push-constant range");
    MemCopy(point.push.Data() + offset, data, size);
    point.push_size = offset + size > point.push_size ? offset + size : point.push_size;
    point.push_dirty = true;
}

void MetalCommandList::SetViewport(const Viewport& viewport)
{
    if (!Recording())
    {
        return;
    }
    ENGINE_ASSERT(viewport.width > 0.0f && viewport.height > 0.0f, "SetViewport: a non-positive width or height");
    ENGINE_ASSERT(in_pass_, "SetViewport: Metal sets the viewport on a render encoder: call it inside a pass");
    if (render_ != nil)
    {
        [render_ setViewport:(MTLViewport){viewport.x, viewport.y, viewport.width, viewport.height, viewport.min_depth,
                                           viewport.max_depth}];
    }
}

void MetalCommandList::SetScissor(const ScissorRect& scissor)
{
    if (!Recording())
    {
        return;
    }
    ENGINE_ASSERT(in_pass_, "SetScissor: Metal sets the scissor on a render encoder: call it inside a pass");
    if (render_ == nil)
    {
        return;
    }
    // Metal refuses a rectangle that leaves the attachments: it is clipped to them (an empty one draws nothing).
    const i64 x0 = scissor.x < 0 ? 0 : scissor.x;
    const i64 y0 = scissor.y < 0 ? 0 : scissor.y;
    i64 x1 = static_cast<i64>(scissor.x) + scissor.width;
    i64 y1 = static_cast<i64>(scissor.y) + scissor.height;
    x1 = x1 > pass_width_ ? pass_width_ : x1;
    y1 = y1 > pass_height_ ? pass_height_ : y1;
    MTLScissorRect r;
    r.x = static_cast<NSUInteger>(x0 < pass_width_ ? x0 : pass_width_);
    r.y = static_cast<NSUInteger>(y0 < pass_height_ ? y0 : pass_height_);
    r.width = x1 > static_cast<i64>(r.x) ? static_cast<NSUInteger>(x1 - static_cast<i64>(r.x)) : 0;
    r.height = y1 > static_cast<i64>(r.y) ? static_cast<NSUInteger>(y1 - static_cast<i64>(r.y)) : 0;
    [render_ setScissorRect:r];
}

void MetalCommandList::SetVertexBuffer(u32 slot, BufferHandle buffer, u64 offset)
{
    if (!Recording())
    {
        return;
    }
    ENGINE_ASSERT(slot < kMaxVertexBindings, "SetVertexBuffer: slot out of range");
    ENGINE_ASSERT(in_pass_, "SetVertexBuffer: outside a rendering pass");
    id<MTLBuffer> b = device_->BufferObject(buffer);
    if (b == nil)
    {
        Fail("SetVertexBuffer", "the buffer is invalid or destroyed");
        return;
    }
    ENGINE_ASSERT(offset < b.length, "SetVertexBuffer: an offset past the end");
    [render_ setVertexBuffer:b offset:offset atIndex:MetalVertexBufferSlot(slot)];
}

void MetalCommandList::SetIndexBuffer(BufferHandle buffer, u64 offset, IndexType type)
{
    if (!Recording())
    {
        return;
    }
    id<MTLBuffer> b = device_->BufferObject(buffer);
    if (b == nil)
    {
        Fail("SetIndexBuffer", "the buffer is invalid or destroyed");
        return;
    }
    ENGINE_ASSERT(offset % (type == IndexType::UInt16 ? 2 : 4) == 0, "SetIndexBuffer: a misaligned offset");
    index_buffer_ = b;
    index_offset_ = offset;
    index_type_ = type;
}

bool MetalCommandList::ApplyRender()
{
    ENGINE_ASSERT(in_pass_, "Draw: outside a rendering pass");
    BindPoint& point = graphics_;
    ENGINE_ASSERT(point.pipeline.IsValid(), "Draw: no graphics pipeline bound");
    if (render_ == nil || !point.pipeline.IsValid())
    {
        return false;
    }
    if (point.pipeline_dirty)
    {
        [render_ setRenderPipelineState:point.info.render];
        [render_ setDepthStencilState:point.info.depth];
        [render_ setCullMode:point.info.cull];
        [render_ setFrontFacingWinding:point.info.winding];
        [render_ setTriangleFillMode:point.info.fill];
        [render_ setDepthClipMode:point.info.depth_clip];
        [render_ setDepthBias:point.info.depth_bias slopeScale:point.info.depth_bias_slope clamp:0.0f];
        point.pipeline_dirty = false;
    }
    const MetalStageSlots* fragment = &point.info.fragment;  // empty for a depth-only pipeline
    for (u32 set = 0; set < kMaxBindGroups; ++set)
    {
        if ((point.groups_dirty & (1u << set)) != 0 && point.groups[set].IsValid())
        {
            if (!binder_.BindRender(*device_, render_, &point.info.vertex, fragment, set, point.groups[set]))
            {
                Fail("Draw", "a bind group could not be bound");
                return false;
            }
        }
    }
    point.groups_dirty = 0;
    if (point.push_dirty)
    {
        binder_.PushRender(render_, &point.info.vertex, fragment, point.push.Data(), point.push_size);
        point.push_dirty = false;
    }
    counts_.binder_calls = binder_.IssuedCalls();
    return true;
}

void MetalCommandList::Draw(u32 vertex_count, u32 instance_count, u32 first_vertex, u32 first_instance)
{
    // What Metal autoreleases here is let go here: the caller (a job thread, a test) may have no pool that drains.
    @autoreleasepool
    {
        if (!Recording() || !ApplyRender() || vertex_count == 0 || instance_count == 0)
        {
            return;
        }
        [render_ drawPrimitives:graphics_.info.primitive
                    vertexStart:first_vertex
                    vertexCount:vertex_count
                  instanceCount:instance_count
                   baseInstance:first_instance];
    }
}

void MetalCommandList::DrawIndexed(u32 index_count, u32 instance_count, u32 first_index, i32 vertex_offset,
                                   u32 first_instance)
{
    // What Metal autoreleases here is let go here: the caller (a job thread, a test) may have no pool that drains.
    @autoreleasepool
    {
        if (!Recording())
        {
            return;
        }
        ENGINE_ASSERT(index_buffer_ != nil, "DrawIndexed: no index buffer bound");
        if (!ApplyRender() || index_buffer_ == nil || index_count == 0 || instance_count == 0)
        {
            return;
        }
        const u64 size = index_type_ == IndexType::UInt16 ? 2 : 4;
        // Strips restart at the all-ones index on Metal always (the RHI's primitive_restart asks for the same).
        [render_ drawIndexedPrimitives:graphics_.info.primitive
                            indexCount:index_count
                             indexType:index_type_ == IndexType::UInt16 ? MTLIndexTypeUInt16 : MTLIndexTypeUInt32
                           indexBuffer:index_buffer_
                     indexBufferOffset:index_offset_ + first_index * size
                         instanceCount:instance_count
                            baseVertex:vertex_offset
                          baseInstance:first_instance];
    }
}

bool MetalCommandList::ApplyCompute()
{
    ENGINE_ASSERT(!in_pass_, "Dispatch: inside a rendering pass");
    BindPoint& point = compute_bind_;
    ENGINE_ASSERT(point.pipeline.IsValid(), "Dispatch: no compute pipeline bound");
    if (!point.pipeline.IsValid())
    {
        return false;
    }
    id<MTLComputeCommandEncoder> encoder = Compute();
    if (point.pipeline_dirty)
    {
        [encoder setComputePipelineState:point.info.compute_state];
        point.pipeline_dirty = false;
    }
    for (u32 set = 0; set < kMaxBindGroups; ++set)
    {
        if ((point.groups_dirty & (1u << set)) != 0 && point.groups[set].IsValid())
        {
            if (!binder_.BindCompute(*device_, encoder, point.info.kernel, set, point.groups[set]))
            {
                Fail("Dispatch", "a bind group could not be bound");
                return false;
            }
        }
    }
    point.groups_dirty = 0;
    if (point.push_dirty)
    {
        binder_.PushCompute(encoder, point.info.kernel, point.push.Data(), point.push_size);
        point.push_dirty = false;
    }
    counts_.binder_calls = binder_.IssuedCalls();
    return true;
}

void MetalCommandList::Dispatch(u32 x, u32 y, u32 z)
{
    // What Metal autoreleases here is let go here: the caller (a job thread, a test) may have no pool that drains.
    @autoreleasepool
    {
        if (!Recording() || !ApplyCompute() || x == 0 || y == 0 || z == 0)
        {
            return;
        }
        [compute_ dispatchThreadgroups:MTLSizeMake(x, y, z) threadsPerThreadgroup:compute_bind_.info.threadgroup];
    }
}

// ---- indirect work ----
// The argument records of the RHI are the ones Metal reads (MTLDrawPrimitivesIndirectArguments,
// MTLDrawIndexedPrimitivesIndirectArguments, MTLDispatchThreadgroupsIndirectArguments); a Metal indirect call is one
// draw, so a count above one is not offered (`multi_draw_indirect` is off).

namespace
{

// The checks every indirect call shares; the buffer, or nil when the handle is stale (the call is then skipped).
id<MTLBuffer> CheckedIndirectBuffer(MetalDevice* device, BufferHandle buffer, u64 offset, u64 record_bytes, u32 count,
                                    u32 stride)
{
    id<MTLBuffer> b = device->BufferObject(buffer);
    ENGINE_ASSERT(b != nil, "CommandList: stale or invalid indirect buffer handle");
    if (b == nil)
    {
        return nil;
    }
    ENGINE_ASSERT(Has(device->BufferUsageOf(buffer), BufferUsage::Indirect),
                  "CommandList: the buffer lacks Indirect usage");
    ENGINE_ASSERT(offset % 4 == 0 && stride % 4 == 0, "CommandList: indirect offset or stride is not a multiple of 4");
    ENGINE_ASSERT(count <= 1 || stride >= record_bytes, "CommandList: indirect stride is below the record size");
    const u64 size = static_cast<u64>([b length]);
    const u64 last = count == 0 ? 0 : static_cast<u64>(count - 1) * (count > 1 ? stride : 0) + record_bytes;
    ENGINE_ASSERT(offset <= size && last <= size - offset,
                  "CommandList: the indirect records do not fit in the buffer");
    return b;
}

}  // namespace

void MetalCommandList::DrawIndirect(BufferHandle buffer, u64 offset, u32 draw_count, u32 stride)
{
    @autoreleasepool
    {
        if (!Recording())
        {
            return;
        }
        ENGINE_ASSERT(device_->Caps().indirect_draw, "CommandList::DrawIndirect: not supported by the device");
        ENGINE_ASSERT(draw_count <= device_->Caps().max_draw_indirect_count,
                      "CommandList::DrawIndirect: the draw count exceeds the device limit");
        id<MTLBuffer> b = CheckedIndirectBuffer(device_, buffer, offset, sizeof(IndirectDrawArgs), draw_count, stride);
        if (!Recording() || b == nil || draw_count == 0 || !ApplyRender())
        {
            return;
        }
        [render_ drawPrimitives:graphics_.info.primitive indirectBuffer:b indirectBufferOffset:offset];
    }
}

void MetalCommandList::DrawIndexedIndirect(BufferHandle buffer, u64 offset, u32 draw_count, u32 stride)
{
    @autoreleasepool
    {
        if (!Recording())
        {
            return;
        }
        ENGINE_ASSERT(index_buffer_ != nil, "DrawIndexedIndirect: no index buffer bound");
        ENGINE_ASSERT(device_->Caps().indirect_draw, "CommandList::DrawIndexedIndirect: not supported by the device");
        ENGINE_ASSERT(draw_count <= device_->Caps().max_draw_indirect_count,
                      "CommandList::DrawIndexedIndirect: the draw count exceeds the device limit");
        id<MTLBuffer> b = CheckedIndirectBuffer(device_, buffer, offset, sizeof(IndirectDrawIndexedArgs), draw_count,
                                                stride);
        if (!Recording() || b == nil || index_buffer_ == nil || draw_count == 0 || !ApplyRender())
        {
            return;
        }
        [render_ drawIndexedPrimitives:graphics_.info.primitive
                             indexType:index_type_ == IndexType::UInt16 ? MTLIndexTypeUInt16 : MTLIndexTypeUInt32
                           indexBuffer:index_buffer_
                     indexBufferOffset:index_offset_
                        indirectBuffer:b
                  indirectBufferOffset:offset];
    }
}

void MetalCommandList::DispatchIndirect(BufferHandle buffer, u64 offset)
{
    @autoreleasepool
    {
        if (!Recording())
        {
            return;
        }
        ENGINE_ASSERT(device_->Caps().indirect_dispatch, "CommandList::DispatchIndirect: not supported by the device");
        id<MTLBuffer> b = CheckedIndirectBuffer(device_, buffer, offset, sizeof(IndirectDispatchArgs), 1, 0);
        if (!Recording() || b == nil || !ApplyCompute())
        {
            return;
        }
        [compute_ dispatchThreadgroupsWithIndirectBuffer:b
                                    indirectBufferOffset:offset
                                   threadsPerThreadgroup:compute_bind_.info.threadgroup];
    }
}

// ---- timestamp queries ----

void MetalCommandList::ResetQueries(QueryPoolHandle pool, u32 first, u32 count)
{
    if (!Recording())
    {
        return;
    }
    ENGINE_ASSERT(!in_pass_, "ResetQueries: inside a rendering pass");
    ENGINE_ASSERT(device_->RecordQueries(pool, first, count) != nil,
                  "ResetQueries: the pool is invalid or destroyed, or the range lies outside it");
    for (u32 i = 0; i < count; ++i)
    {
        query_touches_.Push(MetalDevice::QueryTouch{pool, first + i, false});
    }
}

void MetalCommandList::WriteTimestamp(QueryPoolHandle pool, u32 index)
{
    if (!Recording())
    {
        return;
    }
    ENGINE_ASSERT(!in_pass_, "WriteTimestamp: inside a rendering pass");
    id<MTLBuffer> scratch = nil;
    id<MTLCounterSampleBuffer> samples = device_->RecordQueries(pool, index, 1, &scratch);
    ENGINE_ASSERT(samples != nil, "WriteTimestamp: the pool is invalid or destroyed, or the index lies outside it");
    if (samples == nil)
    {
        return;
    }
    // Apple GPUs sample counters at an encoder's start or end, and an encoder without a command is dropped: a blit
    // encoder of its own that fills a scratch buffer and samples at its end stands for the point in the commands. It
    // waits for the encoder before it and the one after it waits for it (the chain of fences), so the sample is taken
    // between the two.
    chained_ = true;
    EndEncoder();  // the first timestamp starts the chain: this updates the fence the next encoder waits for
    @autoreleasepool
    {
        MTLBlitPassDescriptor* pass = [MTLBlitPassDescriptor blitPassDescriptor];
        pass.sampleBufferAttachments[0].sampleBuffer = samples;
        pass.sampleBufferAttachments[0].startOfEncoderSampleIndex = MTLCounterDontSample;
        pass.sampleBufferAttachments[0].endOfEncoderSampleIndex = index;
        blit_ = [buffer_ blitCommandEncoderWithDescriptor:pass];
        kind_ = EncoderKind::Blit;
        ++counts_.blit_encoders;
        ChainWait();
        [blit_ fillBuffer:scratch range:NSMakeRange(0, 4) value:0];
        EndEncoder();
    }
    query_touches_.Push(MetalDevice::QueryTouch{pool, index, true});
}

// ---- debug labels ----

void MetalCommandList::PushDebugLabel(const char* name)
{
    ENGINE_ASSERT(phase_ == Phase::Recording, "PushDebugLabel: outside Begin/End");
    if (label_count_ == kMaxLabels || label_overflow_ != 0)
    {
        ++label_overflow_;  // deeper than 16: not shown; its pop is consumed first
        return;
    }
    FormatTo(labels_[label_count_].Data(), labels_[label_count_].Size(), "%s", name != nullptr ? name : "");
    ++label_count_;
    if (kind_ != EncoderKind::None)
    {
        @autoreleasepool
        {
            [CurrentEncoder() pushDebugGroup:[NSString stringWithUTF8String:labels_[label_count_ - 1].Data()]];
        }
        ++labels_on_encoder_;
    }
}

void MetalCommandList::PopDebugLabel()
{
    ENGINE_ASSERT(phase_ == Phase::Recording, "PopDebugLabel: outside Begin/End");
    if (label_overflow_ != 0)
    {
        --label_overflow_;
        return;
    }
    ENGINE_ASSERT(label_count_ != 0, "PopDebugLabel: no region is open");
    if (label_count_ == 0)
    {
        return;
    }
    --label_count_;
    if (kind_ != EncoderKind::None && labels_on_encoder_ > label_count_)
    {
        id<MTLCommandEncoder> encoder = CurrentEncoder();
        [encoder popDebugGroup];
        --labels_on_encoder_;
    }
}

}  // namespace vse::rhi::metal
