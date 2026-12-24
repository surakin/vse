#include "app/graphics.h"

#include "app/program_settings.h"
#include "containers/vector.h"
#include "cstr/format.h"
#include "cstr/mem_ops.h"
#include "io/file.h"
#include "io/path.h"
#include "log/output.h"
#include "renderer/shared_settings.h"
#include "rhi/rhi.h"

namespace vse::app
{

// The texture a screenshot is drawn to. It registers like any owner of device objects, so a reset releases it before
// the old device goes and makes it again on the new one.
class ScreenshotTexture final : public renderer::Recreatable
{
public:
    ~ScreenshotTexture() override
    {
        registration_.Reset();
        Release();
    }
    bool Create(rhi::Device* device, renderer::DeviceResources* registry, u32 width, u32 height, rhi::Format format)
    {
        format_ = format;
        width_ = width;
        height_ = height;
        return Recreate(device) && registration_.Attach(registry, this, renderer::tiers::kPasses);
    }
    void Release() override
    {
        if (texture_.IsValid())
        {
            device_->DestroyTexture(texture_);
            texture_ = rhi::TextureHandle();
        }
    }
    bool Recreate(rhi::Device* device) override
    {
        device_ = device;
        rhi::TextureDesc desc;
        desc.width = width_;
        desc.height = height_;
        desc.format = format_;
        desc.usage = rhi::TextureUsage::ColorAttachment | rhi::TextureUsage::CopySrc;
        texture_ = device->CreateTexture(desc);
        state = rhi::ResourceState::Undefined;
        return texture_.IsValid();
    }
    bool Live() const override { return texture_.IsValid(); }
    const char* RecreatableName() const override { return "screenshot texture"; }
    rhi::TextureHandle Handle() const { return texture_; }
    bool Resize(u32 width, u32 height)
    {
        Release();
        width_ = width;
        height_ = height;
        return Recreate(device_);
    }

