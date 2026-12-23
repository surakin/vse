// The user interface over an application: a button clicked by scripted input, what reaches the program and what does
// not, and the interface drawn into a screenshot and drawn again after a device reset.
#include <catch2/catch_test_macros.hpp>

#include "app_ui/ui_layer.h"
#include "build_paths.h"
#include "containers/unique_ptr.h"
#include "io/file.h"
#include "io/path.h"
#include "os/os.h"
#include "renderer/render_scene.h"
#include "rhi/rhi.h"
#include "temp_dir.h"
#include "ui/widgets/buttons.h"

using namespace vse;

namespace
{

struct UiStep
{
    Vector<os::InputEvent> events;
};

// One list of events a frame.
struct UiScript : app::InputSource
{
    Vector<UiStep> steps;
    usize next = 0;

    bool Poll(os::InputState* state, Vector<os::InputEvent>* events) override
    {
        if (next >= steps.Size())
        {
            return false;
        }
        for (const os::InputEvent& e : steps[next].events)
        {
            if (e.type == os::InputEventType::KeyDown || e.type == os::InputEventType::KeyUp)
            {
                state->keyboard.SetDown(e.key, e.type == os::InputEventType::KeyDown);
            }
            if (e.type == os::InputEventType::Wheel)
            {
                state->scroll_dy = e.y;
            }
            if (e.type == os::InputEventType::PointerButton)
            {
                state->mouse_buttons = e.down ? state->mouse_buttons | e.button : state->mouse_buttons & ~e.button;
            }
            events->Push(e);
        }
        ++next;
        return true;
    }
    void Add(os::InputEvent event)
    {
        steps.Push(UiStep());
        steps[steps.Size() - 1].events.Push(event);
    }
};

os::InputEvent UiKey(os::Key key, bool down)
{
    os::InputEvent e;
    e.type = down ? os::InputEventType::KeyDown : os::InputEventType::KeyUp;
    e.key = key;
    return e;
}

os::InputEvent UiClick(f64 x, f64 y, bool down, u32 button = os::kMouseLeft)
{
    os::InputEvent e;
    e.type = os::InputEventType::PointerButton;
    e.button = button;
    e.down = down;
    e.x = x;
    e.y = y;
    return e;
}

struct MenuProgram : app::Application
{
    using app::Application::Application;
    app::UiLayer ui;
    ui::Button* button = nullptr;
    u32 clicks = 0;
    u32 presses = 0;      // mouse presses the program saw
    u32 releases = 0;     // and releases
    u32 key_presses = 0;  // of W
    u32 key_releases = 0;
    u32 held_frames = 0;  // frames in which W read as held
    u32 modal_at = 0;     // the frame at whose end a modal opens
    u32 reset_at = 0;
    u32 resets = 0;
    u32 frame = 0;
    u32 other_presses = 0;  // of the right button
    u32 spaces = 0;
    f64 scrolled = 0.0;  // as `state.scroll_dy` reads
    bool stop_on_click = false;
    bool composes = false;  // sets hooks of its own on the frame, after the interface is started
    u32 start_at = 1;       // the frame the interface is started in; 1 is `OnStart`
    u32 resize_at = 0;
    f32 surface_width = 0.0f;
    bool look = false;
    u64 ui_draws = 0;
    rhi::ResourceCounts counts;  // of the device, with the interface still up
    UniquePtr<renderer::RenderScene> scene;

