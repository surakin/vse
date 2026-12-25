#pragma once

//! The base class of a program: it owns the loop, the window, the input, the settings, the job scheduler and the crash
//! handler's set-up.

#include "app/graphics.h"
#include "app/input.h"
#include "app/input_actions.h"
#include "app/layer.h"
#include "app/program_settings.h"
#include "containers/span.h"
#include "containers/unique_ptr.h"
#include "containers/vector.h"
#include "jobs/scheduler.h"
#include "log/output.h"
#include "os/os.h"
#include "loop/main_loop.h"
#include "os/command_line.h"
#include "platform/window.h"
#include "platform/window_host.h"
#include "settings/settings.h"
#include "string_view.h"
#include "types.h"

namespace vse::app
{

/// Where a program's input comes from, when it is not the window it opens: a test's script, or a replay.
///
/// - Thread-safety: thread-compatible; called on the application's thread.
class InputSource
{
public:
    /// Destroys the object.
    ///
    /// - Fails: never.
    virtual ~InputSource() = default;
    /// Gives one frame's input, once a frame.
    ///
    /// - Param state: what is down now, to update.
    /// - Param events: to fill with the frame's events, in order; it arrives empty.
    /// - Returns: false when the source wants the program closed.
    /// - Fails: never.
    /// - Ownership: the source keeps nothing of `state` or `events`.
    virtual bool Poll(os::InputState* state, Vector<os::InputEvent>* events) = 0;
};

/// What a program is, given to [[app::Application]] when it is made.
///
/// - Thread-safety: thread-compatible plain data.
/// - Ownership: the strings, the options and what is pointed to must outlive the application.
struct ApplicationDesc
{
    const char* name = "program";  ///< Names messages, the window and the user's settings file.
    const char* usage = "";        ///< The program's own `--help` text, shown before the settings'.
    u32 width = 1280;              ///< The window's width.
    u32 height = 720;              ///< The window's height.
    bool window = true;            ///< Whether there is a window; `--headless` removes it.
    /// Whether `--headless` is an option. A program that can only draw says false: it then runs without a window for
    /// a `--screenshot` alone.
    bool headless_option = true;
    u32 tick_rate = 60;            ///< The default of `app.tick_rate`.
    bool fixed_tick_rate = false;  ///< The simulation is built for `tick_rate`: another `app.tick_rate` is refused.
    u32 max_ticks_per_frame = 4;   ///< The default of `app.max_ticks_per_frame`. A program whose tick can cost more
                                   ///< than its length says 1: catching up would only make each frame slower.
    DrawingLevel drawing = DrawingLevel::None;  ///< What of the drawing side is made. `Device` and `Scene` add
                                                ///< `--screenshot FILE`.
    u32 screenshot_width = 960;                 ///< The size of a screenshot.
    u32 screenshot_height = 540;                ///< Its height.
    /// The format of the screenshot texture, four bytes a pixel.
    rhi::Format screenshot_format = rhi::Format::RGBA8_SRGB;
    u32 screenshot_frames = 240;  ///< The ticks before it is taken, without `--frames`.
    /// The program's own options, beside `--frames`, `--headless`, `--help` and the settings'.
    Span<const os::CommandLineOption> options;
    /// Registers the program's own settings; may be null.
    void (*register_settings)(settings::Registry* registry, void* user) = nullptr;
    void* register_user = nullptr;        ///< Passed to `register_settings`.
    loop::TimeSource* time = nullptr;     ///< A test's clock; null is the system's.
    InputSource* input_source = nullptr;  ///< A test's input; null is the window's.
};

/// A program: derive from it, override the hooks and call `Main`.
///
/// A run is: the command line and the settings, `OnCommandLine`, the window, `OnStart`, then frames until something
/// quits, then `OnShutdown`. A frame is: the window's events (`OnEvent` each), `OnInput`, `OnTick` for each tick due,
/// `OnFrame`, and `OnRender` when there is a window that is not minimised, or a screenshot is being made. While the
/// system holds the thread (a window being resized or moved) `OnRender` is also called on its own, so it only draws.
/// The sequence is not a program's to change.
///
/// The settings are `app.tick_rate` (`--tick-rate`), `app.max_ticks_per_frame` and `app.frame_cap` (0 is no cap, but a
/// program with a window and no device, which no present paces, then runs at the tick rate). Options: `--frames N`
/// stops after `N` frames and `--headless` opens no window (`ApplicationDesc::headless_option`). `--help` leaves out
/// the line of either when the program's `usage` has its own. A headless program given `--frames N` runs on a clock of
/// its own, a tick a frame and as fast as it can, and stops after `N` ticks (its first frame has no time behind it and
/// runs none). Without `--frames` it keeps real time, sleeping out each tick. While paused, such a run counts frames
/// instead.
///
/// A frame in which something calls `Quit` has no further ticks, no `OnFrame` and no `OnRender`.
///
/// - Thread-safety: thread-compatible; used on the thread that made it.
/// - Ownership: owns the window, the settings and the job scheduler.
class Application : public loop::MainLoop
{
public:
    /// The exit code of a failed start.
    static constexpr i32 kExitFailure = 1;
    /// The exit code of a bad command line.
    static constexpr i32 kExitUsage = 2;
    /// The exit code after the GPU was lost and could not be had back.
    static constexpr i32 kExitDeviceLost = 3;

