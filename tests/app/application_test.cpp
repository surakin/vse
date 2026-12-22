// The application base class: its lifecycle with no window, the input edges between ticks, the command line and the
// settings, and a failed start.
#include <catch2/catch_test_macros.hpp>

#include "app/application.h"
#include "cstr/cstr.h"
#include "lang/initializer_list.h"

using namespace vse;

namespace
{

constexpr u64 kMs = 1000000;

struct FakeTime final : loop::TimeSource
{
    u64 now = 0;
    u64 Now() override { return now; }
    void Sleep(u64 nanos) override { now += nanos; }
};

// Plays a list of events, each at its frame, and moves the clock on by the next frame's length.
struct Script final : app::InputSource
{
    struct Step
    {
        u64 frame_nanos = 0;
        Vector<os::InputEvent> events;
    };
    FakeTime* time = nullptr;
    Vector<Step> steps;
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
            events->Push(e);
        }
        ++next;
        if (time != nullptr && next < steps.Size())
        {
            time->now += steps[next].frame_nanos;  // the next frame begins this much later
        }
        return true;
    }

    Step& Add(u64 frame_nanos)
    {
        steps.Push(Step{frame_nanos, {}});
        return steps[steps.Size() - 1];
    }
};

os::InputEvent KeyEvent(os::InputEventType type, os::Key key, bool repeat = false)
{
    os::InputEvent e;
    e.type = type;
    e.key = key;
    e.repeat = repeat;
    return e;
}

struct Probe : app::Application
{
    using app::Application::Application;
    String<HeapAllocator> trail{HeapAllocator::Default()};
    u32 ticks = 0;
    u32 frames = 0;
    u32 tick_presses = 0;
    u32 tick_releases = 0;
    u32 frame_presses = 0;
    u32 events = 0;
    u32 quit_at = 0;
    bool fail_start = false;
    bool saw_window = true;
    bool headless = false;
    i64 program_value = 0;
    u32 ticks_at_press = 0;

    bool OnStart() override
    {
        trail.Append("s");
        saw_window = Window() != nullptr;
        headless = Headless();
        return !fail_start;
    }
    void OnEvent(const os::InputEvent&) override { ++events; }
    void OnInput(const app::Input& input) override { frame_presses += input.edges.Pressed(os::Key::Space) ? 1 : 0; }
    void OnTick(const loop::TickInfo&, const app::Input& input) override
    {
        ++ticks;
        if (input.edges.Pressed(os::Key::Space))
        {
            ++tick_presses;
            ticks_at_press = ticks;
        }
        tick_releases += input.edges.Released(os::Key::Space) ? 1 : 0;
        if (quit_at != 0 && ticks == quit_at)
        {
            Quit(7);
        }
    }
    void OnFrame(f64) override { ++frames; }
    void OnRender(f32) override { trail.Append("R"); }
    void OnShutdown() override { trail.Append("x"); }
};

i32 RunWith(app::Application& application, InitializerList<const char*> args)
{
    Vector<char*> argv;
    argv.Push(const_cast<char*>("app_test"));
    for (const char* a : args)
    {
        argv.Push(const_cast<char*>(a));
    }
    return application.Main(static_cast<int>(argv.Size()), argv.Data());
}

app::ApplicationDesc Headless()
{
    app::ApplicationDesc desc;
    desc.name = "app_test";
    desc.window = false;
    return desc;
}

}  // namespace

TEST_CASE("Application: a counted headless run is that many ticks, with no window and no drawing", "[app]")
{
    Probe probe(Headless());
    CHECK(RunWith(probe, {"--frames", "90"}) == 0);
    CHECK(probe.ticks == 90);
    CHECK(probe.headless);
    CHECK(!probe.saw_window);
    CHECK(probe.trail.View() == StringView("sx"));
}

TEST_CASE("Application: a counted headless run with scripted input counts ticks too", "[app]")
{
    Script script;  // no time source: the application's own clock has to pace it
    for (u32 i = 0; i < 100; ++i)
    {
        script.Add(0);
    }
    app::ApplicationDesc desc;
    desc.name = "probe";
    desc.window = false;
    desc.input_source = &script;
    Probe probe(desc);
    CHECK(RunWith(probe, {"--frames", "20"}) == 0);
    CHECK(probe.ticks == 20);
}