    bool StartUi()
    {
        app::UiLayerDesc desc;
        desc.font_file = StringView(build_paths::LIBERATION_SANS_FONT_FILE);
        desc.scale = 1.0f;
        if (!ui.Start(*this, desc))
        {
            return false;
        }
        auto made = MakeUnique<ui::Button>(StringView("play"), StringView("Play"));
        button = static_cast<ui::Button*>(ui.Root().AddChild(UniquePtr<ui::Widget>(made.Release())));
        button->OnClick().Connect(&MenuProgram::Clicked, this);
        return true;
    }
    bool OnStart() override
    {
        if (start_at == 1 && !StartUi())
        {
            return false;
        }
        if (composes)
        {
            renderer::SceneFrameCompose compose;
            compose.after_scene = [](const renderer::FrameContext&, void*) {};
            Gpu().Scene()->SetCompose(compose);
        }
        SetMouseLook(look);
        renderer::RenderSceneDesc sd;
        sd.max_objects = 1;
        sd.max_lights = 1;
        scene = MakeUnique<renderer::RenderScene>(sd);
        return true;
    }
    static void Clicked(void* user, ui::Button*)
    {
        MenuProgram& self = *static_cast<MenuProgram*>(user);
        ++self.clicks;
        if (self.stop_on_click)
        {
            self.ui.Stop();
        }
    }
    void OnInput(const app::Input& input) override
    {
        presses += input.edges.MousePressed(os::kMouseLeft) ? 1 : 0;
        releases += input.edges.MouseReleased(os::kMouseLeft) ? 1 : 0;
        key_presses += input.edges.Pressed(os::Key::W) ? 1 : 0;
        key_releases += input.edges.Released(os::Key::W) ? 1 : 0;
        held_frames += input.state.keyboard.IsDown(os::Key::W) ? 1 : 0;
        other_presses += input.edges.MousePressed(os::kMouseRight) ? 1 : 0;
        spaces += input.edges.Pressed(os::Key::Space) ? 1 : 0;
        scrolled += input.state.scroll_dy;
    }
    void OnFrame(f64) override
    {
        ++frame;
        if (start_at != 1 && frame == start_at)
        {
            StartUi();
        }
        if (resize_at != 0 && frame == resize_at)
        {
            Gpu().ResizeTarget(256, 192);
        }
        if (modal_at != 0 && frame == modal_at)
        {
            ui.Surface().ShowModal(MakeUnique<ui::Widget>(StringView("menu")));
        }
    }
    void OnTick(const loop::TickInfo& tick, const app::Input&) override
    {
        if (reset_at != 0 && tick.index + 1 == reset_at)
        {
            Gpu().Scene()->GetRenderer()->ForceDeviceReset();
        }
    }
    void OnDeviceReset(rhi::Device*) override { ++resets; }
    void OnRender(f32) override
    {
        renderer::Camera camera;
        camera.aspect = Gpu().AspectRatio();
        Draw(*scene, camera);
        ui_draws = ui.Stats().draws;
        if (resize_at != 0)
        {
            surface_width = ui.Surface().Width();
        }
    }
    void OnShutdown() override
    {
        if (Gpu().Device() != nullptr)
        {
            counts = Gpu().Device()->Resources();
        }
        ui.Stop();
    }
};

app::ApplicationDesc UiDesc(UiScript* script)
{
    app::ApplicationDesc desc;
    desc.name = "app_ui_test";
    desc.drawing = app::DrawingLevel::Scene;
    desc.screenshot_width = 128;
    desc.screenshot_height = 96;
    desc.input_source = script;
    return desc;
}

i32 RunUi(app::Application& application, const char* first, const char* second = nullptr)
{
    Vector<char*> argv;
    argv.Push(const_cast<char*>("app_ui_test"));
    argv.Push(const_cast<char*>(first));
    if (second != nullptr)
    {
        argv.Push(const_cast<char*>(second));
    }
    return application.Main(static_cast<int>(argv.Size()), argv.Data());
}

void RequireUiDevice()
{
    rhi::DeviceCreateInfo info;
    info.pipeline_cache = false;
    if (rhi::CreateDevice(info) != nullptr)
    {
        return;
    }
    const char* required = os::GetEnvironment("ENGINE_RHI_REQUIRE_GPU");
    if (required != nullptr && StringView(required) == StringView("1"))
    {
        FAIL("ENGINE_RHI_REQUIRE_GPU=1 but no graphics device could be created");
    }
    SKIP("no graphics device on this machine");
}

}  // namespace

TEST_CASE("UiLayer: a click on a button stays in the interface, one beside it reaches the program", "[app][ui]")
{
    // The button sits at the top left corner, at its preferred size.
    UiScript script;
    script.Add(UiClick(8, 8, true));
    script.Add(UiClick(8, 8, false));
    script.Add(UiClick(120, 90, true));
    script.Add(UiClick(120, 90, false));
    script.Add(UiKey(os::Key::W, true));
    script.Add(UiKey(os::Key::W, false));
    MenuProgram program(UiDesc(&script));
    REQUIRE(RunUi(program, "--headless") == 0);
    CHECK(program.clicks == 1);
    CHECK(program.presses == 1);
    CHECK(program.releases == 1);
    CHECK(program.key_presses == 1);
    CHECK(program.key_releases == 1);
    CHECK(program.held_frames == 1);
}