    rhi::ResourceState state = rhi::ResourceState::Undefined;  // what the last frame left it in

private:
    rhi::Device* device_ = nullptr;
    rhi::TextureHandle texture_;
    u32 width_ = 0;
    u32 height_ = 0;
    rhi::Format format_ = rhi::Format::RGBA8_SRGB;
    renderer::ScopedRegistration registration_;
};

Graphics::Graphics() = default;

Graphics::~Graphics()
{
    WaitIdle();
    if (frame_ != nullptr)
    {
        frame_->Destroy();
        frame_ = nullptr;
    }
    target_ = nullptr;
    host_.Destroy();
}

bool Graphics::Create(const GraphicsDesc& desc)
{
    desc_ = desc;
    if (desc.level == DrawingLevel::None)
    {
        return true;
    }
    settings_ = renderer::RenderSettingsFromSnapshot(desc.settings->GetRegistry(), *desc.settings->Get().Snapshot());
    // The renderer changes the window on a change of the setting: what was chosen before this start is asked for here.
    if (desc.window != nullptr && settings_.GetBool(renderer::settings::kFullscreen))
    {
        static_cast<void>(desc.window->SetFullscreen(true));  // a window that cannot stays as it is
    }
    rhi::DeviceCreateInfo base;
    desc.settings->FillDeviceCreateInfo(&base);
    base.window = desc.window;
    if (desc.device_setup != nullptr)
    {
        desc.device_setup(base, desc.user);
    }
    renderer::MakeDeviceCreateInfo(settings_, base, adapter_, &info_);
    host_.AddObserver(&registry_, 0);
    if (!host_.Create(info_, renderer::MakeSwapchainDesc(settings_)))
    {
        out::PrintError("no %s device: %s\n", BackendLabel(info_.backend), host_.LastError());
        return false;
    }
    if (desc.window == nullptr)
    {
        width_ = desc.target_width;
        height_ = desc.target_height;
        target_ = MakeUnique<ScreenshotTexture>();
        if (!target_->Create(host_.GetDevice(), &registry_, width_, height_, desc.target_format))
        {
            out::PrintError("could not create a %u by %u target\n", width_, height_);
            return false;
        }
    }
    epoch_ = host_.GetDevice()->Epoch();
    if (desc.level != DrawingLevel::Scene)
    {
        return true;
    }
    renderer::SceneFrameSetup setup;
    setup.device = host_.GetDevice();
    setup.swapchain = host_.GetSwapchain();
    setup.scheduler = desc.scheduler;
    setup.resources = &registry_;
    setup.host = &host_;
    setup.create_info = base;
    setup.initial_settings = &settings_;
    setup.window = desc.window;
    if (desc.setup != nullptr)
    {
        desc.setup(setup, desc.user);
    }
    frame_ = MakeUnique<renderer::SceneFrame>();
    if (!frame_->Create(setup))
    {
        out::PrintError("could not create the renderer: %s\n", frame_->LastError());
        frame_ = nullptr;
        return false;
    }
    frame_->GetRenderer()->SetResetCallbacks(&ResetBegin, &ResetEnd, this);
    return true;
}

void Graphics::ResetBegin(void* user, const char* stage)
{
    const Graphics& self = *static_cast<const Graphics*>(user);
    if (self.desc_.reset_begin != nullptr)
    {
        self.desc_.reset_begin(stage, self.desc_.user);
    }
}

void Graphics::ResetEnd(void* user, bool ok)
{
    Graphics& self = *static_cast<Graphics*>(user);
    renderer::Renderer& renderer = *self.frame_->GetRenderer();
    rhi::Device* device = renderer.GetDevice();
    if (device != nullptr)
    {
        self.frame_->Rebind(device, renderer.GetSwapchain());  // first: the hook may use the frame
    }
    // This callback also ends changes that keep the device (the swapchain, the pipelines).
    const u32 epoch = device != nullptr ? device->Epoch() : 0;
    if (epoch != self.epoch_)
    {
        self.epoch_ = epoch;
        if (self.desc_.reset != nullptr)
        {
            self.desc_.reset(device, self.desc_.user);
        }
    }
    if (self.desc_.reset_end != nullptr)
    {
        self.desc_.reset_end(ok, self.desc_.user);
    }
}

bool Graphics::Recover()
{
    if (desc_.level != DrawingLevel::Device || host_.GetDevice() == nullptr)
    {
        return false;
    }
    const bool ok = host_.Recreate(info_, renderer::MakeSwapchainDesc(settings_));
    if (!ok)
    {
        out::PrintError("could not make the device again: %s\n", host_.LastError());
    }
    rhi::Device* device = host_.GetDevice();
    epoch_ = device != nullptr ? device->Epoch() : 0;
    if (desc_.reset != nullptr)
    {
        desc_.reset(device, desc_.user);
    }
    return ok;
}

bool Graphics::ResizeTarget(u32 width, u32 height)
{
    if (target_ == nullptr || !target_->Live())
    {
        out::PrintError("screenshot: there is no target to resize\n");
        return false;
    }
    if (width == width_ && height == height_)
    {
        return true;
    }
    WaitIdle();
    width_ = width;
    height_ = height;
    if (!target_->Resize(width, height))
    {
        out::PrintError("could not create a %u by %u target\n", width, height);
        return false;
    }
    return true;
}

void Graphics::TargetDrawn()
{
    if (target_ != nullptr)
    {
        target_->state = rhi::ResourceState::CopySrc;
    }
}

void Graphics::SetOverlay(void (*overlay)(const renderer::FrameContext& context, void* user), void* user)
{
    if (frame_ == nullptr)
    {
        return;
    }
    frame_->SetFrameOverlay(overlay, user);
}

renderer::FrameStatus Graphics::Draw(const renderer::RenderScene& scene, const renderer::Camera& camera, f32 seconds,
                                     f32 delta)
{
    if (frame_ == nullptr)
    {
        return renderer::FrameStatus::Failed;
    }
    frame_->SetTime(seconds, delta);
    if (desc_.window != nullptr)
    {
        return frame_->Render(&scene, &camera, nullptr);
    }
    renderer::FrameTarget target;
    if (target_ == nullptr || !target_->Live())
    {
        return renderer::FrameStatus::Failed;
    }
    target.texture = target_->Handle();
    target.width = width_;
    target.height = height_;
    target.format = desc_.target_format;
    target.initial = target_->state;
    target.final_state = rhi::ResourceState::CopySrc;
    const renderer::FrameStatus status = frame_->Render(&scene, &camera, &target);
    if (status == renderer::FrameStatus::Ok)
    {
        target_->state = rhi::ResourceState::CopySrc;
    }
    return status;
}

bool Graphics::ReadScreenshot(Vector<byte>* rgba)
{
    rhi::Device* device = Device();
    if (device == nullptr || target_ == nullptr || !target_->Live())
    {
        out::PrintError("screenshot: nothing was drawn to\n");
        return false;
    }
    if (target_->state != rhi::ResourceState::CopySrc)
    {
        out::PrintError("screenshot: nothing was drawn\n");
        return false;
    }
    rgba->Resize(static_cast<usize>(width_) * height_ * 4);
    device->WaitIdle();
    if (!device->ReadbackTexture(target_->Handle(), 0, 0, rgba->Data(), rgba->Size(), rhi::ResourceState::CopySrc))
    {
        out::PrintError("screenshot: could not read the image back\n");
        return false;
    }
    return true;
}

bool Graphics::SaveScreenshot(StringView path)
{
    Vector<byte> rgba;
    if (!ReadScreenshot(&rgba))
    {
        return false;
    }
    char header[64];
    const usize header_length = static_cast<usize>(
        FormatTo(header, sizeof(header), "P6\n%u %u\n255\n", width_, height_));
    Vector<byte> file;
    file.Resize(header_length + static_cast<usize>(width_) * height_ * 3);
    MemCopy(file.Data(), header, header_length);
    for (usize i = 0; i < static_cast<usize>(width_) * height_; ++i)
    {
        MemCopy(file.Data() + header_length + i * 3, rgba.Data() + i * 4, 3);
    }
    io::Path where;
    if (!io::Path::Parse(path, io::NativePathStyle(), &where) || !io::WriteFile(where, file.Data(), file.Size()).Ok())
    {
        out::PrintError("screenshot: could not write the file\n");
        return false;
    }
    return true;
}

rhi::TextureHandle Graphics::Target() const
{
    return target_ != nullptr ? target_->Handle() : rhi::TextureHandle();
}

bool Graphics::Upload(Span<const renderer::GpuMeshPtr> meshes)
{
    rhi::Device* device = Device();
    if (device == nullptr)
    {
        out::PrintError("upload: there is no device\n");
        return false;
    }
    device->BeginFrame();
    rhi::CommandList* list = device->CreateCommandList();
    if (list == nullptr)
    {
        device->EndFrame();
        out::PrintError("upload: no command list\n");
        return false;
    }
    list->Begin();
    for (usize i = 0; i < meshes.Size(); ++i)
    {
        meshes[i]->RecordPrepare(list);
    }
    list->End();
    rhi::CommandList* lists[] = {list};
    const bool submitted = device->Submit(lists, 1) != 0;
    device->EndFrame();
    device->WaitIdle();
    if (!submitted)
    {
        out::PrintError("upload: the submission failed\n");
        return false;
    }
    for (usize i = 0; i < meshes.Size(); ++i)
    {
        meshes[i]->MarkReady();
    }
    return true;
}

void Graphics::WaitIdle()
{
    if (rhi::Device* device = Device())
    {
        device->WaitIdle();
    }
}

rhi::Device* Graphics::Device() const
{
    return frame_ != nullptr ? frame_->GetRenderer()->GetDevice() : host_.GetDevice();
}

rhi::Swapchain* Graphics::Swapchain() const
{
    return frame_ != nullptr ? frame_->GetRenderer()->GetSwapchain() : host_.GetSwapchain();
}

f32 Graphics::AspectRatio() const
{
    u32 width = width_;
    u32 height = height_;
    if (const rhi::Swapchain* swapchain = Swapchain())
    {
        width = swapchain->Width();
        height = swapchain->Height();
    }
    return width > 0 && height > 0 ? static_cast<f32>(width) / static_cast<f32>(height) : 1.0f;
}

}  // namespace vse::app