    /// Makes the program; nothing is opened until `Main`.
    ///
    /// - Param desc: what it is; copied.
    /// - Fails: never.
    explicit Application(const ApplicationDesc& desc);
    // Every virtual function of this class is inline: a test is built with RTTI and the engine is not, so a class with
    // a virtual function in the library could not be derived from there.
    /// Destroys the program, after `Main`.
    ///
    /// - Fails: never.
    ~Application() override = default;

    /// Runs the program from its command line to its end. Call once.
    ///
    /// - Param argc: the argument count, at least 1.
    /// - Param argv: the arguments.
    /// - Returns: the exit code: what `Quit` was given, `kExitFailure` when the window or `OnStart` failed,
    ///   `kExitUsage` for a bad command line, 0 after `--help`.
    /// - Fails: returns those codes, after printing why.
    /// - Ownership: borrows `argv` for the call.
    i32 Main(int argc, char** argv);

    /// What the program was made with.
    ///
    /// - Ownership: owned by the application.
    /// - Fails: never.
    const ApplicationDesc& Description() const { return desc_; }
    /// The settings, from `OnCommandLine` on.
    ///
    /// - Ownership: owned by the application.
    /// - Fails: never.
    ProgramSettings& Settings() { return settings_; }
    /// The window, or null when there is none.
    ///
    /// - Ownership: owned by the application.
    /// - Fails: never.
    os::Window* Window() { return window_; }
    /// The device and the renderer, made before `OnStart` when there is a window or a screenshot to take.
    ///
    /// - Ownership: owned by the application, and destroyed with it, after a derived class's members.
    /// - Fails: never; `Device()` is null in a headless run.
    Graphics& Gpu() { return graphics_; }
    /// The keys and buttons held, as of this frame: for `OnFrame`; `OnInput` and `OnTick` are given it.
    ///
    /// - Ownership: owned by the application.
    /// - Fails: never.
    const os::InputState& InputNow() const { return seen_input_; }
    /// Lays something over the program: it sees each event first, and what it takes reaches neither `OnEvent` nor the
    /// input the program is given.
    ///
    /// - Param layer: the layer, or null for none.
    /// - Ownership: borrowed until it is replaced; it must outlive its use.
    /// - Fails: never.
    void SetLayer(Layer* layer) { layer_ = layer; }

    /// The program's input actions, declared in `OnActions`; their bindings follow the settings.
    ///
    /// - Fails: never.
    InputActions& Actions() { return actions_; }

