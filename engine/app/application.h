#pragma once

//! The base class of a program: it owns the loop, the window, the input, the settings, the job scheduler and the crash
//! handler's set-up.

#include "app/input.h"
#include "app/program_settings.h"
#include "containers/span.h"
#include "containers/unique_ptr.h"
#include "containers/vector.h"
#include "jobs/scheduler.h"
#include "log/output.h"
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
    u32 tick_rate = 60;            ///< The default of `app.tick_rate`.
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
/// `OnFrame`, and `OnRender` when there is a window. The sequence is not a program's to change.
///
/// The settings are `app.tick_rate` (`--tick-rate`), `app.max_ticks_per_frame` and `app.frame_cap`. Options: `--frames
/// N` stops after `N` frames and `--headless` opens no window. A headless program given `--frames N` runs on a clock of
/// its own, a tick a frame and as fast as it can, and stops after `N` ticks (its first frame has no time behind it and
/// runs none). Without `--frames` it keeps real time, sleeping out each tick.
/// While paused, such a run counts frames instead.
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
    /// Whether the program runs without a window.
    ///
    /// - Fails: never.
    bool Headless() const { return headless_; }
    /// The job scheduler, made at the first call, which must be on the application's thread and outside any job.
    ///
    /// - Ownership: owned by the application.
    /// - Fails: never.
    jobs::Scheduler& Jobs();

protected:
    /// Reads the program's own options.
    ///
    /// - Param line: the arguments the settings did not take.
    /// - Returns: false to stop with `kExitUsage`, having said why.
    /// - Fails: returns false, as described.
    virtual bool OnCommandLine(const os::CommandLine<HeapAllocator>& line);
    /// Makes what the program runs, with the window open.
    ///
    /// - Returns: false to stop with `kExitFailure`, having said why; `OnShutdown` is then not called.
    /// - Fails: returns false, as described.
    virtual bool OnStart() { return true; }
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
    /// - Param alpha: how far through the last tick to draw, 0 to 1.
    /// - Fails: never.
    virtual void OnRender(f32 alpha) { static_cast<void>(alpha); }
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
    bool OpenWindow();

    ApplicationDesc desc_;
    ProgramSettings settings_;
    os::InputState input_;
    os::InputState window_input_;  // what the window writes
    InputEdges frame_edges_;
    InputEdges tick_edges_;
    Vector<os::InputEvent> events_;
    os::PlatformWindowHost window_host_;
    os::Window* window_ = nullptr;
    UniquePtr<jobs::Scheduler> jobs_;
    VirtualTime virtual_time_;
    f64 frame_seconds_ = 0.0;
    u64 frames_wanted_ = 0;  // 0: until something quits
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
    for (usize i = 0; i < events_.Size(); ++i)
    {
        frame_edges_.Add(events_[i]);
        tick_edges_.Add(events_[i]);
        OnEvent(events_[i]);
    }
    OnInput(Input{input_, frame_edges_});
    if (close && !Quitting())
    {
        Quit(0);
    }
}

inline void Application::Tick(const loop::TickInfo& tick)
{
    if (counts_ticks_ && tick.index >= frames_wanted_)
    {
        return;  // the frame that reaches the count may have more due
    }
    OnTick(tick, Input{input_, tick_edges_});
    tick_edges_.Clear();
}

inline void Application::Render(f32 alpha)
{
    OnFrame(frame_seconds_);
    if (window_ != nullptr && !Quitting())
    {
        OnRender(alpha);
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

}  // namespace vse::app
