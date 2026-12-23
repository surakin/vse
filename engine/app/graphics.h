#pragma once

//! The drawing side of a program: the device, the swapchain, the renderer and the target of a screenshot.

#include "containers/span.h"
#include "containers/unique_ptr.h"
#include "renderer/mesh.h"
#include "containers/vector.h"
#include "platform/window.h"
#include "renderer/device_resources.h"
#include "renderer/render_settings.h"
#include "renderer/scene_frame.h"
#include "rhi/device_host.h"
#include "string_view.h"
#include "types.h"

namespace vse::app
{

class ProgramSettings;
class ScreenshotTexture;

/// How much of the drawing side a program wants.
enum class DrawingLevel : u8
{
    None,    ///< No device.
    Device,  ///< A device and, with a window, a swapchain; the program records its own frames.
    Scene,   ///< Those and a [[renderer::SceneFrame]] with its renderer, which draws a scene and a camera.
};

/// What a [[app::Graphics]] is made from.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: borrows everything it points to.
struct GraphicsDesc
{
    DrawingLevel level = DrawingLevel::None;              ///< What to make.
    os::Window* window = nullptr;                         ///< Null draws to a texture only.
    ProgramSettings* settings = nullptr;                  ///< The backend, the GPU and the renderer's settings.
    jobs::Scheduler* scheduler = nullptr;                 ///< For command recording; may be null.
    u32 target_width = 0;                                 ///< With no window: the texture's width.
    u32 target_height = 0;                                ///< With no window: its height.
    rhi::Format target_format = rhi::Format::RGBA8_SRGB;  ///< With no window: its format, four bytes a pixel.
    /// Lets the program complete the frame's set-up (font, object counts) before it is made; may be null.
    void (*setup)(renderer::SceneFrameSetup& setup, void* user) = nullptr;
    /// Completes the device's description before the device is made (faults to inject); may be null.
    void (*device_setup)(rhi::DeviceCreateInfo& info, void* user) = nullptr;
    /// The renderer is about to change something, naming the stage; may be null.
    void (*reset_begin)(const char* stage, void* user) = nullptr;
    /// The change ended, after `reset` if the device was made again; `ok` is false when it was rolled back.
    void (*reset_end)(bool ok, void* user) = nullptr;
    /// Called after the device was made again, before the frame takes it up; `device` is null when there is none.
    void (*reset)(rhi::Device* device, void* user) = nullptr;
    void* user = nullptr;  ///< Passed to each callback.
};

/// The device and what draws with it.
///
/// The members are torn down when the object is destroyed, after anything that derives from the application that owns
/// it: a program's GPU objects may be released by their own destructors.
///
/// - Thread-safety: thread-compatible; used on the application's thread.
/// - Ownership: owns the device, the swapchain, the renderer and the screenshot texture.
class Graphics
{
public:
    /// Makes an empty object.
    ///
    /// - Fails: never.
    Graphics();
    /// Waits for the device and destroys everything.
    ///
    /// - Fails: never.
    ~Graphics();
    Graphics(const Graphics&) = delete;
    Graphics& operator=(const Graphics&) = delete;

    /// Makes what `desc.level` asks for. Call once.
    ///
    /// - Param desc: what to make.
    /// - Returns: false, after logging why, when there is no device or the frame could not be made.
    /// - Ownership: borrows the window and the settings, which must outlive this object.
    /// - Fails: returns false, as described.
    bool Create(const GraphicsDesc& desc);

    /// Draws more over each frame `Draw` makes, the screenshot's included: after the scene, into the same target
    /// (`renderer::SceneFrame::SetFrameOverlay`); the frame's composition hooks are the program's own.
    ///
    /// - Param overlay: declares passes over `context.target`, or null for none.
    /// - Param user: passed to `overlay`; borrowed.
    /// - Fails: never; at a level other than `Scene` nothing is drawn.
    /// - Ownership: borrows `user` until the overlay is replaced.
    void SetOverlay(void (*overlay)(const renderer::FrameContext& context, void* user), void* user);
    /// Draws a scene to the window, or to the screenshot texture when there is none. Level `Scene` only.
    ///
    /// - Param scene: the objects and lights.
    /// - Param camera: the view.
    /// - Param seconds: the frame's time, for what animates in the shaders.
    /// - Param delta: the seconds since the last frame.
    /// - Returns: the renderer's status; `Failed` when there is no frame.
    /// - Fails: returns the status.
    renderer::FrameStatus Draw(const renderer::RenderScene& scene, const renderer::Camera& camera, f32 seconds,
                               f32 delta);

