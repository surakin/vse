// demo_checks: the checks of the demos that are not a run of a demo. A C++ program since Phase 29 Day 530 (they were
// game/common/readme_current.cmake, game/renderer_demo/check_assets.cmake and game/common/settings_cli_check.cmake, run
// with cmake -P; the two gave the same report before the scripts were deleted).
//
//   demo_checks --mode readme_current --help <help.golden> --readme <README.md>
//       the README holds the "Settings:" part of the --help golden file verbatim.
//   demo_checks --mode assets_current --mint <program> --assets <dir> --work <dir>
//       the texture files committed under <dir> are exactly what the minter writes, minting twice gives the same bytes,
//       and nothing else is in <dir>.
//   demo_checks --mode settings_cli --kind golden|regex|reproduce --exe <program> --work <dir> [--arg <a>]... [--env
//   K=V]...
//               [--golden <file>] [--expect <regex>] [--expect-code <n>] [--user-file <text> --app <name>]
//               [--expect-listing <regex>]
//       command-line checks of a demo's settings options. The program runs with an environment of its own (an empty
//       one, a private XDG_CONFIG_HOME or HOME or APPDATA, and only the variables of --env), so the developer's own
//       settings cannot change the output; --work is a directory used by this one check alone.
//
// Exit status: 0 passes; 1 a check fails; 64 wrong arguments.
#include "tool_test.h"

#include "build_defs.h"
#include "cstr/format.h"
#include "log/output.h"
#include "os/command_line.h"
#include "os/console.h"
#include "os/process.h"
#include "test/regex.h"

