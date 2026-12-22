#pragma once

//! The main loop: a fixed clock for the simulation and the order of a frame. It knows no window, renderer or system.

#include "types.h"

namespace vse::loop
{

/// The most ticks a second a clock takes.
inline constexpr u32 kMaxTickRate = 1000;
/// The largest time scale.
inline constexpr f64 kMaxTimeScale = 100.0;

/// How a fixed clock runs.
///
/// - Thread-safety: thread-compatible plain data.
struct ClockConfig
{
    u32 tick_rate = 60;           ///< Ticks a second, 1 to `kMaxTickRate`.
    u32 max_ticks_per_frame = 4;  ///< The most ticks one frame runs, at least 1; time beyond them is dropped.
};

/// One simulation tick.
///
/// - Thread-safety: thread-compatible plain data.
struct TickInfo
{
    u64 index = 0;  ///< The ticks before this one.
    f32 dt = 0.0f;  ///< Its length in seconds, the same for every tick of a clock.
    u64 nanos = 0;  ///< Its length in nanoseconds: whole numbers that add up to exactly a second every `tick_rate`
                    ///< ticks.
};

/// Turns frame lengths into ticks of a fixed length. It reads no time itself and no rounding builds up in it.
///
/// - Thread-safety: thread-compatible.
/// - Ownership: owns nothing.
class FixedClock
{
public:
    /// Makes a clock at tick 0 with no time held.
    ///
    /// - Param config: the rate and the cap.
    /// - Aborts: a rate of 0 or above `kMaxTickRate`, or a cap of 0.
    explicit FixedClock(const ClockConfig& config);

    /// Adds a frame's time and returns how many ticks are now due. Ticks past the cap are dropped and counted.
    ///
    /// - Param frame_nanos: the time; more than an hour counts as an hour.
    /// - Param speed: what the cap is multiplied by, at least 1: how much faster than real time `frame_nanos` passes.
    /// - Returns: 0 to `max_ticks_per_frame` times `speed`; the caller takes each with `Step`.
    /// - Fails: never.
    u32 Advance(u64 frame_nanos, u32 speed = 1);

    /// Takes the next tick, due or not (a single step while paused).
    ///
    /// - Fails: never.
    TickInfo Step();

    /// Returns how far the time held is into the next tick, from 0 up to but not 1.
    ///
    /// - Fails: never.
    f32 Alpha() const;

    /// Returns how many ticks `Step` has given.
    ///
    /// - Fails: never.
    u64 Ticks() const { return ticks_; }

    /// Returns how many ticks were dropped because a frame held more than the cap.
    ///
    /// - Fails: never.
    u64 DroppedTicks() const { return dropped_; }

    /// Returns the rate and the cap.
    ///
    /// - Fails: never.
    const ClockConfig& Config() const { return config_; }

private:
    ClockConfig config_;
    u64 held_ = 0;  // time not yet in a tick, in nanoseconds times the rate: less than a second of those is one tick
    u64 ticks_ = 0;
    u64 dropped_ = 0;
};

/// Where a main loop gets the time from. A test gives its own.
///
/// - Thread-safety: thread-compatible.
/// - Ownership: owned by the caller of the loop.
class TimeSource
{
public:
    /// Destroys the source.
    ///
    /// - Fails: never.
    virtual ~TimeSource() = default;

    /// Returns a monotonic time in nanoseconds.
    ///
    /// - Fails: never.
    virtual u64 Now() = 0;

    /// Waits.
    ///
    /// - Param nanos: for how long.
    /// - Fails: never.
    virtual void Sleep(u64 nanos) = 0;
};

/// How a main loop runs.
///
/// - Thread-safety: thread-compatible plain data.
struct LoopConfig
{
    ClockConfig clock;        ///< The simulation's clock.
    u64 frame_cap_nanos = 0;  ///< The least time from one frame's start to the next in `Run`; 0 for no cap.
};

/// Runs frames: `BeginFrame`, the ticks that are due, `Render`, `EndFrame`. A program derives from it and fills them
/// in.
///
/// - Thread-safety: thread-compatible; one thread runs it, and its hooks are called on that thread.
/// - Ownership: borrows the time source, which must outlive it.
class MainLoop
{
public:
    /// Makes a loop.
    ///
    /// - Param config: the clock and the frame cap.
    /// - Param time: the time source, or null for the system's monotonic clock.
    /// - Aborts: a clock config `FixedClock` refuses.
    /// - Ownership: borrows `time`.
    explicit MainLoop(const LoopConfig& config, TimeSource* time = nullptr);
    /// Destroys the loop.
    ///
    /// - Fails: never.
    virtual ~MainLoop() = default;
    MainLoop(const MainLoop&) = delete;
    MainLoop& operator=(const MainLoop&) = delete;