    /// Makes the device and swapchain again, for a program at level `Device` that finds its device lost: registered
    /// owners are released and recreated, then the reset hook is called. At level `Scene` the renderer does this
    /// itself.
    ///
    /// - Returns: false, after logging why, when no device could be had; `Device()` is then null.
    /// - Fails: returns false, as described, and at any other level.
    bool Recover();

    /// Makes the screenshot texture again at another size; what was drawn is gone. Call between frames.
    ///
    /// - Param width: in pixels.
    /// - Param height: in pixels.
    /// - Returns: false, after logging why.
    /// - Fails: returns false when there is no screenshot texture or it could not be made.
    bool ResizeTarget(u32 width, u32 height);

    /// Says that the screenshot texture was drawn and left in the `CopySrc` state; for a program at level `Device`.
    ///
    /// - Fails: never.
    void TargetDrawn();

    /// Writes the screenshot texture to a binary PPM file.
    ///
    /// - Param path: the file.
    /// - Returns: false, after logging why.
    /// - Ownership: borrows `path` for the call.
    /// - Fails: returns false when there is no texture, nothing was drawn to it since it was made, or reading or
    ///   writing fails.
    bool SaveScreenshot(StringView path);

    /// Reads the screenshot texture, four bytes a pixel.
    ///
    /// - Param rgba: receives the pixels.
    /// - Returns: false, after logging why.
    /// - Ownership: borrows `rgba` for the call.
    /// - Fails: as `SaveScreenshot`.
    bool ReadScreenshot(Vector<byte>* rgba);
    /// The width of the screenshot texture.
    ///
    /// - Fails: never.
    u32 TargetWidth() const { return width_; }
    /// Its height.
    ///
    /// - Fails: never.
    u32 TargetHeight() const { return height_; }

    /// Uploads meshes just made: one submission, waited for, after which they can be drawn. A reset uploads them again
    /// by itself (they must be recreatable).
    ///
    /// - Param meshes: created meshes.
    /// - Returns: false, after logging why, when there is no device or the submission failed.
    /// - Ownership: borrows the meshes for the call.
    /// - Fails: returns false, as described.
    bool Upload(Span<const renderer::GpuMeshPtr> meshes);

    /// Waits until the device has nothing left to do.
    ///
    /// - Fails: never.
    void WaitIdle();

    /// The device, or null.
    ///
    /// - Ownership: owned by this object; it changes at a reset.
    /// - Fails: never.
    rhi::Device* Device() const;
    /// The swapchain, or null.
    ///
    /// - Ownership: owned by this object; it changes at a reset.
    /// - Fails: never.
    rhi::Swapchain* Swapchain() const;
    /// The frame, or null below level `Scene`.
    ///
    /// - Ownership: owned by this object.
    /// - Fails: never.
    renderer::SceneFrame* Scene() { return frame_.Get(); }
    /// Where a program's GPU owners register, to be rebuilt at a reset.
    ///
    /// - Ownership: owned by this object.
    /// - Fails: never.
    renderer::DeviceResources& Resources() { return registry_; }
    /// The render settings the device was made with.
    ///
    /// - Ownership: owned by this object.
    /// - Fails: never.
    const renderer::RenderSettings& Settings() const { return settings_; }
    /// The screenshot texture, invalid when there is a window. A program at level `Device` draws into it, leaves it in
    /// the `CopySrc` state and calls `TargetDrawn`.
    ///
    /// - Fails: never.
    rhi::TextureHandle Target() const;
    /// The width of what is drawn to, over its height; 1 when there is nothing.
    ///
    /// - Fails: never.
    f32 AspectRatio() const;

private:
    static void ResetBegin(void* user, const char* stage);
    static void ResetEnd(void* user, bool ok);

    GraphicsDesc desc_;
    renderer::RenderSettings settings_;
    renderer::DeviceResources registry_;  // outlives the host, which reports to it
    rhi::DeviceHost host_;
    UniquePtr<renderer::SceneFrame> frame_;
    UniquePtr<ScreenshotTexture> target_;
    rhi::DeviceCreateInfo info_;  // what `Recover` makes the device from
    u32 epoch_ = 0;               // the device the program was last told about
    u32 width_ = 0;
    u32 height_ = 0;
    char adapter_[64] = {};
};

}  // namespace vse::app
