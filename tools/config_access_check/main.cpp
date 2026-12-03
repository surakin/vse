// config_access_check: the configuration access gate (Phase 11 Day 139). A C++ program since Phase 29 Day 527 (it was
// check.cmake, run with cmake -P; the two gave the same report on the tree and on every fixture before the script was
// deleted).
//
//   config_access_check --root <tree> [--allowlist <file>] [--dirs "engine;game"]
//
// Anything a user can configure is a setting registered with settings::Registry and read through Setting<T> or
// Settings: code under engine/ and game/ may not call `getenv`, read the Windows registry or parse a `--flag` of its
// own. A file may only do so if it is in the allow list (`path|reason`) with a reason (code that runs before any
// Settings can exist, such as the window host reading ENGINE_WINDOW_BACKEND, the death-test child protocol, and a
// demo's launch-only options). Comments are ignored. A stale allow-list entry (it no longer exempts anything) fails the
// gate, so the list only shrinks.
//
// Exit status: 0 clean; 1 problems; 2 a file or directory could not be read; 64 wrong arguments.
#include "gate_support.h"

#include "cstr/format.h"
#include "log/output.h"
#include "os/command_line.h"

namespace
{

using gates::List;
using gates::StringView;
using gates::Text;
using vse::usize;

const char* const kEnvNames[] = {
    "getenv",
    "secure_getenv",
    "GetEnvironment",
    "GetEnvironmentVariableW",
    "GetEnvironmentVariableA",
    "_wgetenv",
    "_dupenv_s",
    "_wdupenv_s",
    "getenv_s",
    "_wgetenv_s",
    "GetCommandLineW",
    "GetCommandLineA",
    "CommandLineToArgvW",
};

const char* const kRegNames[] = {
    "RegGetValue",    "RegGetValueA",    "RegGetValueW",    "RegQueryValueEx", "RegQueryValueExA", "RegQueryValueExW",
    "RegSetValueEx",  "RegSetValueExA",  "RegSetValueExW",  "RegOpenKeyEx",    "RegOpenKeyExA",    "RegOpenKeyExW",
    "RegCreateKeyEx", "RegCreateKeyExA", "RegCreateKeyExW", "RegEnumValue",    "RegEnumValueA",    "RegEnumValueW",
    "SHGetValue",     "SHGetValueA",     "SHGetValueW",     "SHRegGetValue",   "SHRegGetValueA",   "SHRegGetValueW",
};

// `"--[a-z]`: a quote, two dashes and a lowercase letter (the start of a `--flag` string).
bool HasFlag(StringView code)
{
    for (usize i = 0; i + 3 < code.Length(); ++i)
    {
        if (code[i] == '"' && code[i + 1] == '-' && code[i + 2] == '-' && code[i + 3] >= 'a' && code[i + 3] <= 'z')
        {
            return true;
        }
    }
    return false;
}

bool Hit(StringView code)
{
    static const char* const kStd[] = {"std::"};
    return gates::HasCall(code, kEnvNames, sizeof(kEnvNames) / sizeof(kEnvNames[0]), ".>", kStd, 1) || HasFlag(code) ||
           gates::HasCall(code, kRegNames, sizeof(kRegNames) / sizeof(kRegNames[0]), "", nullptr, 0);
}

int Usage(StringView detail)
{
    vse::out::PrintError(
        "config_access_check: %.*s\nusage: config_access_check --root <tree> [--allowlist <file>] [--dirs <list>]\n",
        static_cast<int>(detail.Length()), detail.Data());
    return 64;
}

}  // namespace

int main(int argc, char** argv)
{
    static const vse::os::CommandLineOption options[] = {{"root", true}, {"allowlist", true}, {"dirs", true}};
    const vse::os::CommandLine<vse::HeapAllocator> line(vse::HeapAllocator::Default(), argc, argv,
                                                        vse::Span<const vse::os::CommandLineOption>(options, 3));
    StringView root_text;
    if (!line.Ok() || line.ArgCount() != 0 || !line.TryGetOption("root", root_text))
    {
        return Usage(line.Ok() ? StringView("--root is required, and nothing else") : line.Error());
    }
    vse::io::Path root;
    if (!vse::io::Path::Parse(root_text, vse::io::NativePathStyle(), &root))
    {
        return Usage("--root is not a path");
    }
    StringView allowlist_path;
    Text default_allowlist = vsebuild::MakeText("");
    if (!line.TryGetOption("allowlist", allowlist_path))
    {
        default_allowlist = vsebuild::Concat({root_text, "/tools/config_access_check/allowlist.txt"});
        allowlist_path = default_allowlist.View();
    }
    StringView dirs;
    if (!line.TryGetOption("dirs", dirs))
    {
        dirs = "engine;game";
    }
    gates::Report report;
    gates::AllowList allow;
    allow.Load(allowlist_path, &report);

    static const StringView kExtensions[] = {".h", ".cpp", ".cc", ".mm"};
    List<Text> files;
    if (!gates::ListSources(root, dirs, kExtensions, 4, &files))
    {
        vse::out::PrintError("config_access_check: cannot read the tree under %s\n", root_text.Data());
        return 2;
    }
    usize scanned = 0;
    for (const Text& file : files)
    {
        const StringView f = file.View();
        if (f.Find("/generated/") != f.Length())
        {
            continue;
        }
        ++scanned;
        const int entry = allow.Find(f);
        Text whole = vsebuild::MakeText("");
        if (!gates::ReadText(root, f, &whole))
        {
            vse::out::PrintError("config_access_check: cannot read %s\n", file.CStr());
            return 2;
        }
        List<StringView> lines;
        gates::Lines(whole.View(), &lines);
        gates::CodeLines stripper;
        gates::CodeOptions code_options;
        code_options.line_comment_after_strings = true;
        for (usize n = 0; n < lines.Size(); ++n)
        {
            const StringView l = lines[n];
            Text code = vsebuild::MakeText("");
            if (!stripper.Next(l, code_options, &code))
            {
                continue;
            }
            if (!(Hit(code.View())))
            {
                continue;
            }
            if (entry >= 0)
            {
                allow.entries[static_cast<usize>(entry)].used = true;
                continue;
            }
            char number[24];
            vse::FormatTo(number, sizeof(number), "%zu", n + 1);
            report.Problem(
                vsebuild::Concat(
                    {f, ":", number,
                     ": configuration read outside the settings system (getenv or a --flag); register a setting and read it through settings::Setting or settings::Settings, or add the file to tools/config_access_check/allowlist.txt with a reason: ",
                     gates::Strip(l)})
                    .View());
        }
    }
    for (const gates::AllowList::Entry& e : allow.entries)
    {
        if (!e.used)
        {
            report.Problem(vsebuild::Concat(
                               {allow.Path(), ": stale entry ", e.path.View(),
                                ": nothing in it reads configuration outside the settings system any more; remove it"})
                               .View());
        }
    }
    if (report.Count() > 0)
    {
        vse::out::PrintError("config_access_check: %zu problem(s)\n", report.Count());
        return 1;
    }
    vse::out::Print("config_access_check: %zu files clean\n", scanned);
    return 0;
}