TEST_CASE("UiLayer: while a modal is open nothing new reaches the program and nothing reads as held", "[app][ui]")
{
    UiScript script;
    script.Add(UiKey(os::Key::W, true));   // frame 1: the program's; the modal opens at its end
    script.Add(UiClick(120, 90, true));    // frame 2: kept
    script.Add(UiClick(120, 90, false));   // frame 3: kept, the program never saw the press
    script.Add(UiKey(os::Key::W, false));  // frame 4: the program's, it saw the press
    script.Add(UiKey(os::Key::W, true));   // frame 5: kept
    MenuProgram program(UiDesc(&script));
    program.modal_at = 1;
    REQUIRE(RunUi(program, "--headless") == 0);
    CHECK(program.presses == 0);
    CHECK(program.releases == 0);
    CHECK(program.key_presses == 1);
    CHECK(program.key_releases == 1);
    CHECK(program.held_frames == 1);
}

TEST_CASE("UiLayer: the interface is in the screenshot, and the same after a device reset", "[app][ui][gpu]")
{
    RequireUiDevice();
    io_test::TempDir dir;
    Vector<byte> pictures[2];
    rhi::ResourceCounts counts[2];
    for (u32 run = 0; run < 2; ++run)
    {
        const io::Path file = dir.Path().Join(run == 0 ? "a.ppm" : "b.ppm");
        String<HeapAllocator> arg(HeapAllocator::Default(), StringView("--screenshot="));
        arg.Append(file.View());
        UiScript script;
        for (u32 i = 0; i < 8; ++i)
        {
            script.steps.Push(UiStep());
        }
        MenuProgram program(UiDesc(&script));
        program.reset_at = run == 0 ? 0u : 4u;
        REQUIRE(RunUi(program, arg.CStr(), "--frames=8") == 0);
        CHECK(program.resets == run);
        CHECK(program.ui_draws > 0);
        REQUIRE(io::ReadFile(file, &pictures[run]).Ok());
        counts[run] = program.counts;
    }
    CHECK(counts[0].textures > 0);
    CHECK(counts[1].buffers == counts[0].buffers);
    CHECK(counts[1].textures == counts[0].textures);
    CHECK(counts[1].pipelines == counts[0].pipelines);
    CHECK(counts[1].samplers == counts[0].samplers);
    const usize header = sizeof("P6\n128 96\n255\n") - 1;
    REQUIRE(pictures[0].Size() == header + 128 * 96 * 3);
    // The button's face differs from the empty scene in the opposite corner.
    const auto at = [&](u32 x, u32 y) { return header + (static_cast<usize>(y) * 128 + x) * 3; };
    CHECK(pictures[0][at(6, 6)] != pictures[0][at(122, 90)]);
    REQUIRE(pictures[1].Size() == pictures[0].Size());
    usize differing = 0;
    for (usize i = 0; i < pictures[0].Size(); ++i)
    {
        differing += pictures[0][i] != pictures[1][i] ? 1 : 0;
    }
    CHECK(differing == 0);
}

TEST_CASE("UiLayer: a program's own composition hooks do not take the interface off", "[app][ui][gpu]")
{
    RequireUiDevice();
    io_test::TempDir dir;
    String<HeapAllocator> arg(HeapAllocator::Default(), StringView("--screenshot="));
    arg.Append(dir.Path().Join("c.ppm").View());
    UiScript script;
    for (u32 i = 0; i < 4; ++i)
    {
        script.steps.Push(UiStep());
    }
    MenuProgram program(UiDesc(&script));
    program.composes = true;
    REQUIRE(RunUi(program, arg.CStr(), "--frames=4") == 0);
    CHECK(program.ui_draws > 0);
}

TEST_CASE("UiLayer: a button held by the program does not give the others to the interface", "[app][ui]")
{
    UiScript script;
    script.Add(UiClick(120, 90, true));
    script.Add(UiClick(120, 90, true, os::kMouseRight));
    MenuProgram program(UiDesc(&script));
    REQUIRE(RunUi(program, "--headless") == 0);
    CHECK(program.presses == 1);
    CHECK(program.other_presses == 1);
}

TEST_CASE("UiLayer: a key a focused button uses, and its repeats, do not reach the program", "[app][ui]")
{
    UiScript script;
    script.Add(UiClick(8, 8, true));  // gives the button the focus
    script.Add(UiClick(8, 8, false));
    script.Add(UiKey(os::Key::Space, true));
    script.Add(UiKey(os::Key::Space, false));
    os::InputEvent repeat = UiKey(os::Key::W, true);
    repeat.repeat = true;
    script.Add(repeat);  // of a key whose press the program never got
    MenuProgram program(UiDesc(&script));
    REQUIRE(RunUi(program, "--headless") == 0);
    CHECK(program.clicks == 2);
    CHECK(program.spaces == 0);
    CHECK(program.held_frames == 0);
}

