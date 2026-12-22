// The hello-window program (`hello_window`, `hello_window_asan`): opens a window and logs the input state.
// Verification lives in /tests/foundation (Catch2, run by `vsebuild test`) — this file has no test logic of its own.
#include "app/application.h"
#include "log/log.h"
#include "mem/arena_allocator.h"
#include "os/command_line.h"
#include "platform/entry_point.h"
#include "platform/input.h"
#include "os/os.h"
#include "string/string.h"

using namespace vse;

namespace
{

void WriteLine(StringView label, StringView value)
{
    ArenaAllocator scratch(256);
    StringBuilder<ArenaAllocator> line(scratch);
    line.Append(label).Append(value).Append('\n');
    os::Write(1, line.CStr(), line.View().Length());
}

// Parses a non-negative decimal integer; false on empty/non-digit/overflow-ish input.
bool ParseSeconds(StringView text, u64& out)
{
    if (text.Length() == 0 || text.Length() > 6)
    {
        return false;
    }
    u64 value = 0;
    for (usize i = 0; i < text.Length(); ++i)
    {
        if (text[i] < '0' || text[i] > '9')
        {
            return false;
        }
        value = value * 10 + static_cast<u64>(text[i] - '0');
    }
    out = value;
    return true;
}

// Day 22/23 debug readout: logs InputState whenever something in it
// changed since the last frame (so a human at the keyboard/mouse can
// confirm each interaction lands, without a per-frame log flood).
struct InputSnapshot
{
    f64 mouse_x = 0.0;
    f64 mouse_y = 0.0;
    bool inside = false;
    u32 buttons = 0;
    u32 modifiers = 0;
    f64 scroll_dx = 0.0;
    f64 scroll_dy = 0.0;
    u32 keys_down = 0;
};

u32 CountKeysDown(const os::KeyboardState& kb)
{
    u32 n = 0;
    for (usize i = 1; i < os::KeyboardState::kKeyCount; ++i)
    {
        if (kb.IsDown(static_cast<os::Key>(i)))
        {
            ++n;
        }
    }
    return n;
}

void LogInputIfChanged(const os::InputState& in, InputSnapshot& prev)
{
    InputSnapshot cur;
    cur.mouse_x = in.mouse_x;
    cur.mouse_y = in.mouse_y;
    cur.inside = in.pointer_inside;
    cur.buttons = in.mouse_buttons;
    cur.modifiers = in.keyboard.modifiers;
    cur.scroll_dx = in.scroll_dx;
    cur.scroll_dy = in.scroll_dy;
    cur.keys_down = CountKeysDown(in.keyboard);

    bool changed = cur.mouse_x != prev.mouse_x || cur.mouse_y != prev.mouse_y || cur.inside != prev.inside ||
                   cur.buttons != prev.buttons || cur.modifiers != prev.modifiers || cur.scroll_dx != prev.scroll_dx ||
                   cur.scroll_dy != prev.scroll_dy || cur.keys_down != prev.keys_down;
    if (changed)
    {
        ArenaAllocator scratch(512);
        StringBuilder<ArenaAllocator> line(scratch);
        line.Append("input: mouse=(").AppendFloat(cur.mouse_x, 1).Append(',').AppendFloat(cur.mouse_y, 1);
        line.Append(") inside=").AppendUInt(cur.inside ? 1 : 0);
        line.Append(" buttons=0x").AppendHex(cur.buttons);
        line.Append(" scroll=(").AppendFloat(cur.scroll_dx, 1).Append(',').AppendFloat(cur.scroll_dy, 1);
        line.Append(") mods=0x").AppendHex(cur.modifiers);
        line.Append(" keys_down=").AppendUInt(cur.keys_down);
        line.Append(" W=").AppendUInt(in.keyboard.IsDown(os::Key::W) ? 1 : 0);
        line.Append('\n');
        os::Write(1, line.CStr(), line.View().Length());
    }
    prev = cur;
}

const os::CommandLineOption kCliOptions[] = {{"log-level", true}, {"run-seconds", true}, {"frame-times", false}};

app::ApplicationDesc Desc()
{
    app::ApplicationDesc desc;
    desc.name = "hello_window";
    desc.usage = "usage: PROGRAM [--backend NAME] [--log-level error|warn|info|debug|trace] [--run-seconds N] "
                 "[--frame-times] [ARGUMENT...]\n";
    desc.options = Span<const os::CommandLineOption>(kCliOptions, 3);
    desc.headless_option = false;
    return desc;
}

// A window and no device: what the platform layer reports is printed. The loop runs at the tick rate, and ends after
// `--run-seconds` (6, so that an automated run terminates) or when the window is closed.
class HelloWindow final : public app::Application
{
public:
    HelloWindow() : app::Application(Desc()) { SetWindowTitle(StringView("Visual Storm Engine")); }

protected:
    // Positional arguments are free and echoed like the flags; a flag the program does not declare is refused.
    bool OnCommandLine(const os::CommandLine<HeapAllocator>& line) override;
    bool OnStart() override
    {
        start_ = os::MonotonicTimeNanos();
        return true;
    }
    void OnFrame(f64 seconds) override
    {
        if (print_frame_times_)
        {
            ArenaAllocator scratch(256);
            StringBuilder<ArenaAllocator> line(scratch);
            line.Append("delta_ms: ").AppendFloat(seconds * 1000.0, 3).Append('\n');
            os::Write(1, line.CStr(), line.View().Length());
        }
        LogInputIfChanged(InputNow(), previous_);
        if (os::MonotonicTimeNanos() - start_ >= run_seconds_ * 1'000'000'000ull)
        {
            Quit(0);
        }
    }

private:
    InputSnapshot previous_;
    LogVerbosity level_ = LogVerbosity::Warn;
    u64 start_ = 0;
    u64 run_seconds_ = 6;
    bool print_frame_times_ = false;
};

bool HelloWindow::OnCommandLine(const os::CommandLine<HeapAllocator>& cmd_line)
{
    print_frame_times_ = cmd_line.HasFlag("frame-times");
    StringView v;
    if (cmd_line.TryGetOption("run-seconds", v))
    {
        u64 parsed = 0;
        if (ParseSeconds(v, parsed))
        {
            run_seconds_ = parsed;
        }
    }
    if (cmd_line.TryGetOption("log-level", v))
    {
        bool known = true;
        if (v == StringView("error"))
        {
            level_ = LogVerbosity::Error;
        }
        else if (v == StringView("warn"))
        {
            level_ = LogVerbosity::Warn;
        }
        else if (v == StringView("info"))
        {
            level_ = LogVerbosity::Info;
        }
        else if (v == StringView("debug"))
        {
            level_ = LogVerbosity::Debug;
        }
        else if (v == StringView("trace"))
        {
            level_ = LogVerbosity::Trace;
        }
        else
        {
            known = false;
        }
        if (known)
        {
            // Here and not in OnStart, so that what opening the window logs is seen too.
            LogCore.SetVerbosity(level_);
            LogRender.SetVerbosity(level_);
            LogPlatform.SetVerbosity(level_);
        }
    }
    return true;
}

}  // namespace

// The program's entry point (platform/entry_point.h): ENGINE_WINDOWED_PROGRAM at the end of the file makes it `main` on
// Linux and `wWinMain` on Windows, where hello_window is a GUI program (no console window). The arguments are already
// stashed for FromNative.
int EngineMain(int argc, char** argv)
{
    ArenaAllocator cmd_line_arena(4096);
    os::CommandLine<ArenaAllocator> cmd_line = os::CommandLine<ArenaAllocator>::FromNative(cmd_line_arena);

    WriteLine("program: ", cmd_line.ProgramName());
    for (usize i = 0; i < cmd_line.ArgCount(); ++i)
    {
        WriteLine("arg: ", cmd_line.Arg(i));
    }
    for (usize i = 0; i < cmd_line.FlagCount(); ++i)
    {
        ArenaAllocator scratch(256);
        StringBuilder<ArenaAllocator> line(scratch);
        line.Append("flag: --").Append(cmd_line.FlagName(i));
        if (cmd_line.FlagHasValue(i))
        {
            line.Append('=').Append(cmd_line.FlagValue(i));
        }
        line.Append('\n');
        os::Write(1, line.CStr(), line.View().Length());
    }

    HelloWindow program;
    return program.Main(argc, argv);
}

ENGINE_WINDOWED_PROGRAM(EngineMain)
