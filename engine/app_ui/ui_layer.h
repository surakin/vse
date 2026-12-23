#pragma once

//! A user interface over a program's scene: the surface, its input and its drawing, wired into [[app::Application]].

#include "app/application.h"
#include "app/layer.h"
#include "containers/unique_ptr.h"
#include "renderer/glyph_atlas_texture.h"
#include "renderer/ui_renderer.h"
#include "string_view.h"
#include "text/font.h"
#include "text/glyph_atlas.h"
#include "types.h"
#include "ui/layout.h"
#include "ui/surface.h"
#include "ui/theme.h"
#include "ui_window/os_clipboard.h"
#include "ui_window/window_adapter.h"

namespace vse::app
{

/// What a [[app::UiLayer]] is made with.
///
/// - Thread-safety: thread-compatible plain data.
struct UiLayerDesc
{
    StringView font_file;  ///< The TrueType font of every text; read during `Start`.
    f32 scale = 0.0f;      ///< Pixels per logical unit; 0 follows the window's content scale (1 without a window).
};

/// A widget tree over the program: add widgets under `Root()`, call `Start` from `OnStart`, and the layer
/// feeds it the input, draws it over what `Application::Draw` renders (screenshots included, level
/// [[app::DrawingLevel::Scene]] only) and rebuilds it after a device reset. A program without a device still has the
/// widgets and their input.
///
/// What the interface uses does not reach the program. While a modal dialog or a popup is open it takes every key,
/// button, wheel and relative motion, and nothing reads as held. Otherwise it takes a press, a wheel turn or a key that
/// a widget or a shortcut handles, a press or a turn over a widget that can hold the focus (or inside one), and keys
/// while a text widget has the focus. The program gets the
/// release of everything whose press it got. Pointer moves are never taken.
///
/// - Thread-safety: owner-thread-only.
/// - Ownership: borrows the application, which must outlive it: make it a member of the program's class.
class UiLayer final : public Layer, private ui::FontProvider
{
public:
    UiLayer() = default;
    /// Takes the layer off the application and destroys what it made.
    ~UiLayer() override { Stop(); }
    UiLayer(const UiLayer&) = delete;
    UiLayer& operator=(const UiLayer&) = delete;

    /// Makes the surface at the window's size, or the screenshot's, and lays the layer over the program.
    ///
    /// - Param app: the program, from `OnStart` on.
    /// - Param desc: the font and the scale.
    /// - Returns: false when the font cannot be opened or the drawing objects cannot be made.
    /// - Fails: returns false, having logged why; nothing is then laid over the program.
    /// - Aborts: the layer is already started.
    /// - Ownership: `app` is borrowed.
    bool Start(Application& app, const UiLayerDesc& desc);
    /// Takes the layer off and destroys the surface and its widgets. Called from a widget's listener, it does so once
    /// the surface's frame is over.
    ///
    /// - Fails: never; safe to call twice or without `Start`.
    void Stop();
    /// Returns the surface, to build the widget tree on.
    ///
    /// - Aborts: the layer is not started.
    /// - Ownership: owned by the layer.
    ui::Surface& Surface();
    /// Returns the widget to add the program's own to: a [[ui::AnchorLayout]] over the whole surface, so each child is
    /// placed by its anchor and follows a resize.
    ///
    /// - Aborts: the layer is not started.
    /// - Ownership: owned by the surface.
    ui::Widget& Root();
    /// Gives the widgets an image to draw by `id` ([[ui::Image]], [[ui::Button::SetImage]]).
    ///
    /// - Param id: a non-zero [[ui::ImageId]].
    /// - Param source: what the image is; null takes it away. It must live until it is taken away or the layer stops.
    /// - Fails: never; before `Start` nothing is kept, and without a device nothing is drawn.
    /// - Aborts: `id` is 0, with the layer started.
    /// - Ownership: `source` is borrowed.
    void SetImage(ui::ImageId id, const renderer::ImageSource* source)
    {
        if (app_ != nullptr)
        {
            renderer_.SetImage(id, source);
        }
    }
    /// Returns the draw counters; all 0 without a device.
    ///
    /// - Fails: never.
    renderer::UiStats Stats() const { return renderer_.Stats(); }

    /// Gives the event to the widgets and judges whether the program may have it too.
    ///
    /// - Param event: the event.
    /// - Returns: true when the interface keeps it.
    /// - Fails: never.
    bool Takes(const os::InputEvent& event) override;
    /// Runs the widgets' frame: events are dispatched, listeners called and the layout done.
    ///
    /// - Param seconds: the time since the last frame.
    /// - Fails: never.
    void Update(f64 seconds) override;
    /// Releases in `state` what the program must not read as held.
    ///
    /// - Param state: the program's copy of what is down.
    /// - Fails: never.
    /// - Ownership: borrowed for the call.
    void Filter(os::InputState* state) override;
    /// Whether a modal or a popup is open.
    ///
    /// - Fails: never.
    bool Blocks() const override;

private:
    text::Font* Resolve(u32 family) override;
    bool OverControl(ui::Point point) const;
    bool RunFrame(f32 seconds);  // false when a listener stopped the layer
    bool Judge(const os::InputEvent& event, bool blocking, bool typing, bool handled);
    static void Draw(const renderer::FrameContext& context, void* user);

    Application* app_ = nullptr;
    text::FontLibrary library_;
    text::Font font_;
    text::GlyphAtlas atlas_;
    renderer::GlyphAtlasTexture pages_;
    renderer::UiRenderer renderer_;
    UniquePtr<ui::Surface> surface_;
    ui::Widget* root_ = nullptr;  // owned by the surface
    UniquePtr<ui::OsClipboard> clipboard_;
    ui::WindowAdapter adapter_;
    ui::DrawList list_;
    os::KeyboardState program_keys_;  // the keys and buttons whose press the program got
    u32 program_buttons_ = 0;
    f64 taken_scroll_x_ = 0.0;  // the wheel turns kept this frame
    f64 taken_scroll_y_ = 0.0;
    u32 inside_ = 0;  // calls into the surface under way, in which `Stop` waits
    bool stop_wanted_ = false;
    ui::Point pointer_;
};

}  // namespace vse::app