    /// Asks for mouse look, or gives it up: the pointer is hidden and held, and motion is reported
    /// ([[app::InputEdges::MotionX]]). It is let go while the window has no focus or the layer blocks, and taken again
    /// afterwards.
    ///
    /// - Param wanted: whether the program wants it.
    /// - Fails: never; a window that cannot hold the pointer reports no motion.
    void SetMouseLook(bool wanted);
    /// Whether mouse look is on now: wanted, the window focused and nothing blocking.
    ///
    /// - Fails: never.
    bool MouseLook() const { return look_on_; }
    /// Whether this run draws one picture to a file and ends.
    ///
    /// - Fails: never.
    bool Screenshot() const { return screenshot_.Length() != 0; }
    /// The file of `--screenshot`, empty without it.
    ///
    /// - Ownership: owned by the application.
    /// - Fails: never.
    const char* ScreenshotPath() const { return screenshot_.CStr(); }
    /// Draws a scene to the window or the screenshot. A lost or failed frame ends the run with its exit code.
    ///
    /// - Param scene: the objects and lights.
    /// - Param camera: the view.
    /// - Returns: the renderer's status.
    /// - Fails: returns the status; see `Graphics::Draw`.
    renderer::FrameStatus Draw(const renderer::RenderScene& scene, const renderer::Camera& camera);
    /// Draws like `Draw`, with a time of the program's own for what animates in the shaders.
    ///
    /// - Param scene: the objects and lights.
    /// - Param camera: the view.
    /// - Param seconds: the frame's time.
    /// - Param delta: the seconds since the last frame.
    /// - Returns: the renderer's status.
    /// - Fails: as `Draw`.
    renderer::FrameStatus DrawAt(const renderer::RenderScene& scene, const renderer::Camera& camera, f32 seconds,
                                 f32 delta);
    /// Whether the program runs without a window.
    ///
    /// - Fails: never.
    bool Headless() const { return headless_; }
    /// The job scheduler, made at the first call, which must be on the application's thread and outside any job.
    ///
    /// A program has one job system: hand this one to whatever needs a scheduler. A second scheduler made on the
    /// application's thread takes the thread over, and the renderer then aborts.
    ///
    /// - Ownership: owned by the application.
    /// - Fails: never.
    jobs::Scheduler& Jobs();

protected:
    /// Reads the program's own options.
    ///
    /// The line and every view it gives are gone when this returns: copy what is kept.
    ///
    /// - Param line: the arguments the settings did not take.
    /// - Returns: false to stop with `kExitUsage`, having said why.
    /// - Fails: returns false, as described.
    virtual bool OnCommandLine(const os::CommandLine<HeapAllocator>& line);
    /// For what ends a program before any window or device, called once the settings are read: an option that answers
    /// a question (a list of the GPUs), or a file the program cannot do without. `--help` and `--list-settings` end
    /// before it.
    ///
    /// - Param exit_code: what to end with.
    /// - Returns: true to end the program here.
    /// - Fails: never.
    virtual bool OnCommandOnly(i32* exit_code)
    {
        static_cast<void>(exit_code);
        return false;
    }
    /// Completes the description of the device before it is made: faults to inject. The renderer makes later devices
    /// from the same description.
    ///
    /// - Param info: the description, with the settings and the window filled in.
    /// - Fails: never.
    virtual void OnDeviceSetup(rhi::DeviceCreateInfo& info) { static_cast<void>(info); }
    /// The renderer is about to change something (level `Scene`), naming the stage; the window keeps its last picture.
    ///
    /// - Param stage: what is changing.
    /// - Fails: never.
    virtual void OnResetBegin(const char* stage) { static_cast<void>(stage); }
    /// The change ended, after `OnDeviceReset` if the device was made again.
    ///
    /// - Param ok: false when it did not work and the previous settings are back.
    /// - Fails: never.
    virtual void OnResetEnd(bool ok) { static_cast<void>(ok); }
    /// Makes what the program runs, with the window open.
    ///
    /// - Returns: false to stop with `kExitFailure`, having said why; `OnShutdown` is then not called.
    /// - Fails: returns false, as described.
    virtual bool OnStart() { return true; }