    /// Runs frames until `Quit`, sleeping what a frame leaves of the frame cap.
    ///
    /// - Returns: the exit code given to `Quit`.
    /// - Aborts: called from a hook.
    i32 Run();

    /// Runs one frame, with no frame cap: for a program that another loop drives. The first frame's length is 0.
    ///
    /// - Returns: false once `Quit` was asked, also by this frame; nothing runs after that.
    /// - Aborts: called from a hook.
    bool RunFrame();

    /// Ends the loop. The rest of the frame's ticks and its `Render` are left out; a frame that was begun is ended.
    ///
    /// - Param exit_code: what `Run` returns.
    /// - Fails: never.
    void Quit(i32 exit_code = 0);

    /// Returns whether `Quit` was called.
    ///
    /// - Fails: never.
    bool Quitting() const { return quitting_; }

    /// Returns the exit code given to `Quit`.
    ///
    /// - Fails: never.
    i32 ExitCode() const { return exit_code_; }

    /// Stops or restarts the ticks.
    ///
    /// Frames go on. They draw what was on the screen when the loop paused, and after a single step the latest state
    /// (`alpha` 1). Time spent paused is not made up: the frame that finds the loop running again counts no time.
    /// Pausing from a tick leaves out the frame's other ticks.
    ///
    /// - Param paused: whether to stop.
    /// - Fails: never.
    void SetPaused(bool paused);

    /// Returns whether the ticks are stopped.
    ///
    /// - Fails: never.
    bool Paused() const { return paused_; }

    /// Asks for one tick of a paused loop: in this frame when called from `BeginFrame`, else in the next. Does nothing
    /// when the loop is not paused.
    ///
    /// - Fails: never.
    void StepOnce() { step_asked_ = paused_; }

    /// Sets how fast simulated time passes against real time.
    ///
    /// - Param scale: 0 to `kMaxTimeScale`.
    /// - Returns: false for a value out of range or not a number; the scale is then unchanged.
    /// - Fails: as returned.
    bool SetTimeScale(f64 scale);

    /// Returns the time scale.
    ///
    /// - Fails: never.
    f64 TimeScale() const { return time_scale_; }

    /// Returns the clock, to read.
    ///
    /// - Ownership: borrows the loop's clock.
    /// - Fails: never.
    const FixedClock& Clock() const { return clock_; }

    /// Returns how many frames were begun.
    ///
    /// - Fails: never.
    u64 Frame() const { return frames_; }

protected:
    /// Replaces the clock's configuration before the first frame, for a program that reads it from its settings.
    ///
    /// - Param config: the clock and the frame cap.
    /// - Param time: the time source from now on; null keeps the one there is.
    /// - Aborts: a frame has run.
    /// - Ownership: borrows `time`, which must outlive the loop.
    void Configure(const LoopConfig& config, TimeSource* time = nullptr);

    /// Called at a frame's start: input and everything else that happens once a frame.
    ///
    /// - Param frame_seconds: the real time since the last frame began, not scaled.
    /// - Fails: never.
    virtual void BeginFrame(f64 frame_seconds) { static_cast<void>(frame_seconds); }

    /// Called for each simulation tick, 0 or more times a frame.
    ///
    /// - Param tick: which tick and how long.
    /// - Fails: never.
    virtual void Tick(const TickInfo& tick) { static_cast<void>(tick); }

    /// Called to draw.
    ///
    /// - Param alpha: how far to blend from the last tick's start (0) to its end (1).
    /// - Fails: never.
    virtual void Render(f32 alpha) { static_cast<void>(alpha); }

    /// Called at a frame's end.
    ///
    /// - Fails: never.
    virtual void EndFrame() {}

private:
    class SystemTime final : public TimeSource
    {
    public:
        u64 Now() override;
        void Sleep(u64 nanos) override;
    };

    SystemTime system_time_;
    TimeSource* time_;
    FixedClock clock_;
    u64 frame_cap_nanos_;
    u64 last_start_ = 0;
    u64 frames_ = 0;
    f64 time_scale_ = 1.0;
    i32 exit_code_ = 0;
    bool quitting_ = false;
    bool paused_ = false;
    bool step_asked_ = false;
    bool stepped_ = false;  // a single step ran in this pause
    bool resumed_ = false;  // the loop was unpaused: the time since the last frame is the pause's
    bool in_frame_ = false;
};

}  // namespace vse::loop
