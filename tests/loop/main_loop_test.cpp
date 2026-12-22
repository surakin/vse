// The fixed clock and the main loop, on a time source the test moves by hand.
#include <catch2/catch_test_macros.hpp>

#include "containers/vector.h"
#include "lang/limits.h"
#include "loop/main_loop.h"

using namespace vse;
using namespace vse::loop;

namespace
{

constexpr u64 kMs = 1000000;
constexpr u64 kSecond = 1000000000;

struct FakeTime final : TimeSource
{
    u64 now = 5 * kSecond;
    Vector<u64> slept;
    u64 Now() override { return now; }
    void Sleep(u64 nanos) override
    {
        slept.Push(nanos);
        now += nanos;
    }
};

enum class Hook : u8
{
    Begin,
    Tick,
    Render,
    End,
};

struct Recorder : MainLoop
{
    using MainLoop::MainLoop;
    Vector<Hook> hooks;
    Vector<TickInfo> ticks;
    f64 frame_seconds = -1.0;
    f32 alpha = -1.0f;
    Hook quit_in = Hook::Begin;
    bool quit = false;
    bool pause_in_tick = false;

    void At(Hook hook)
    {
        hooks.Push(hook);
        if (quit && quit_in == hook)
        {
            Quit(3);
        }
    }
    void BeginFrame(f64 seconds) override
    {
        frame_seconds = seconds;
        At(Hook::Begin);
    }
    void Tick(const TickInfo& tick) override
    {
        ticks.Push(tick);
        if (pause_in_tick)
        {
            SetPaused(true);
        }
        At(Hook::Tick);
    }
    void Render(f32 a) override
    {
        alpha = a;
        At(Hook::Render);
    }
    void EndFrame() override { At(Hook::End); }

    u32 Count(Hook hook) const
    {
        u32 n = 0;
        for (const Hook h : hooks)
        {
            n += h == hook ? 1 : 0;
        }
        return n;
    }
    // Moves the time and runs a frame; returns how many ticks it had.
    u32 After(FakeTime& time, u64 nanos)
    {
        const usize before = ticks.Size();
        time.now += nanos;
        RunFrame();
        return static_cast<u32>(ticks.Size() - before);
    }
};

}  // namespace

TEST_CASE("FixedClock: no rounding builds up, whatever the rate and the frame lengths", "[loop]")
{
    for (const u32 rate : {1u, 30u, 60u, 90u, 144u, 165u, 1000u})
    {
        FixedClock clock({rate, 1000000});
        u64 elapsed = 0;
        u64 ticks = 0;
        for (u32 i = 0; i < 5000; ++i)
        {
            const u64 frame = 1 + (static_cast<u64>(i) * 7919 * kMs / 13) % (40 * kMs);
            elapsed += frame;
            ticks += clock.Advance(frame);
        }
        CHECK(ticks == elapsed / kSecond * rate + elapsed % kSecond * rate / kSecond);
        CHECK(clock.DroppedTicks() == 0);
    }
}

TEST_CASE("FixedClock: a tick's nanoseconds add up to a second, each due one step of that rate", "[loop]")
{
    for (const u32 rate : {1u, 7u, 60u, 90u, 144u, 165u, 999u, 1000u})
    {
        FixedClock clock({rate, 4});
        u64 sum = 0;
        for (u32 i = 0; i < 3 * rate; ++i)
        {
            const TickInfo tick = clock.Step();
            CHECK(tick.index == i);
            sum += tick.nanos;
            REQUIRE(sum / kSecond * rate + sum % kSecond * rate / kSecond == i + 1);
        }
        CHECK(sum == 3 * kSecond);
    }
}

TEST_CASE("FixedClock: a long stall runs the cap and drops the rest, keeping the fraction", "[loop]")
{
    FixedClock clock({100, 4});
    CHECK(clock.Advance(1005 * kMs) == 4);
    CHECK(clock.DroppedTicks() == 96);
    CHECK(clock.Alpha() == 0.5f);
    CHECK(clock.Advance(5 * kMs) == 1);
    CHECK(clock.Advance(Limits<u64>::Max()) == 4);
}

TEST_CASE("FixedClock: alpha stays below 1 however near the next tick is", "[loop]")
{
    FixedClock clock({1, 4});
    CHECK(clock.Advance(kSecond - 1) == 0);
    CHECK(clock.Alpha() < 1.0f);
}

TEST_CASE("MainLoop: a time scale above 1 is not cut down by the cap meant for stalls", "[loop]")
{
    FakeTime time;
    Recorder loop(LoopConfig{{100, 4}, 0}, &time);
    loop.After(time, 0);
    CHECK(loop.SetTimeScale(8.0));
    CHECK(loop.After(time, 10 * kMs) == 8);
    CHECK(loop.Clock().DroppedTicks() == 0);
    CHECK(loop.After(time, kSecond) == 32);  // a stall is still capped
}

TEST_CASE("MainLoop: the time up to the frame that resumes is not made up", "[loop]")
{
    FakeTime time;
    Recorder loop(LoopConfig{{100, 4}, 0}, &time);
    loop.After(time, 0);
    loop.SetPaused(true);
    loop.SetPaused(false);  // with no frame run in between, as a suspended program would
    CHECK(loop.After(time, kSecond) == 0);
    CHECK(loop.Clock().DroppedTicks() == 0);
    CHECK(loop.After(time, 10 * kMs) == 1);
}

