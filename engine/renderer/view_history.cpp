#include "renderer/view_history.h"

#include "log/assert.h"
#include "renderer/lighting.h"

namespace vse::renderer
{

ViewHistories::ViewHistories(rhi::Device* device) : device_(device)
{
    ENGINE_ASSERT(device != nullptr, "ViewHistories: device is null");
}

ViewHistories::~ViewHistories()
{
    registration_.Reset();
    Release();
}

void ViewHistories::DestroyImages(ViewHistory* view)
{
    for (rhi::TextureHandle& image : view->image)
    {
        if (image.IsValid())
        {
            device_->DestroyTexture(image);
        }
        image = {};
    }
    view->width = 0;
    view->height = 0;
    view->DropImage();
}

void ViewHistories::Release()
{
    for (UniquePtr<ViewHistory>& view : views_)
    {
        DestroyImages(view.Get());
    }
    views_.Clear();
    live_ = false;
}

bool ViewHistories::Recreate(rhi::Device* device)
{
    device_ = device;
    live_ = true;
    return true;
}

ViewHistory* ViewHistories::View(u64 key, u64 frame)
{
    ViewHistory* found = nullptr;
    usize kept = 0;
    for (usize i = 0; i < views_.Size(); ++i)
    {
        ViewHistory* view = views_[i].Get();
        if (view->key != key && view->used + kUnusedFrames < frame)
        {
            DestroyImages(view);
            views_[i].Reset();
            continue;
        }
        if (view->key == key)
        {
            found = view;
        }
        if (kept != i)
        {
            views_[kept] = Move(views_[i]);
        }
        ++kept;
    }
    views_.Resize(kept);
    if (found == nullptr)
    {
        if (views_.Size() >= kMaxViews)
        {
            usize oldest = 0;
            for (usize i = 1; i < views_.Size(); ++i)
            {
                oldest = views_[i]->used < views_[oldest]->used ? i : oldest;
            }
            DestroyImages(views_[oldest].Get());
            views_[oldest] = MakeUnique<ViewHistory>();
            found = views_[oldest].Get();
        }
        else
        {
            views_.Push(MakeUnique<ViewHistory>());
            found = views_[views_.Size() - 1].Get();
        }
        found->key = key;
    }
    found->used = frame;
    return found;
}

bool ViewHistories::EnsureImages(ViewHistory* view, u32 width, u32 height)
{
    if (view->width == width && view->height == height && view->image[0].IsValid() && view->image[1].IsValid())
    {
        return true;
    }
    DestroyImages(view);
    rhi::TextureDesc desc;
    desc.width = width;
    desc.height = height;
    desc.format = kLightAccumFormat;
    desc.usage = rhi::TextureUsage::ColorAttachment | rhi::TextureUsage::Sampled | rhi::TextureUsage::CopySrc;
    desc.debug_name = "temporal_history";
    for (rhi::TextureHandle& image : view->image)
    {
        image = device_->CreateTexture(desc);
    }
    if (!view->image[0].IsValid() || !view->image[1].IsValid())
    {
        DestroyImages(view);
        return false;
    }
    view->width = width;
    view->height = height;
    return true;
}

void ViewHistories::Cut()
{
    for (UniquePtr<ViewHistory>& view : views_)
    {
        view->DropImage();
        view->has_camera = false;
        view->motion = MotionHistory();
    }
}

}  // namespace vse::renderer