    /// Declares the input actions, before the settings are loaded.
    ///
    /// - Param actions: the table to add to.
    /// - Fails: never.
    virtual void OnActions(InputActions& actions) { static_cast<void>(actions); }
    /// Completes the renderer's set-up before it is made (level `Scene`): the font, the object counts.
    ///
    /// - Param setup: the set-up, with the device and window filled in.
    /// - Fails: never.
    virtual void OnSceneSetup(renderer::SceneFrameSetup& setup) { static_cast<void>(setup); }
    /// The device was made again, by the renderer (level `Scene`) or by `Graphics::Recover` (level `Device`): rebuild
    /// what the program holds that does not register with `Gpu().Resources()`, such as a scene's handles. A settings
    /// change that keeps the device does not call this.
    ///
    /// - Param device: the new device, or null when there is none; keep nothing of the old one.
    /// - Ownership: borrowed.
    /// - Fails: never.
    virtual void OnDeviceReset(rhi::Device* device) { static_cast<void>(device); }
    /// One event of the window or the input source.
    ///
    /// - Param event: the event.
    /// - Fails: never.
    virtual void OnEvent(const os::InputEvent& event) { static_cast<void>(event); }
    /// The input of a frame, before its ticks: what a program reads once a frame, such as a pause key.
    ///
    /// - Param input: the edges are this frame's.
    /// - Fails: never.
    virtual void OnInput(const Input& input) { static_cast<void>(input); }
    /// One tick of the simulation.
    ///
    /// - Param tick: its index and length.
    /// - Param input: each press and release reaches exactly one tick, the first to run after it; what happens while
    ///   the loop is paused reaches no tick but a single step of that frame.
    /// - Fails: never.
    virtual void OnTick(const loop::TickInfo& tick, const Input& input)
    {
        static_cast<void>(tick);
        static_cast<void>(input);
    }
    /// Work done once a frame, after its ticks, with a window or without.
    ///
    /// - Param seconds: the real time since the last frame began.
    /// - Fails: never.
    virtual void OnFrame(f64 seconds) { static_cast<void>(seconds); }
    /// Draws.
    ///
    /// - Param alpha: how far through the last tick to draw, 0 to 1; always 1 for a screenshot.
    /// - Fails: never.
    virtual void OnRender(f32 alpha) { static_cast<void>(alpha); }
    /// The job scheduler's configuration, asked once when `Jobs` is first used. A program with a `--threads` option
    /// answers from it.
    ///
    /// - Fails: never.
    virtual jobs::Scheduler::Config OnSchedulerConfig() { return jobs::Scheduler::Config(); }
    /// The picture of a `--screenshot` run, after it was written: a program compares or measures it.
    ///
    /// - Param rgba: four bytes a pixel, rows from the top.
    /// - Param width: in pixels.
    /// - Param height: in pixels.
    /// - Returns: false to end the run as a failure.
    /// - Ownership: borrowed for the call.
    /// - Fails: returns false, as described.
    virtual bool OnScreenshot(Span<const byte> rgba, u32 width, u32 height)
    {
        static_cast<void>(rgba);
        static_cast<void>(width);
        static_cast<void>(height);
        return true;
    }
    /// Sets the count of `--frames`, for a program with an option of its own for it; call from `OnCommandLine`.
    ///
    /// - Param frames: 0 for no count.
    /// - Fails: never.
    void SetFrames(u64 frames) { frames_wanted_ = frames; }
    /// The count of `--frames`, or of the screenshot; 0 when there is none.
    ///
    /// - Fails: never.
    u64 Frames() const { return frames_wanted_; }
    /// Whether the `OnRender` running is one the system's own loop asked for (a window being resized or moved), not a
    /// frame of the program's loop: a program that counts its frames leaves it out.
    ///
    /// - Fails: never.
    bool RedrawingInModalLoop() const { return redrawing_; }
    /// Titles the window with more than the program's name, such as the file shown; call from `OnCommandLine`.
    ///
    /// - Param title: copied.
    /// - Fails: never.
    void SetWindowTitle(StringView title) { title_ = String<HeapAllocator>(HeapAllocator::Default(), title); }
    /// Makes the run end with a failure code, without stopping it: for `OnShutdown`, where `Quit` is too late.
    ///
    /// - Param code: the exit code, unless the run already failed.
    /// - Fails: never.
    void Fail(i32 code = kExitFailure) { failure_ = code; }
    /// Takes down what `OnStart` made, with the window still open.
    ///
    /// - Fails: never.
    virtual void OnShutdown() {}

private:
    class VirtualTime final : public loop::TimeSource
    {
    public:
        u64 Now() override { return now; }
        void Sleep(u64 nanos) override { now += nanos; }
        u64 now = 0;
    };