TEST_CASE("MainLoop: hooks run in order, with the ticks the time holds", "[loop]")
{
    FakeTime time;
    Recorder loop(LoopConfig{{100, 4}, 0}, &time);
    CHECK(loop.After(time, 7 * kSecond) == 0);  // the first frame has no length
    CHECK(loop.frame_seconds == 0.0);
    CHECK(loop.After(time, 25 * kMs) == 2);
    CHECK(loop.alpha == 0.5f);
    CHECK(loop.frame_seconds == 0.025);
    CHECK(loop.After(time, 4 * kMs) == 0);
    CHECK(loop.After(time, 1 * kMs) == 1);
    REQUIRE(loop.hooks.Size() == 4 * 3 + 3);
    const Hook second[] = {Hook::Begin, Hook::Tick, Hook::Tick, Hook::Render, Hook::End};
    for (u32 i = 0; i < 5; ++i)
    {
        CHECK(loop.hooks[3 + i] == second[i]);
    }
    CHECK(loop.ticks[2].index == 2);
    CHECK(loop.ticks[0].dt == 0.01f);
    CHECK(loop.ticks[0].nanos == 10 * kMs);
    CHECK(loop.Frame() == 4);
}

TEST_CASE("MainLoop: paused runs no tick and draws the latest state; a single step runs one", "[loop]")
{
    FakeTime time;
    Recorder loop(LoopConfig{{100, 4}, 0}, &time);
    loop.After(time, 0);
    loop.After(time, 15 * kMs);
    loop.SetPaused(true);
    CHECK(loop.After(time, 3 * kSecond) == 0);
    CHECK(loop.alpha == 0.5f);  // the picture stays as it was
    loop.StepOnce();
    CHECK(loop.After(time, 50 * kMs) == 1);
    CHECK(loop.alpha == 1.0f);  // the step's whole result
    CHECK(loop.After(time, 50 * kMs) == 0);
    CHECK(loop.alpha == 1.0f);
    loop.SetPaused(false);
    CHECK(loop.After(time, 40 * kMs) == 0);  // the pause added no time
    CHECK(loop.After(time, 5 * kMs) == 1);   // and the half tick from before it is still there
    CHECK(loop.Clock().DroppedTicks() == 0);
}

TEST_CASE("MainLoop: a step asked while running is forgotten, and a tick may pause the loop", "[loop]")
{
    FakeTime time;
    Recorder loop(LoopConfig{{100, 4}, 0}, &time);
    loop.After(time, 0);
    loop.StepOnce();
    CHECK(loop.After(time, 0) == 0);
    loop.pause_in_tick = true;
    CHECK(loop.After(time, 35 * kMs) == 1);
    loop.pause_in_tick = false;
    CHECK(loop.After(time, 10 * kMs) == 0);  // no step left over
}

TEST_CASE("MainLoop: the time scale stretches time and a value out of range is refused", "[loop]")
{
    FakeTime time;
    Recorder loop(LoopConfig{{100, 16}, 0}, &time);
    loop.After(time, 0);
    CHECK(loop.SetTimeScale(2.0));
    CHECK(loop.After(time, 20 * kMs) == 4);
    CHECK(loop.SetTimeScale(0.0));
    CHECK(loop.After(time, kSecond) == 0);
    CHECK(!loop.SetTimeScale(-1.0));
    CHECK(!loop.SetTimeScale(101.0));
    CHECK(loop.TimeScale() == 0.0);
}

TEST_CASE("MainLoop: quit from any hook ends the frame it was begun in", "[loop]")
{
    for (const Hook hook : {Hook::Begin, Hook::Tick, Hook::Render, Hook::End})
    {
        FakeTime time;
        Recorder loop(LoopConfig{{100, 4}, 0}, &time);
        loop.After(time, 0);
        loop.hooks.Clear();
        loop.quit_in = hook;
        loop.quit = true;
        loop.After(time, 30 * kMs);
        CHECK(loop.Quitting());
        CHECK(loop.ExitCode() == 3);
        CHECK(loop.Count(Hook::Begin) == 1);
        CHECK(loop.Count(Hook::End) == 1);
        CHECK(loop.Count(Hook::Tick) == (hook == Hook::Begin ? 0u : hook == Hook::Tick ? 1u : 3u));
        CHECK(loop.Count(Hook::Render) == (hook == Hook::Begin || hook == Hook::Tick ? 0u : 1u));
        CHECK(!loop.RunFrame());
        CHECK(loop.Count(Hook::Begin) == 1);
    }
}

TEST_CASE("MainLoop: Run goes until Quit and a frame cap sleeps what a frame left", "[loop]")
{
    struct Capped : MainLoop
    {
        using MainLoop::MainLoop;
        FakeTime* time = nullptr;
        u32 frames = 0;
        void Render(f32) override
        {
            time->now += frames == 1 ? 30 * kMs : 4 * kMs;  // the second frame overruns
            if (++frames == 3)
            {
                Quit(7);
            }
        }
    };
    FakeTime time;
    Capped loop(LoopConfig{{100, 4}, 10 * kMs}, &time);
    loop.time = &time;
    CHECK(loop.Run() == 7);
    CHECK(loop.frames == 3);
    REQUIRE(time.slept.Size() == 1);  // not after the overrun, nor after the last
    CHECK(time.slept[0] == 6 * kMs);
}
