#include "renderer/shadow_atlas_map.h"

#include "log/assert.h"
#include "renderer/renderer_log.h"
#include "renderer/shadow_pass.h"

namespace vse::renderer
{

ShadowAtlasMap::ShadowAtlasMap(rhi::Device* device) : device_(device)
{
    ENGINE_ASSERT(device != nullptr, "ShadowAtlasMap: device is null");
}

ShadowAtlasMap::~ShadowAtlasMap()
{
    registration_.Reset();
    Release();
}

void ShadowAtlasMap::Release()
{
    Drop();
    device_ = nullptr;
}

bool ShadowAtlasMap::Recreate(rhi::Device* device)
{
    device_ = device;
    return true;
}

void ShadowAtlasMap::Drop()
{
    if (device_ != nullptr && texture_.IsValid())
    {
        device_->DestroyTexture(texture_);
    }
    texture_ = {};
    format_ = rhi::Format::Undefined;
    failed_size_ = 0;
    cache_.Clear();
    has_contents_ = false;
}

bool ShadowAtlasMap::Ensure(const ShadowPreset& preset)
{
    if (device_ == nullptr || preset.atlas_size == 0 || preset.atlas_size == failed_size_)
    {
        return false;
    }
    if (texture_.IsValid() && plan_.AtlasSize() == preset.atlas_size && plan_.MaxTile() == preset.max_tile_size)
    {
        return true;
    }
    Drop();
    rhi::TextureDesc desc;
    desc.width = preset.atlas_size;
    desc.height = preset.atlas_size;
    desc.format = ShadowMapFormat(*device_);
    desc.usage = rhi::TextureUsage::DepthAttachment | rhi::TextureUsage::Sampled | rhi::TextureUsage::CopySrc;
    desc.debug_name = "shadow_atlas";
    if (desc.format != rhi::Format::Undefined)
    {
        texture_ = device_->CreateTexture(desc);
    }
    if (!texture_.IsValid())
    {
        failed_size_ = preset.atlas_size;
        RenderLog(LogVerbosity::Error, "ShadowAtlasMap: no room for an atlas of %u texels", preset.atlas_size);
        return false;
    }
    format_ = desc.format;
    plan_.Reset(preset.atlas_size, preset.max_tile_size);
    return true;
}

}  // namespace vse::renderer