    void BeginFrame(f64 seconds) final;
    void Tick(const loop::TickInfo& tick) final;
    void Render(f32 alpha) final;
    void EndFrame() final;

    bool ParseArguments(int argc, char** argv, i32* exit_code);
    bool StartGraphics();
    bool TakeScreenshot();
    void Redraw();
    bool OpenWindow();
    void UpdateMouseLook();

    ApplicationDesc desc_;
    ProgramSettings settings_;
    os::InputState input_;
    os::InputState window_input_;  // what the window writes
    os::InputState seen_input_;    // `input_` without what the layer keeps
    Layer* layer_ = nullptr;
    InputActions actions_;
    bool look_wanted_ = false;
    bool look_on_ = false;
    bool locked_here_ = false;  // the window's lock is this class's
    bool focused_ = true;
    InputEdges frame_edges_;
    InputEdges tick_edges_;
    Vector<os::InputEvent> events_;
    os::PlatformWindowHost window_host_;
    os::Window* window_ = nullptr;
    UniquePtr<jobs::Scheduler> jobs_;
    Graphics graphics_;  // after the window and the scheduler, which it uses
    VirtualTime virtual_time_;
    String<HeapAllocator> screenshot_{HeapAllocator::Default()};
    String<HeapAllocator> title_{HeapAllocator::Default()};  // empty: the program's name
    f64 frame_seconds_ = 0.0;
    f32 alpha_ = 1.0f;
    u64 frames_wanted_ = 0;   // 0: until something quits
    bool redrawing_ = false;  // inside Redraw
    i32 failure_ = 0;
    bool headless_ = false;
    bool counts_ticks_ = false;  // headless and counted: `--frames` counts the ticks of a clock of its own
};

// The sequence of a frame, and the default reading of the command line.

inline bool Application::OnCommandLine(const os::CommandLine<HeapAllocator>& line)
{
    if (line.ArgCount() != 0)
    {
        out::PrintError("%s: unexpected argument\n", desc_.name);
        return false;
    }
    return true;
}

inline void Application::BeginFrame(f64 seconds)
{
    frame_seconds_ = seconds;
    input_.BeginFrame();
    frame_edges_.Clear();
    events_.Clear();
    bool close = false;
    if (desc_.input_source != nullptr)
    {
        close = !desc_.input_source->Poll(&input_, &events_);
    }
    if (window_ != nullptr)
    {
        // Pumped even when a source gives the input: the window must answer the display, and it can be closed. Its
        // own input is then dropped.
        window_input_.BeginFrame();
        window_->PumpEvents();
        os::InputEvent event;
        while (window_->PollEvent(&event))
        {
            if (desc_.input_source == nullptr)
            {
                events_.Push(event);
            }
        }
        if (desc_.input_source == nullptr)
        {
            input_ = window_input_;
        }
        close = close || window_->ShouldClose();
    }
    actions_.Read(settings_.Get());  // a rebinding takes effect from the next frame
    for (usize i = 0; i < events_.Size(); ++i)
    {
        if (events_[i].type == os::InputEventType::FocusGained || events_[i].type == os::InputEventType::FocusLost)
        {
            focused_ = events_[i].type == os::InputEventType::FocusGained;
        }
        if (layer_ != nullptr && layer_->Takes(events_[i]))
        {
            continue;
        }
        frame_edges_.Add(events_[i]);
        tick_edges_.Add(events_[i]);
        OnEvent(events_[i]);
    }
    if (layer_ != nullptr)
    {
        layer_->Update(seconds);
    }
    UpdateMouseLook();
    seen_input_ = input_;
    if (layer_ != nullptr)
    {
        layer_->Filter(&seen_input_);
    }
    OnInput(Input{seen_input_, frame_edges_});
    if (close && !Quitting())
    {
        Quit(0);
    }
}

inline void Application::UpdateMouseLook()
{
    look_on_ = look_wanted_ && focused_ && (layer_ == nullptr || !layer_->Blocks());
    // Only a lock asked for here is given up here: a program (or a widget) may hold the pointer by other means.
    if (window_ == nullptr)
    {
        return;
    }
    if (look_on_ && !window_->PointerLocked())
    {
        // Asked again each frame until it is granted: a window that just got the focus may refuse the first time.
        static_cast<void>(window_->SetPointerLock(true));
        locked_here_ = true;
    }
    else if (!look_on_ && locked_here_)
    {
        static_cast<void>(window_->SetPointerLock(false));
        locked_here_ = false;
    }
}

inline void Application::SetMouseLook(bool wanted)
{
    look_wanted_ = wanted;
    UpdateMouseLook();
}

inline void Application::Tick(const loop::TickInfo& tick)
{
    if (counts_ticks_ && tick.index >= frames_wanted_)
    {
        return;  // the frame that reaches the count may have more due
    }
    OnTick(tick, Input{seen_input_, tick_edges_});
    tick_edges_.Clear();
}

inline void Application::Render(f32 alpha)
{
    alpha_ = alpha;
    OnFrame(frame_seconds_);
    if (Quitting())
    {
        return;
    }
    if (window_ != nullptr && window_->IsMinimized())
    {
        os::SleepNanos(10 * 1000 * 1000);  // nothing is drawn, so nothing else paces the loop
    }
    else if (window_ != nullptr || Screenshot())
    {
        OnRender(Screenshot() ? 1.0f : alpha);  // a picture shows the state after the last tick
    }
}

inline void Application::EndFrame()
{
    if (Paused())
    {
        tick_edges_.Clear();  // what was pressed during a pause was for the pause
    }
    // Ticks are counted on a clock of the program's own; while the simulation stands still, frames are, or the run
    // would never end.
    const bool stopped = Paused() || TimeScale() == 0.0;
    const u64 done = counts_ticks_ && !stopped ? Clock().Ticks() : Frame();
    if (frames_wanted_ != 0 && done >= frames_wanted_ && !Quitting())
    {
        Quit(0);
    }
}

inline renderer::FrameStatus Application::Draw(const renderer::RenderScene& scene, const renderer::Camera& camera)
{
    // The simulation's time, so that a screenshot is the same picture each run.
    const u32 rate = Clock().Config().tick_rate;
    const f64 seconds = (static_cast<f64>(Clock().Ticks()) + alpha_ - 1.0) / static_cast<f64>(rate);
    const f64 delta = Screenshot() ? 1.0 / static_cast<f64>(rate) : frame_seconds_;
    return DrawAt(scene, camera, static_cast<f32>(seconds > 0 ? seconds : 0), static_cast<f32>(delta));
}

inline renderer::FrameStatus Application::DrawAt(const renderer::RenderScene& scene, const renderer::Camera& camera,
                                                 f32 seconds, f32 delta)
{
    const renderer::FrameStatus status = graphics_.Draw(scene, camera, seconds, delta);
    if (status == renderer::FrameStatus::DeviceLost)
    {
        const renderer::Renderer& renderer = *graphics_.Scene()->GetRenderer();
        // Broken, or lost with no recovery set up to bring it back.
        if (renderer.IsBroken() || (!renderer.IsRecovering() && renderer.GetDevice()->DeviceLost()))
        {
            out::PrintError("%s: the GPU device was lost\n", desc_.name);
            Quit(kExitDeviceLost);
        }
    }
    else if (status == renderer::FrameStatus::Failed)
    {
        out::PrintError("%s: a frame failed: %s\n", desc_.name,
                        graphics_.Scene() != nullptr ? graphics_.Scene()->LastError() : "there is no renderer");
        Quit(kExitFailure);
    }
    else if (status == renderer::FrameStatus::Skipped && window_ != nullptr)
    {
        os::SleepNanos(10 * 1000 * 1000);
    }
    return status;
}

}  // namespace vse::app