TEST_CASE("UiLayer: a wheel turn over a control does not scroll the program", "[app][ui]")
{
    UiScript script;
    os::InputEvent move;
    move.type = os::InputEventType::PointerMove;
    move.x = 8;
    move.y = 8;
    script.Add(move);
    os::InputEvent wheel;
    wheel.type = os::InputEventType::Wheel;
    wheel.y = 1.0;
    script.Add(wheel);
    MenuProgram program(UiDesc(&script));
    REQUIRE(RunUi(program, "--headless") == 0);
    CHECK(program.scrolled == 0.0);
}

TEST_CASE("UiLayer: a listener may stop the interface", "[app][ui]")
{
    UiScript script;
    script.Add(UiClick(8, 8, true));
    script.Add(UiClick(8, 8, false));
    script.Add(UiClick(8, 8, true));  // no interface any more: the program's
    MenuProgram program(UiDesc(&script));
    program.stop_on_click = true;
    REQUIRE(RunUi(program, "--headless") == 0);
    CHECK(program.clicks == 1);
    CHECK(program.presses == 1);
}

namespace
{

// Stops the interface from inside the delivery of a drag, which the window adapter calls at once.
struct StopOnDrag final : ui::Widget
{
    app::UiLayer* layer = nullptr;
    u32* entered = nullptr;

    StopOnDrag() : ui::Widget(StringView("drop")) {}
    ui::DragAction CanAccept(const ui::DragPayload&, ui::Point) override { return ui::DragAction::Copy; }
    void OnDragEnter(const ui::DragPayload&, ui::Point) override
    {
        ++*entered;
        layer->Stop();
    }
};

struct DropProgram : app::Application
{
    using app::Application::Application;
    app::UiLayer ui;
    u32 entered = 0;

    bool OnStart() override
    {
        app::UiLayerDesc desc;
        desc.font_file = StringView(build_paths::LIBERATION_SANS_FONT_FILE);
        if (!ui.Start(*this, desc))
        {
            return false;
        }
        auto drop = MakeUnique<StopOnDrag>();
        drop->layer = &ui;
        drop->entered = &entered;
        ui::LayoutProps fill;
        fill.fill_parent = true;
        drop->SetProps(fill);
        ui.Surface().Root()->AddChild(UniquePtr<ui::Widget>(drop.Release()));
        return true;
    }
};

}  // namespace

TEST_CASE("UiLayer: a listener reached while the window's event is posted may stop the interface", "[app][ui][window]")
{
    UiScript script;
    os::InputEvent drag;
    drag.type = os::InputEventType::DragEnter;
    drag.drag_formats = os::kDropText;
    drag.drag_actions = static_cast<u8>(os::DragAction::Copy);
    drag.x = 20;
    drag.y = 20;
    script.Add(drag);
    script.steps.Push(UiStep());
    app::ApplicationDesc desc = UiDesc(&script);
    desc.drawing = app::DrawingLevel::None;
    desc.headless_option = true;
    DropProgram program(desc);
    REQUIRE(RunUi(program, "--frames=3") == 0);
    CHECK(program.entered == 1);
}

TEST_CASE("UiLayer: started while a key is held, the program keeps it", "[app][ui]")
{
    UiScript script;
    script.Add(UiKey(os::Key::W, true));
    script.steps.Push(UiStep());
    script.Add(UiKey(os::Key::W, false));
    MenuProgram program(UiDesc(&script));
    program.start_at = 2;
    REQUIRE(RunUi(program, "--headless") == 0);
    CHECK(program.held_frames == 2);
    CHECK(program.key_releases == 1);
}

TEST_CASE("UiLayer: the widgets follow a resized screenshot", "[app][ui][gpu]")
{
    RequireUiDevice();
    io_test::TempDir dir;
    String<HeapAllocator> arg(HeapAllocator::Default(), StringView("--screenshot="));
    arg.Append(dir.Path().Join("a.ppm").View());
    UiScript script;
    for (u32 i = 0; i < 5; ++i)
    {
        script.steps.Push(UiStep());
    }
    MenuProgram program(UiDesc(&script));
    program.resize_at = 2;
    REQUIRE(RunUi(program, arg.CStr(), "--frames=5") == 0);
    CHECK(program.surface_width == 256.0f);
}

TEST_CASE("UiLayer: under mouse look a click is the program's, even over a button", "[app][ui]")
{
    UiScript script;
    script.Add(UiClick(8, 8, true));
    script.Add(UiClick(8, 8, false));
    MenuProgram program(UiDesc(&script));
    program.look = true;
    REQUIRE(RunUi(program, "--headless") == 0);
    CHECK(program.clicks == 0);
    CHECK(program.presses == 1);
}
