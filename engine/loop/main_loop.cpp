#include "loop/main_loop.h"

#include "lang/scalar.h"
#include "log/assert.h"
#include "os/os.h"

namespace vse::loop
{
namespace
{

constexpr u64 kNanosPerSecond = 1000000000ull;
constexpr u64 kMaxFrameNanos = 3600 * kNanosPerSecond;  // times the highest rate it still fits a u64

}  // namespace

FixedClock::FixedClock(const ClockConfig& config) : config_(config)
{
    ENGINE_ASSERT(config.tick_rate >= 1 && config.tick_rate <= kMaxTickRate, "FixedClock: tick rate out of range");
    ENGINE_ASSERT(config.max_ticks_per_frame >= 1, "FixedClock: a frame must be able to run a tick");
}

u32 FixedClock::Advance(u64 frame_nanos, u32 speed)
{
    held_ += (frame_nanos < kMaxFrameNanos ? frame_nanos : kMaxFrameNanos) * config_.tick_rate;
    u64 due = held_ / kNanosPerSecond;
    held_ %= kNanosPerSecond;
    const u64 cap = static_cast<u64>(config_.max_ticks_per_frame) * (speed > 1 ? speed : 1);
    if (due > cap)
    {
        dropped_ += due - cap;
        due = cap;
    }
    return static_cast<u32>(due);
}

TickInfo FixedClock::Step()
{
    const u64 rate = config_.tick_rate;
    const u64 r = ticks_ % rate;  // `rate` ticks are exactly a second, so the lengths repeat
    TickInfo tick;
    tick.index = ticks_++;
    tick.dt = static_cast<f32>(1.0 / static_cast<f64>(rate));
    tick.nanos = ((r + 1) * kNanosPerSecond + rate - 1) / rate - (r * kNanosPerSecond + rate - 1) / rate;
    return tick;
}

f32 FixedClock::Alpha() const
{
    const f32 alpha = static_cast<f32>(static_cast<f64>(held_) / static_cast<f64>(kNanosPerSecond));
    return alpha < 1.0f ? alpha : 0x1.fffffep-1f;  // the narrowing can round up to 1
}

u64 MainLoop::SystemTime::Now()
{
    return os::MonotonicTimeNanos();
}

void MainLoop::SystemTime::Sleep(u64 nanos)
{
    os::SleepNanos(nanos);
}

MainLoop::MainLoop(const LoopConfig& config, TimeSource* time)
    : time_(time != nullptr ? time : &system_time_), clock_(config.clock), frame_cap_nanos_(config.frame_cap_nanos)
{
}

i32 MainLoop::Run()
{
    while (!quitting_)
    {
        const u64 start = time_->Now();
        if (!RunFrame())
        {
            break;
        }
        const u64 spent = time_->Now() - start;
        if (spent < frame_cap_nanos_)
        {
            time_->Sleep(frame_cap_nanos_ - spent);
        }
    }
    return exit_code_;
}

void MainLoop::Configure(const LoopConfig& config, TimeSource* time)
{
    ENGINE_ASSERT(frames_ == 0 && !in_frame_, "MainLoop::Configure: before the first frame only");
    clock_ = FixedClock(config.clock);
    frame_cap_nanos_ = config.frame_cap_nanos;
    if (time != nullptr)
    {
        time_ = time;
    }
}

bool MainLoop::RunFrame()
{
    ENGINE_ASSERT(!in_frame_, "MainLoop: a frame cannot run inside a frame");
    if (quitting_)
    {
        return false;
    }
    in_frame_ = true;
    const u64 now = time_->Now();
    const u64 elapsed = frames_ == 0 ? 0 : now - last_start_;
    last_start_ = now;
    ++frames_;
    BeginFrame(static_cast<f64>(elapsed) / static_cast<f64>(kNanosPerSecond));
    u32 due = 0;
    if (!quitting_ && paused_)
    {
        due = step_asked_ ? 1 : 0;
        stepped_ = stepped_ || step_asked_;
        step_asked_ = false;
    }
    else if (!quitting_)
    {
        const u64 passed = resumed_ ? 0 : (elapsed < kMaxFrameNanos ? elapsed : kMaxFrameNanos);
        resumed_ = false;
        const u64 scaled = static_cast<u64>(static_cast<f64>(passed) * time_scale_ + 0.5);
        due = clock_.Advance(scaled, static_cast<u32>(Ceil(time_scale_)));
    }
    const bool stepping = paused_;
    for (u32 i = 0; i < due && !quitting_ && (stepping || !paused_); ++i)
    {
        Tick(clock_.Step());
    }
    if (!quitting_)
    {
        Render(paused_ && stepped_ ? 1.0f : clock_.Alpha());
    }
    EndFrame();
    in_frame_ = false;
    return !quitting_;
}

void MainLoop::Quit(i32 exit_code)
{
    quitting_ = true;
    exit_code_ = exit_code;
}

void MainLoop::SetPaused(bool paused)
{
    resumed_ = resumed_ || (paused_ && !paused);
    paused_ = paused;
    step_asked_ = step_asked_ && paused;
    stepped_ = stepped_ && paused;
}

bool MainLoop::SetTimeScale(f64 scale)
{
    if (!IsFinite(scale) || scale < 0.0 || scale > kMaxTimeScale)
    {
        return false;
    }
    time_scale_ = scale;
    return true;
}

}  // namespace vse::loop