TEST_CASE("Application: --headless takes the window away from a program that has one", "[app]")
{
    app::ApplicationDesc desc = Headless();
    desc.window = true;
    Probe probe(desc);
    CHECK(RunWith(probe, {"--headless", "--frames=3"}) == 0);
    CHECK(probe.headless);
    CHECK(probe.ticks == 3);
}

TEST_CASE("Application: Quit from a tick ends the run with its code", "[app]")
{
    Probe probe(Headless());
    probe.quit_at = 5;
    CHECK(RunWith(probe, {"--frames", "100"}) == 7);
    CHECK(probe.ticks == 5);
    CHECK(probe.trail.View() == StringView("sx"));
}

TEST_CASE("Application: the tick rate is a setting with the program's default", "[app]")
{
    FakeTime time;
    Script script;
    script.time = &time;
    script.Add(0);
    script.Add(100 * kMs);
    app::ApplicationDesc desc = Headless();
    desc.time = &time;
    desc.input_source = &script;
    desc.tick_rate = 30;
    Probe by_default(desc);
    CHECK(RunWith(by_default, {}) == 0);
    CHECK(by_default.ticks == 3);

    time.now = 0;
    script.next = 0;
    Probe set(desc);
    CHECK(RunWith(set, {"--set", "app.tick_rate=100", "--set", "app.max_ticks_per_frame=8"}) == 0);
    CHECK(set.ticks == 8);
}

TEST_CASE("Application: a program whose rate is fixed refuses another one", "[app]")
{
    app::ApplicationDesc desc = Headless();
    desc.tick_rate = 30;
    desc.fixed_tick_rate = true;
    Probe other(desc);
    CHECK(RunWith(other, {"--frames", "3", "--tick-rate", "60"}) == 2);  // a usage error
    CHECK(other.trail.View() == StringView(""));

    Probe same(desc);
    CHECK(RunWith(same, {"--frames", "3", "--tick-rate", "30"}) == 0);
    CHECK(same.ticks == 3);
}

TEST_CASE("Application: a press reaches one tick, whether a frame runs none or several", "[app]")
{
    FakeTime time;
    Script script;
    script.time = &time;
    script.Add(0);
    // A press and release within one poll, in a frame too short for a tick.
    Script::Step& quick = script.Add(1 * kMs);
    quick.events.Push(KeyEvent(os::InputEventType::KeyDown, os::Key::Space));
    quick.events.Push(KeyEvent(os::InputEventType::KeyUp, os::Key::Space));
    script.Add(1 * kMs);
    script.Add(30 * kMs);  // three ticks
    Script::Step& held = script.Add(30 * kMs);
    held.events.Push(KeyEvent(os::InputEventType::KeyDown, os::Key::Space));
    held.events.Push(KeyEvent(os::InputEventType::KeyDown, os::Key::Space, true));
    script.Add(30 * kMs);
    app::ApplicationDesc desc = Headless();
    desc.time = &time;
    desc.input_source = &script;
    desc.tick_rate = 100;
    Probe probe(desc);
    CHECK(RunWith(probe, {}) == 0);
    CHECK(probe.ticks >= 8);
    CHECK(probe.tick_presses == 2);
    CHECK(probe.tick_releases == 1);
    CHECK(probe.frame_presses == 2);
    CHECK(probe.events == 4);
}

TEST_CASE("Application: a failed start and a bad command line are exit codes, and nothing is shut down", "[app]")
{
    Probe failing(Headless());
    failing.fail_start = true;
    CHECK(RunWith(failing, {"--frames", "3"}) == app::Application::kExitFailure);
    CHECK(failing.trail.View() == StringView("s"));
    CHECK(failing.ticks == 0);

    for (const char* bad : {"--nonsense", "--frames=many", "stray"})
    {
        Probe probe(Headless());
        CHECK(RunWith(probe, {bad}) == app::Application::kExitUsage);
        CHECK(probe.trail.Length() == 0);
    }
    Probe help(Headless());
    CHECK(RunWith(help, {"--help"}) == 0);
    CHECK(help.trail.Length() == 0);
}

