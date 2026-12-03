// cmdline_access_check: the command-line access gate (out of plan, 2026-11-14). A C++ program since Phase 29 Day 527
// (it was check.cmake, run with cmake -P; the two gave the same report on the tree and on every fixture before the
// script was deleted).
//
//   cmdline_access_check --root <tree> [--allowlist <file>] [--dirs "engine;game;tools;tests"]
//
// A program reads its command line through os::CommandLine (engine/foundation/os/command_line.h), which knows `--name`,
// `--name=value`,
// `--name value` for the options a program declares, unknown options and missing values: code under engine/, game/,
// tools/ and tests/ may not index `argv` itself. Passing `argc, argv` on to os::CommandLine, to the settings system or
// to StartProgramDebugging is not indexing. A file may only index it if it is in the allow list (`path|reason`) with a
// reason. Comments are ignored. A stale allow-list entry fails the gate.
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

// `argv[i]`, `argv[1]`, `argv[argc - 1]` (an index); `argv[]` in a declaration of an array is not one. Not after an
// identifier character, `.` or `>`.
bool IndexesArgv(StringView code)
{
    for (usize t = 0; t + 4 < code.Length(); ++t)
    {
        if (t > 0 && (gates::IsIdentifierChar(code[t - 1]) || code[t - 1] == '.' || code[t - 1] == '>'))
        {
            continue;
        }
        if (!code.Substring(t).StartsWith("argv"))
        {
            continue;
        }
        usize i = t + 4;
        while (i < code.Length() && (code[i] == ' ' || code[i] == '\t'))
        {
            ++i;
        }
        if (i >= code.Length() || code[i] != '[')
        {
            continue;
        }
        ++i;
        while (i < code.Length() && (code[i] == ' ' || code[i] == '\t'))
        {
            ++i;
        }
        // The scripts turned `[`, `]` and `;` into `<LB>`, `<RB>` and `<SEMI>`: what follows the bracket is not a
        // blank, a bracket, `;` or `<`.
        if (i < code.Length() && code[i] != ']' && code[i] != '[' && code[i] != ';' && code[i] != '<')
        {
            return true;
        }
    }
    return false;
}

int Usage(StringView detail)
{
    vse::out::PrintError(
        "cmdline_access_check: %.*s\nusage: cmdline_access_check --root <tree> [--allowlist <file>] [--dirs <list>]\n",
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
        default_allowlist = vsebuild::Concat({root_text, "/tools/cmdline_access_check/allowlist.txt"});
        allowlist_path = default_allowlist.View();
    }
    StringView dirs;
    if (!line.TryGetOption("dirs", dirs))
    {
        dirs = "engine;game;tools;tests";
    }
    gates::Report report;
    gates::AllowList allow;
    allow.Load(allowlist_path, &report);

    static const StringView kExtensions[] = {".h", ".cpp", ".cc", ".mm"};
    List<Text> files;
    if (!gates::ListSources(root, dirs, kExtensions, 4, &files))
    {
        vse::out::PrintError("cmdline_access_check: cannot read the tree under %s\n", root_text.Data());
        return 2;
    }
    usize scanned = 0;
    for (const Text& file : files)
    {
        const StringView f = file.View();
        if (f.Find("/generated/") != f.Length() || f.Find("/fixtures/") != f.Length())
        {
            continue;
        }
        ++scanned;
        const int entry = allow.Find(f);
        Text whole = vsebuild::MakeText("");
        if (!gates::ReadText(root, f, &whole))
        {
            vse::out::PrintError("cmdline_access_check: cannot read %s\n", file.CStr());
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
            if (l.Length() > 1500)
            {
                continue;  // data (a table, a generated array), not code that reads arguments
            }
            Text code = vsebuild::MakeText("");
            if (!stripper.Next(l, code_options, &code))
            {
                continue;
            }
            if (!(IndexesArgv(code.View())))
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
                     ": argv is indexed outside os::CommandLine; read the command line with os::CommandLine (declare the options of the program), or add the file to tools/cmdline_access_check/allowlist.txt with a reason: ",
                     gates::Strip(l)})
                    .View());
        }
    }
    for (const gates::AllowList::Entry& e : allow.entries)
    {
        if (!e.used)
        {
            report.Problem(vsebuild::Concat({allow.Path(), ": stale entry ", e.path.View(),
                                             ": nothing in it indexes argv any more; remove it"})
                               .View());
        }
    }
    if (report.Count() > 0)
    {
        vse::out::PrintError("cmdline_access_check: %zu problem(s)\n", report.Count());
        return 1;
    }
    vse::out::Print("cmdline_access_check: %zu files clean\n", scanned);
    return 0;
}
