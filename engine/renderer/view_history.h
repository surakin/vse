#pragma once

//! What the temporal filter keeps for each view from frame to frame: the history picture, the camera it was drawn
//! with and what each object's motion is measured from.

#include "containers/shared_ptr.h"
#include "containers/unique_ptr.h"
#include "containers/vector.h"
#include "math/matrix.h"
#include "math/vector.h"
#include "renderer/device_resources.h"
#include "renderer/gbuffer.h"
#include "rhi/rhi.h"
#include "types.h"

namespace vse::renderer
{

/// Whether the resolve that was to write a view's image ran: shared by the view and the pass that records it.
///
/// - Thread-safety: thread-compatible plain data.
struct TemporalWrite
{
    bool done = false;  ///< Set when the resolve was recorded.
};
/// Shared ownership of a [[renderer::TemporalWrite]].
using TemporalWritePtr = SharedPtr<TemporalWrite>;

/// One view's history.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: the images are destroyed by the `ViewHistories` that made them.
struct ViewHistory
{
    u64 key = 0;                              ///< The view it belongs to.
    u64 used = 0;                             ///< The last frame that asked for it.
    rhi::TextureHandle image[2];              ///< The two history pictures, written in turn.
    u32 width = 0;                            ///< Their width.
    u32 height = 0;                           ///< Their height.
    u32 current = 0;                          ///< The image the last frame wrote.
    bool image_valid = false;                 ///< Whether that image holds a picture to blend with.
    TemporalWritePtr write;                   ///< Of the last declared resolve: an abandoned frame leaves it not done.
    u32 jitter_index = 0;                     ///< Frames since the image was last invalid.
    bool has_camera = false;                  ///< Whether the previous frame's camera is below.
    Mat4 view_projection = Mat4::Identity();  ///< The previous frame's, without jitter.
    Vec3 camera_position = Vec3(0.0f, 0.0f, 0.0f);  ///< The previous camera's position.
    Vec3d origin = Vec3d(0.0, 0.0, 0.0);            ///< The scene's render origin then.
    MotionHistory motion;                           ///< The previous frame's objects.

    /// Forgets the picture, as after a camera cut.
    ///
    /// - Fails: never.
    void DropImage()
    {
        image_valid = false;
        jitter_index = 0;
    }
};

/// The histories of the views one scene frame draws.
///
/// - Thread-safety: thread-compatible.
/// - Ownership: owns the images; the device is borrowed.
class ViewHistories final : public Recreatable
{
public:
    /// The most frames (of any view) a view may go undrawn before its history is released.
    static constexpr u64 kUnusedFrames = 600;
    /// The most views kept; a further one takes the place of the one drawn longest ago.
    static constexpr usize kMaxViews = 8;

    /// Makes an empty set.
    ///
    /// - Param device: the device.
    /// - Aborts: `device` is null.
    /// - Ownership: the device is borrowed.
    explicit ViewHistories(rhi::Device* device);
    /// Destroys the images.
    ~ViewHistories() override;
    ViewHistories(const ViewHistories&) = delete;
    ViewHistories& operator=(const ViewHistories&) = delete;

    /// Registers for device resets.
    ///
    /// - Param resources: the registry; may be null.
    /// - Returns: false when registering failed.
    /// - Fails: by return value.
    /// - Ownership: the registry is borrowed until this is destroyed.
    bool RegisterWith(DeviceResources* resources) { return registration_.Attach(resources, this, tiers::kPasses); }

    /// Releases every view.
    ///
    /// - Fails: never.
    void Release() override;
    /// Takes the new device; views start again.
    ///
    /// - Param device: the new device.
    /// - Returns: true.
    /// - Fails: never.
    /// - Ownership: the device is borrowed.
    bool Recreate(rhi::Device* device) override;
    /// Says whether it has a device.
    ///
    /// - Fails: never.
    bool Live() const override { return live_; }
    /// Names it in reports.
    ///
    /// - Fails: never.
    /// - Ownership: a static string.
    const char* RecreatableName() const override { return "view histories"; }

    /// Returns a view's history, making it when it is new, and releases those unused for `kUnusedFrames`.
    ///
    /// - Param key: the view.
    /// - Param frame: this frame's number; rising.
    /// - Fails: never.
    /// - Ownership: borrowed until the next call.
    ViewHistory* View(u64 key, u64 frame);

    /// Gives a view images of a size; a change of size drops the picture.
    ///
    /// - Param view: one of these views.
    /// - Param width: the width.
    /// - Param height: the height.
    /// - Returns: false when an image could not be made.
    /// - Fails: by return value.
    /// - Ownership: `view` is borrowed for the call.
    bool EnsureImages(ViewHistory* view, u32 width, u32 height);

    /// Destroys a view's images, for a view that is not filtered; they are made again when asked for.
    ///
    /// - Param view: one of these views.
    /// - Fails: never.
    /// - Ownership: `view` is borrowed for the call.
    void DropImages(ViewHistory* view) { DestroyImages(view); }

    /// Forgets every view's picture and previous frame: a camera cut.
    ///
    /// - Fails: never.
    void Cut();

    /// Returns how many views are kept.
    ///
    /// - Fails: never.
    usize Count() const { return views_.Size(); }

private:
    void DestroyImages(ViewHistory* view);

    ScopedRegistration registration_;
    rhi::Device* device_ = nullptr;
    bool live_ = true;
    Vector<UniquePtr<ViewHistory>> views_;
};

}  // namespace vse::renderer