TEST_CASE("Application: a program's own options and settings are read", "[app]")
{
    struct Own : Probe
    {
        using Probe::Probe;
        bool OnCommandLine(const os::CommandLine<HeapAllocator>& line) override
        {
            StringView value;
            if (!line.TryGetOption("shapes", value))
            {
                return false;
            }
            program_value = static_cast<i64>(value.Length());
            return true;
        }
    };
    static const os::CommandLineOption kOptions[] = {{"shapes", true}};
    app::ApplicationDesc desc = Headless();
    desc.options = Span<const os::CommandLineOption>(kOptions, 1);
    desc.register_settings = [](settings::Registry* registry, void*)
    {
        settings::SettingDesc d = settings::MakeInt("probe.value", 4, 0, 100);
        d.flag = "probe-value";
        d.description = "a test's own";
        d.group = "probe";
        registry->Register(d);
    };
    Own probe(desc);
    CHECK(RunWith(probe, {"--shapes", "abc", "--probe-value=9", "--frames=1"}) == 0);
    CHECK(probe.program_value == 3);
    const settings::Registry& registry = probe.Settings().GetRegistry();
    CHECK(registry.Current(registry.Find(StringView("probe.value"))).AsInt() == 9);
}

TEST_CASE("Application: the job scheduler is made once", "[app]")
{
    Probe probe(Headless());
    jobs::Scheduler* first = &probe.Jobs();
    CHECK(first == &probe.Jobs());
    CHECK(first->ParticipantCount() >= 1);
}

TEST_CASE("Application: an exit code survives the frame that also reaches the count", "[app]")
{
    Probe probe(Headless());
    probe.quit_at = 5;
    CHECK(RunWith(probe, {"--frames", "5"}) == 7);
}

TEST_CASE("Application: a counted headless run ends when the simulation stands still", "[app]")
{
    struct Stopped : Probe
    {
        using Probe::Probe;
        bool OnStart() override
        {
            SetPaused(true);
            return true;
        }
        void OnFrame(f64) override
        {
            if (++frames > 1000)
            {
                Quit(9);  // rather than hang
            }
        }
    };
    Stopped probe(Headless());
    CHECK(RunWith(probe, {"--frames", "10"}) == 0);
    CHECK(probe.ticks == 0);
}

TEST_CASE("Application: a counted headless run is never more than N ticks", "[app]")
{
    struct Fast : Probe
    {
        using Probe::Probe;
        bool OnStart() override { return SetTimeScale(2.0); }
    };
    Fast probe(Headless());
    CHECK(RunWith(probe, {"--frames", "3"}) == 0);
    CHECK(probe.ticks == 3);
}

TEST_CASE("Application: --help is answered before the program reads its arguments", "[app]")
{
    struct Needs : Probe
    {
        using Probe::Probe;
        bool OnCommandLine(const os::CommandLine<HeapAllocator>& line) override { return line.ArgCount() == 1; }
    };
    Needs probe(Headless());
    CHECK(RunWith(probe, {"--help"}) == 0);
    Needs short_form(Headless());
    CHECK(RunWith(short_form, {"-h"}) == 0);
    CHECK(short_form.trail.Length() == 0);
}

TEST_CASE("Application: input made while paused is not replayed to the tick after", "[app]")
{
    struct Pauser : Probe
    {
        using Probe::Probe;
        void OnInput(const app::Input& input) override
        {
            if (input.edges.Pressed(os::Key::P))
            {
                SetPaused(!Paused());
            }
        }
    };
    FakeTime time;
    Script script;
    script.time = &time;
    script.Add(0);
    script.Add(30 * kMs).events.Push(KeyEvent(os::InputEventType::KeyDown, os::Key::P));
    script.Add(30 * kMs).events.Push(KeyEvent(os::InputEventType::KeyDown, os::Key::Space));  // while paused
    script.Add(30 * kMs);
    script.Add(30 * kMs).events.Push(KeyEvent(os::InputEventType::KeyDown, os::Key::P));
    script.Add(30 * kMs);
    app::ApplicationDesc desc = Headless();
    desc.time = &time;
    desc.input_source = &script;
    desc.tick_rate = 100;
    Pauser probe(desc);
    CHECK(RunWith(probe, {}) == 0);
    CHECK(probe.ticks > 0);
    CHECK(probe.tick_presses == 0);
}

TEST_CASE("Application: a program without --headless refuses it", "[app]")
{
    app::ApplicationDesc desc;
    desc.name = "app_test";
    desc.headless_option = false;
    app::Application application(desc);
    char name[] = "app_test";
    char flag[] = "--headless";
    char* argv[] = {name, flag};
    CHECK(application.Main(2, argv) == app::Application::kExitUsage);
}