namespace
{

using gates::List;
using gates::StringView;
using gates::Text;
using vse::usize;

int Usage(StringView detail)
{
    vse::out::PrintError(
        "demo_checks: %.*s\nusage: demo_checks --mode readme_current|assets_current|settings_cli [the options of "
        "the mode; see main.cpp]\n",
        static_cast<int>(detail.Length()), detail.Data());
    return 64;
}

int Fail(StringView message)
{
    vse::out::PrintError("%.*s\n", static_cast<int>(message.Length()), message.Data());
    return 1;
}

bool Matches(StringView pattern, StringView text)
{
    vsebuild::Regex regex;
    Text error = vsebuild::MakeText("");
    if (!regex.Compile(pattern, &error))
    {
        gates::Die(vsebuild::Concat({"not a pattern: ", pattern, ": ", error.View()}).View());
    }
    return regex.Search(text);
}

int ReadmeCurrent(StringView help_path, StringView readme_path)
{
    const Text help = gates::ReadOrDie(help_path);
    const Text readme = gates::ReadOrDie(readme_path);
    const usize at = help.View().Find("Settings:\n");
    if (at == help.Length())
    {
        return Fail(vsebuild::Concat({help_path, " has no settings block"}).View());
    }
    const StringView block = help.View().Substring(at);
    if (readme.View().Find(block) == readme.Length())
    {
        return Fail(
            vsebuild::Concat({readme_path, " does not contain the settings block of --help; paste the block from ",
                              help_path, " under \"Settings options\""})
                .View());
    }
    return 0;
}

int AssetsCurrent(StringView mint, StringView assets, StringView work)
{
    gates::ResetDirectory(work);
    const char* const kRuns[] = {"a", "b"};
    for (const char* run : kRuns)
    {
        const Text directory = vsebuild::Concat({work, "/", run});
        gates::ResetDirectory(directory.View());
        List<Text> args;
        args.Push(vsebuild::MakeText(directory.View()));
        const gates::ToolRun result = gates::RunTool(mint, args);
        if (result.code != 0)
        {
            char number[24];
            vse::FormatTo(number, sizeof(number), "%d", result.code);
            return Fail(vsebuild::Concat({"renderer_demo_mint failed (", number, "): ", result.output.View()}).View());
        }
    }
    const List<Text> minted = gates::ListNames(vsebuild::Concat({work, "/a"}).View());
    if (minted.Size() < 3)
    {
        char number[24];
        vse::FormatTo(number, sizeof(number), "%zu", minted.Size());
        return Fail(vsebuild::Concat({"renderer_demo_mint wrote ", number, " files, expected at least 3"}).View());
    }
    for (const Text& name : minted)
    {
        Text first = vsebuild::MakeText("");
        Text second = vsebuild::MakeText("");
        Text committed = vsebuild::MakeText("");
        gates::ReadTextAt(vsebuild::Concat({work, "/a/", name.View()}).View(), &first);
        gates::ReadTextAt(vsebuild::Concat({work, "/b/", name.View()}).View(), &second);
        if (first.View() != second.View())
        {
            return Fail(vsebuild::Concat(
                            {name.View(), ": two runs of renderer_demo_mint differ (the output must be deterministic)"})
                            .View());
        }
        if (!gates::ReadTextAt(vsebuild::Concat({assets, "/", name.View()}).View(), &committed) ||
            first.View() != committed.View())
        {
            return Fail(vsebuild::Concat({"assets/", name.View(),
                                          " is not what renderer_demo_mint writes; regenerate it: renderer_demo_mint "
                                          "<repo>/game/renderer_demo/assets"})
                            .View());
        }
    }
    // Nothing in assets/ may exist that the minter does not write (a stale or hand-made binary).
    for (const Text& name : gates::ListNames(assets))
    {
        bool written = false;
        for (const Text& m : minted)
        {
            written = written || m.View() == name.View();
        }
        if (!written)
        {
            return Fail(
                vsebuild::Concat({"assets/", name.View(),
                                  " is not written by renderer_demo_mint: remove it, or add it to demo_assets.cpp"})
                    .View());
        }
    }
    vse::out::Print("%zu demo assets are current\n", minted.Size());
    return 0;
}

// One run of the program under the settings check's environment: stdout (the program's path and the build line taken
// out) and stderr kept apart.
struct Run
{
    Text out = vsebuild::MakeText("");
    Text err = vsebuild::MakeText("");
    int code = -1;
};

Text ReplaceAll(StringView text, StringView from, StringView to)
{
    Text result = vsebuild::MakeText("");
    if (from.Length() == 0)
    {
        return vsebuild::MakeText(text);
    }
    usize at = 0;
    while (true)
    {
        const usize found = text.Substring(at).Find(from);
        if (found == text.Length() - at)
        {
            result.Append(text.Substring(at));
            return result;
        }
        result.Append(text.Substring(at, found));
        result.Append(to);
        at += found + from.Length();
    }
}

// `\[LogBuild\][^\n]*\n` removed: the build line carries the commit.
Text WithoutBuildLine(StringView text)
{
    Text result = vsebuild::MakeText("");
    usize at = 0;
    while (true)
    {
        const usize found = text.Substring(at).Find("[LogBuild]");
        if (found == text.Length() - at)
        {
            result.Append(text.Substring(at));
            return result;
        }
        result.Append(text.Substring(at, found));
        const usize begin = at + found;
        const usize newline = text.Substring(begin).Find("\n");
        if (newline == text.Length() - begin)
        {
            return result;  // no newline: the pattern needs one, so the rest stays
        }
        at = begin + newline + 1;
    }
}

Run Execute(StringView exe, StringView work, const List<Text>& env, const List<Text>& arguments)
{
    List<Text> variables;
    const Text xdg = vsebuild::Concat({work, "/xdg"});
#if ENGINE_PLATFORM_WINDOWS
    // Only the few variables a process needs to start; the user's settings and the crash handler's directory point into
    // the work directory.
    for (const char* name :
         {"SystemRoot", "SystemDrive", "windir", "TEMP", "TMP", "NUMBER_OF_PROCESSORS", "PROCESSOR_ARCHITECTURE"})
    {
        const char* value = vse::os::GetEnvironment(name);
        if (value != nullptr)
        {
            variables.Push(vsebuild::Concat({name, "=", value}));
        }
    }
    variables.Push(vsebuild::Concat({"APPDATA=", xdg.View()}));
    variables.Push(vsebuild::Concat({"LOCALAPPDATA=", work, "/local"}));
    const char* root = vse::os::GetEnvironment("SystemRoot");
    variables.Push(vsebuild::Concat({"PATH=", root != nullptr ? root : "", "/System32"}));
#else
    variables.Push(vsebuild::Concat({"XDG_CONFIG_HOME=", xdg.View()}));
    variables.Push(vsebuild::Concat({"HOME=", work}));
    variables.Push(vsebuild::MakeText("PATH=/usr/bin:/bin"));
#endif
    for (const Text& e : env)
    {
        variables.Push(vsebuild::MakeText(e.View()));
    }
    List<StringView> env_views;
    for (const Text& v : variables)
    {
        env_views.Push(v.View());
    }
    List<StringView> arg_views;
    for (const Text& a : arguments)
    {
        arg_views.Push(a.View());
    }
    vse::os::ProcessOptions options;
    options.program = exe;
    options.arguments = vse::Span<const StringView>(arg_views.Data(), arg_views.Size());
    options.environment = vse::Span<const StringView>(env_views.Data(), env_views.Size());
    options.replace_environment = true;
    options.stdout_to = vse::os::ProcessOutput::Pipe;
    options.stderr_to = vse::os::ProcessOutput::Pipe;
    Run run;
    vse::os::Process process;
    if (vse::os::Process::Spawn(options, &process) != vse::os::SpawnError::None)
    {
        return run;
    }
    vse::Vector<vse::u8, vse::HeapAllocator> out_bytes;
    vse::Vector<vse::u8, vse::HeapAllocator> err_bytes;
    process.CollectOutput(&out_bytes, &err_bytes);
    vse::os::ProcessExit exit;
    if (process.Wait(&exit) && !exit.signaled)
    {
        run.code = exit.code;
    }
    Text so = vsebuild::MakeText(StringView(reinterpret_cast<const char*>(out_bytes.Data()), out_bytes.Size()));
    Text se = vsebuild::MakeText(StringView(reinterpret_cast<const char*>(err_bytes.Data()), err_bytes.Size()));
#if ENGINE_PLATFORM_WINDOWS
    so = ReplaceAll(so.View(), "\r\n", "\n");
    se = ReplaceAll(se.View(), "\r\n", "\n");
    so = ReplaceAll(so.View(), ReplaceAll(exe, "/", "\\").View(), "PROGRAM");  // the native spelling of the path
#endif
    so = ReplaceAll(so.View(), exe, "PROGRAM");  // the program's path differs between machines
    run.out = WithoutBuildLine(so.View());
    run.err = vsebuild::MakeText(se.View());
    return run;
}

struct SettingsCheck
{
    StringView kind;
    StringView exe;
    StringView work;
    List<Text> arguments;
    List<Text> env;
    StringView golden;
    StringView expect;
    StringView expect_code;
    StringView expect_listing;
    bool has_user_file = false;
    StringView user_file;
    StringView app;
};

Text CodeText(int code)
{
    char number[24];
    vse::FormatTo(number, sizeof(number), "%d", code);
    return vsebuild::MakeText(number);
}

int SettingsCli(const SettingsCheck& c)
{
    gates::ResetDirectory(c.work);
    gates::ResetDirectory(vsebuild::Concat({c.work, "/xdg"}).View());
    if (c.kind == "golden")
    {
        const Run run = Execute(c.exe, c.work, c.env, c.arguments);
        if (run.code != 0)
        {
            return Fail(vsebuild::Concat({"exit code ", CodeText(run.code).View(), ": ", run.err.View()}).View());
        }
        const Text expected = gates::ReadOrDie(c.golden);
        if (run.out.View() != expected.View())
        {
            gates::WriteOrDie(vsebuild::Concat({c.work, "/actual.txt"}).View(), run.out.View());
            return Fail(vsebuild::Concat({"the output differs from ", c.golden, " (see ", c.work,
                                          "/actual.txt; regenerate the golden if the change is intended)"})
                            .View());
        }
        return 0;
    }
    if (c.kind == "regex")
    {
        if (c.has_user_file)  // a user settings file written before the run: where the program looks for it
        {
#if ENGINE_PLATFORM_MACOS
            const Text user_dir = vsebuild::Concat({c.work, "/Library/Application Support/", c.app});
#else
            const Text user_dir = vsebuild::Concat({c.work, "/xdg/", c.app});
#endif
            gates::ResetDirectory(user_dir.View());
            gates::WriteOrDie(vsebuild::Concat({user_dir.View(), "/settings.cfg"}).View(), c.user_file);
        }
        const Run run = Execute(c.exe, c.work, c.env, c.arguments);
        if (c.expect_code.Length() > 0 && CodeText(run.code).View() != c.expect_code)
        {
            return Fail(vsebuild::Concat({"exit code ", CodeText(run.code).View(), ", expected ", c.expect_code, ": ",
                                          run.err.View()})
                            .View());
        }
        const Text all = vsebuild::Concat({run.out.View(), "\n", run.err.View()});
        if (!Matches(c.expect, all.View()))
        {
            return Fail(vsebuild::Concat({"the output does not match [", c.expect, "]:\n", all.View()}).View());
        }
        return 0;
    }
    if (c.kind == "reproduce")
    {
        // Run once with settings given on the command line and save them; run again reading only the saved file: the
        // listing must show the same values, now from the file.
        const Text saved_path = vsebuild::Concat({c.work, "/saved.cfg"});
        List<Text> args;
        for (const Text& a : c.arguments)
        {
            args.Push(vsebuild::MakeText(a.View()));
        }
        args.Push(vsebuild::Concat({"--save-settings=", saved_path.View()}));
        const Run first = Execute(c.exe, c.work, c.env, args);
        if (first.code != 0 || !gates::PathExists(saved_path.View()))
        {
            return Fail(
                vsebuild::Concat({"--save-settings failed (", CodeText(first.code).View(), "): ", first.err.View()})
                    .View());
        }
        const Text saved = gates::ReadOrDie(saved_path.View());
        if (!Matches(c.expect, saved.View()))
        {
            return Fail(vsebuild::Concat({"the saved file does not match [", c.expect, "]:\n", saved.View()}).View());
        }
        List<Text> again;
        again.Push(vsebuild::MakeText("--settings"));
        again.Push(vsebuild::MakeText(saved_path.View()));
        again.Push(vsebuild::MakeText("--list-settings"));
        const Run second = Execute(c.exe, c.work, c.env, again);
        if (second.code != 0 || !Matches(c.expect_listing, second.out.View()))
        {
            return Fail(vsebuild::Concat({"the listing of the saved file does not match [", c.expect_listing, "]:\n",
                                          second.out.View()})
                            .View());
        }
        return 0;
    }
    return Usage("--kind is golden, regex or reproduce");
}

}  // namespace

