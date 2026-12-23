#include "app_ui/ui_layer.h"

#include "io/path.h"
#include "lang/scalar.h"
#include "log/assert.h"
#include "log/output.h"
#include "rhi/rhi.h"

namespace vse::app
{

bool UiLayer::Start(Application& app, const UiLayerDesc& desc)
{
    ENGINE_ASSERT(app_ == nullptr, "UiLayer::Start: already started");
    if (!library_.Initialize().Ok() ||
        !text::Font::OpenFile(library_, io::Path(desc.font_file), text::FontOptions{}, &font_).Ok())
    {
        out::PrintError("ui: cannot open the font\n");
        return false;
    }
    app_ = &app;
    os::Window* window = app.Window();
    rhi::Device* device = app.Gpu().Device();
    const bool follow = desc.scale <= 0.0f;
    f32 scale = desc.scale;
    if (follow)
    {
        scale = window != nullptr ? window->ContentScale() : 1.0f;
    }
    u32 width = app.Description().screenshot_width;
    u32 height = app.Description().screenshot_height;
    if (window != nullptr)
    {
        width = window->Width();
        height = window->Height();
    }
    surface_ = MakeUnique<ui::Surface>(static_cast<f32>(width) / scale, static_cast<f32>(height) / scale, scale);
    surface_->SetFontProvider(this);
    auto root = MakeUnique<ui::AnchorLayout>(StringView("app root"));
    ui::LayoutProps fill;
    fill.fill_parent = true;
    root->SetProps(fill);
    root_ = surface_->Root()->AddChild(UniquePtr<ui::Widget>(root.Release()));
    if (window != nullptr)
    {
        adapter_.SetFollowWindowScale(follow);
        clipboard_ = MakeUnique<ui::OsClipboard>(window);
        surface_->SetClipboard(clipboard_.Get());
        adapter_.SetClipboard(clipboard_.Get());
    }
    if (device != nullptr)
    {
        renderer::UiRendererDesc ud;
        ud.color_format = window != nullptr ? app.Gpu().Swapchain()->ImageFormat()
                                            : app.Description().screenshot_format;
        renderer::DeviceResources* resources = &app.Gpu().Resources();
        if (!pages_.Create(device, &atlas_, resources) || !renderer_.Create(device, &pages_, ud, resources))
        {
            out::PrintError("ui: cannot create the renderer\n");
            Stop();
            return false;
        }
        app.Gpu().SetOverlay(&UiLayer::Draw, this);
    }
    // What is held already is the program's: it saw the presses.
    program_keys_ = app.InputNow().keyboard;
    program_buttons_ = app.InputNow().mouse_buttons;
    app.SetLayer(this);
    return true;
}

void UiLayer::Stop()
{
    if (app_ == nullptr)
    {
        return;
    }
    if (inside_ > 0)
    {
        stop_wanted_ = true;  // the surface is dispatching: whoever is inside comes back here
        return;
    }
    stop_wanted_ = false;
    app_->SetLayer(nullptr);
    app_->Gpu().SetOverlay(nullptr, nullptr);
    app_->Gpu().WaitIdle();
    renderer_.Destroy();
    pages_.Destroy();
    surface_ = nullptr;
    root_ = nullptr;
    clipboard_ = nullptr;
    adapter_ = ui::WindowAdapter();
    program_keys_.ReleaseAll();
    program_buttons_ = 0;
    taken_scroll_x_ = 0.0;
    taken_scroll_y_ = 0.0;
    app_ = nullptr;
}

ui::Surface& UiLayer::Surface()
{
    ENGINE_ASSERT(surface_ != nullptr, "UiLayer::Surface: not started");
    return *surface_;
}

ui::Widget& UiLayer::Root()
{
    ENGINE_ASSERT(root_ != nullptr, "UiLayer::Root: not started");
    return *root_;
}

text::Font* UiLayer::Resolve(u32)
{
    return &font_;
}

bool UiLayer::Blocks() const
{
    return surface_->TopModal() != nullptr || surface_->TopPopup() != nullptr;
}

bool UiLayer::OverControl(ui::Point point) const
{
    for (const ui::Widget* w = surface_->WidgetAt(point); w != nullptr; w = w->Parent())
    {
        if (w->Focusable())
        {
            return true;
        }
    }
    return false;
}

bool UiLayer::RunFrame(f32 seconds)
{
    ++inside_;
    surface_->Frame(seconds, &list_, &atlas_);
    --inside_;
    if (stop_wanted_)
    {
        Stop();
        return false;
    }
    return true;
}

bool UiLayer::Takes(const os::InputEvent& event)
{
    // Under mouse look the pointer stands where it was taken: its buttons and wheel are the program's, not those of
    // whatever widget happens to lie there.
    if (app_->MouseLook() && !Blocks())
    {
        if (event.type == os::InputEventType::Wheel)
        {
            return false;
        }
        if (event.type == os::InputEventType::PointerButton && (event.down || (program_buttons_ & event.button) != 0))
        {
            program_buttons_ = event.down ? program_buttons_ | event.button : program_buttons_ & ~event.button;
            return false;
        }
    }
    // The event is dispatched at once, so that the interface is as this event finds it (laid out, the first frame's
    // included) and says whether it used it.
    if (!RunFrame(0.0f))
    {
        return false;
    }
    const bool blocking = Blocks();
    const ui::Widget* focus = surface_->Focus();
    const bool typing = focus != nullptr && focus->AcceptsText();
    const u64 handled_before = surface_->HandledCount();
    // Listeners run both while the event is posted (a drag, a resize) and in the frame. One may stop the layer: the
    // event it was given was the interface's.
    ++inside_;
    if (os::Window* window = app_->Window())
    {
        adapter_.Post(*window, *surface_, event);
    }
    else
    {
        adapter_.PostInput(*surface_, event);
    }
    surface_->Frame(0.0f, &list_, &atlas_);
    --inside_;
    const bool taken = Judge(event, blocking, typing, surface_->HandledCount() != handled_before);
    if (stop_wanted_)
    {
        Stop();
    }
    return taken;
}

bool UiLayer::Judge(const os::InputEvent& event, bool blocking, bool typing, bool handled)
{
    const f32 inverse = 1.0f / surface_->Scale();
    switch (event.type)
    {
    case os::InputEventType::KeyDown:
        // A repeat of a key whose press the program never got is not a new press for it.
        if (blocking || typing || handled || (event.repeat && !program_keys_.IsDown(event.key)))
        {
            return true;
        }
        program_keys_.SetDown(event.key, true);
        return false;
    case os::InputEventType::KeyUp:
    {
        const bool mine = !program_keys_.IsDown(event.key);
        program_keys_.SetDown(event.key, false);
        return mine;
    }
    case os::InputEventType::Text: return blocking || typing;
    case os::InputEventType::PointerMove:
    case os::InputEventType::PointerEnter:
        pointer_ = ui::Point(static_cast<f32>(event.x) * inverse, static_cast<f32>(event.y) * inverse);
        return false;
    case os::InputEventType::PointerButton:
        pointer_ = ui::Point(static_cast<f32>(event.x) * inverse, static_cast<f32>(event.y) * inverse);
        if (event.down)
        {
            if (blocking || handled || OverControl(pointer_))
            {
                return true;
            }
            program_buttons_ |= event.button;
            return false;
        }
        else
        {
            const bool mine = (program_buttons_ & event.button) == 0;
            program_buttons_ &= ~event.button;
            return mine;
        }
    case os::InputEventType::Wheel:
        if (blocking || handled || OverControl(pointer_))
        {
            taken_scroll_x_ += event.x;
            taken_scroll_y_ += event.y;
            return true;
        }
        return false;
    case os::InputEventType::RelativeMotion: return blocking;
    default: return false;  // releases after a lost focus are still matched against what the program got
    }
}

void UiLayer::Update(f64 seconds)
{
    if (!RunFrame(static_cast<f32>(seconds)))
    {
        return;
    }
    if (os::Window* window = app_->Window())
    {
        adapter_.UpdateCursor(*window, *surface_);
    }
}

void UiLayer::Filter(os::InputState* state)
{
    const bool blocking = Blocks();
    for (usize i = 1; i < os::KeyboardState::kKeyCount; ++i)
    {
        const os::Key key = static_cast<os::Key>(i);
        if (blocking || !program_keys_.IsDown(key))
        {
            state->keyboard.SetDown(key, false);
        }
    }
    state->mouse_buttons &= blocking ? 0u : program_buttons_;
    state->scroll_dx -= taken_scroll_x_;
    state->scroll_dy -= taken_scroll_y_;
    taken_scroll_x_ = 0.0;
    taken_scroll_y_ = 0.0;
    if (blocking)
    {
        state->scroll_dx = 0.0;
        state->scroll_dy = 0.0;
    }
}

void UiLayer::Draw(const renderer::FrameContext& context, void* user)
{
    UiLayer& self = *static_cast<UiLayer*>(user);
    // A target resized without a resize event (a screenshot's, a resize inside the system's own loop) is followed here.
    const f32 scale = self.surface_->Scale();
    const f32 width = static_cast<f32>(context.width) / scale;
    const f32 height = static_cast<f32>(context.height) / scale;
    if (Abs(width - self.surface_->Width()) * scale >= 1.0f || Abs(height - self.surface_->Height()) * scale >= 1.0f)
    {
        self.surface_->Resize(width, height, scale);
    }
    // What the ticks changed since `Update`. A listener that stops the layer here waits for the next frame's `Update`:
    // the renderer is in the middle of building its graph.
    ++self.inside_;
    self.surface_->Frame(0.0f, &self.list_, &self.atlas_);
    --self.inside_;
    self.renderer_.AddToGraph(context.graph, &self.list_, context.target, context.format, context.width,
                              context.height);
}

}  // namespace vse::app