int main(int argc, char** argv)
{
    static const vse::os::CommandLineOption options[] = {
        {"mode", true},        {"help", true},           {"readme", true},    {"mint", true},
        {"assets", true},      {"work", true},           {"kind", true},      {"exe", true},
        {"arg", true, true},   {"env", true, true},      {"golden", true},    {"expect", true},
        {"expect-code", true}, {"expect-listing", true}, {"user-file", true}, {"app", true}};
    const vse::os::CommandLine<vse::HeapAllocator> line(vse::HeapAllocator::Default(), argc, argv,
                                                        vse::Span<const vse::os::CommandLineOption>(options, 16));
    StringView mode;
    if (!line.Ok() || line.ArgCount() != 0 || !line.TryGetOption("mode", mode))
    {
        return Usage(line.Ok() ? StringView("--mode is required, and nothing else") : line.Error());
    }
    StringView a;
    StringView b;
    StringView c;
    if (mode == "readme_current")
    {
        if (!line.TryGetOption("help", a) || !line.TryGetOption("readme", b))
        {
            return Usage("--help and --readme are required");
        }
        return ReadmeCurrent(a, b);
    }
    if (mode == "assets_current")
    {
        if (!line.TryGetOption("mint", a) || !line.TryGetOption("assets", b) || !line.TryGetOption("work", c))
        {
            return Usage("--mint, --assets and --work are required");
        }
        return AssetsCurrent(a, b, c);
    }
    if (mode == "settings_cli")
    {
        SettingsCheck check;
        if (!line.TryGetOption("kind", check.kind) || !line.TryGetOption("exe", check.exe) ||
            !line.TryGetOption("work", check.work))
        {
            return Usage("--kind, --exe and --work are required");
        }
        for (usize i = 0; i < line.OptionCount("arg"); ++i)
        {
            check.arguments.Push(vsebuild::MakeText(line.OptionAt("arg", i)));
        }
        for (usize i = 0; i < line.OptionCount("env"); ++i)
        {
            check.env.Push(vsebuild::MakeText(line.OptionAt("env", i)));
        }
        line.TryGetOption("golden", check.golden);
        line.TryGetOption("expect", check.expect);
        line.TryGetOption("expect-code", check.expect_code);
        line.TryGetOption("expect-listing", check.expect_listing);
        check.has_user_file = line.TryGetOption("user-file", check.user_file);
        line.TryGetOption("app", check.app);
        return SettingsCli(check);
    }
    return Usage("--mode is readme_current, assets_current or settings_cli");
}
