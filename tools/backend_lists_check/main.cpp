// backend_lists_check: the backend list gates (Phase 29 Day 529; they were tests/debug/check_backend_lists.cmake and
// tests/audio/check_audio_backend_lists.cmake, run with cmake -P).
//
//   backend_lists_check --kind debug --root <tree>
//   backend_lists_check --kind audio --root <tree> [--backend-file <file>]
//
// Every function whose doc comment carries a `/// - Backend:` label must have a `### ` section (its name in backticks
// on the heading) in the BACKEND.md of each platform, so the checklists of the other platforms cannot fall behind the
// headers; the reverse holds too: a heading that names a function must name one that carries the label. `debug` reads
// the headers under engine/foundation (the file layer and the settings system have lists of their own) and the Windows
// and macOS lists under engine/foundation/os; `audio` reads engine/audio/*.h and engine/audio/BACKEND.md.
//
// Exit status: 0 clean; 1 problems; 2 a file could not be read; 64 wrong arguments.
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

bool IsBlank(char c)
{
    return c == ' ' || c == '\t';
}

bool StartsIdentifier(char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
}

// `^[ \t]*/// - Backend:`
bool IsBackendLabel(StringView line)
{
    usize i = 0;
    while (i < line.Length() && IsBlank(line[i]))
    {
        ++i;
    }
    return line.Substring(i).StartsWith("/// - Backend:");
}

// `^[ \t]*///`
bool IsDocLine(StringView line)
{
    usize i = 0;
    while (i < line.Length() && IsBlank(line[i]))
    {
        ++i;
    }
    return line.Substring(i).StartsWith("///");
}

// `([A-Za-z_][A-Za-z0-9_]*)[ \t]*\(`: the identifier before the first `(` that has one.
bool DeclaredName(StringView line, StringView* name)
{
    for (usize open = 0; open < line.Length(); ++open)
    {
        if (line[open] != '(')
        {
            continue;
        }
        usize end = open;
        while (end > 0 && IsBlank(line[end - 1]))
        {
            --end;
        }
        usize begin = end;
        while (begin > 0 && gates::IsIdentifierChar(line[begin - 1]))
        {
            --begin;
        }
        while (begin < end && !StartsIdentifier(line[begin]))
        {
            ++begin;  // a name cannot start with a digit: the match starts at the first letter
        }
        if (begin < end)
        {
            *name = line.Substring(begin, end - begin);
            return true;
        }
    }
    return false;
}

bool Contains(const List<Text>& names, StringView name)
{
    for (const Text& n : names)
    {
        if (n.View() == name)
        {
            return true;
        }
    }
    return false;
}

// The functions with a Backend: label in a header; a label not followed by a declaration is a problem.
void CollectLabels(StringView file, StringView content, List<Text>* labeled, gates::Report* report, usize* problems)
{
    List<StringView> lines;
    gates::Lines(content, &lines);
    bool waiting = false;
    for (const StringView line : lines)
    {
        if (IsBackendLabel(line))
        {
            waiting = true;
            continue;
        }
        if (!waiting || IsDocLine(line))
        {
            continue;
        }
        StringView name;
        if (DeclaredName(line, &name))
        {
            if (!Contains(*labeled, name))
            {
                labeled->Push(vsebuild::MakeText(name));
            }
        }
        else
        {
            report->Problem(
                vsebuild::Concat({file, ": a Backend: label is not followed by a function declaration: ", line})
                    .View());
            ++*problems;
        }
        waiting = false;
    }
}

// Checks one checklist against the labeled functions; `who` is the text before each message ("windows: " or "").
void CheckList(StringView text, StringView who, StringView heading_why, const List<Text>& labeled,
               gates::Report* report, usize* problems)
{
    List<StringView> lines;
    gates::Lines(text, &lines);
    List<Text> listed;
    for (const StringView line : lines)
    {
        if (!line.StartsWith("### "))
        {
            continue;
        }
        // The backticked names: `[A-Za-z_][A-Za-z0-9_]*` between backticks.
        for (usize i = 0; i < line.Length();)
        {
            if (line[i] != '`' || i + 1 >= line.Length() || !StartsIdentifier(line[i + 1]))
            {
                ++i;
                continue;
            }
            usize end = i + 1;
            while (end < line.Length() && gates::IsIdentifierChar(line[end]))
            {
                ++end;
            }
            if (end >= line.Length() || line[end] != '`')
            {
                ++i;
                continue;
            }
            const StringView bare = line.Substring(i + 1, end - i - 1);
            listed.Push(vsebuild::MakeText(bare));
            if (!Contains(labeled, bare))
            {
                report->Problem(vsebuild::Concat({who, "BACKEND.md lists `", bare, "`, which has no Backend: label in ",
                                                  heading_why})
                                    .View());
                ++*problems;
            }
            i = end + 1;
        }
    }
    for (const Text& name : labeled)
    {
        if (!Contains(listed, name.View()))
        {
            const bool audio = who.Length() == 0;
            report->Problem(
                audio ? vsebuild::Concat(
                            {name.View(), " carries a Backend: label but BACKEND.md has no ### section for it"})
                            .View()
                      : vsebuild::Concat({who, "BACKEND.md has no section heading for `", name.View(),
                                          "`, which carries a Backend: label"})
                            .View());
            ++*problems;
        }
    }
}

int Usage(StringView detail)
{
    vse::out::PrintError(
        "backend_lists_check: %.*s\nusage: backend_lists_check --kind debug|audio --root <tree> [--backend-file <file>]\n",
        static_cast<int>(detail.Length()), detail.Data());
    return 64;
}

}  // namespace

int main(int argc, char** argv)
{
    static const vse::os::CommandLineOption options[] = {{"kind", true}, {"root", true}, {"backend-file", true}};
    const vse::os::CommandLine<vse::HeapAllocator> line(vse::HeapAllocator::Default(), argc, argv,
                                                        vse::Span<const vse::os::CommandLineOption>(options, 3));
    StringView kind;
    StringView root_text;
    if (!line.Ok() || line.ArgCount() != 0 || !line.TryGetOption("kind", kind) ||
        !line.TryGetOption("root", root_text) || (kind != "debug" && kind != "audio"))
    {
        return Usage(line.Ok() ? StringView("--kind debug|audio and --root are required") : line.Error());
    }
    const bool audio = kind == "audio";
    vse::io::Path root;
    if (!vse::io::Path::Parse(root_text, vse::io::NativePathStyle(), &root))
    {
        return Usage("--root is not a path");
    }
    StringView backend_file;
    line.TryGetOption("backend-file", backend_file);

    static const StringView kExtensions[] = {".h"};
    List<Text> headers;
    if (!gates::ListSources(root, audio ? "engine/audio" : "engine/foundation", kExtensions, 1, &headers))
    {
        vse::out::PrintError("backend_lists_check: cannot read the tree under %s\n", root_text.Data());
        return 2;
    }
    gates::Report report;
    usize problems = 0;
    List<Text> labeled;
    for (const Text& header : headers)
    {
        const StringView h = header.View();
        if (audio ? h.Substring(13).IndexOf('/') != h.Length() - 13
                  : (h.StartsWith("engine/foundation/io/") || h.StartsWith("engine/foundation/settings/")))
        {
            continue;  // the file layer and the settings system have lists of their own; audio reads one directory
        }
        Text content = vsebuild::MakeText("");
        if (!gates::ReadText(root, h, &content))
        {
            vse::out::PrintError("backend_lists_check: cannot read %s\n", header.CStr());
            return 2;
        }
        CollectLabels(h, content.View(), &labeled, &report, &problems);
    }
    if (labeled.Size() == 0)
    {
        report.Problem(audio ? "no Backend: labels found under engine/audio; the labels have been lost"
                             : "no Backend: labels found under the tree; the labels have been lost");
        ++problems;
    }

    if (audio)
    {
        const Text file = backend_file.Length() > 0 ? vsebuild::MakeText(backend_file)
                                                    : vsebuild::Concat({root_text, "/engine/audio/BACKEND.md"});
        Text text = vsebuild::MakeText("");
        if (!gates::ReadTextAt(file.View(), &text))
        {
            vse::out::PrintError("error: missing %s\n", file.CStr());
            return 1;
        }
        CheckList(text.View(), "", "any audio header", labeled, &report, &problems);
        if (problems > 0)
        {
            vse::out::PrintError("audio_backend_lists: %zu problem(s)\n", problems);
            return 1;
        }
        vse::out::Print("audio_backend_lists: %zu functions listed\n", labeled.Size());
        return 0;
    }

    static const char* const kPlatforms[] = {"windows", "macos"};
    for (const char* platform : kPlatforms)
    {
        const Text file = vsebuild::Concat({root_text, "/engine/foundation/os/", platform, "/debug/BACKEND.md"});
        Text text = vsebuild::MakeText("");
        if (!gates::ReadTextAt(file.View(), &text))
        {
            report.Problem(vsebuild::Concat({"missing ", file.View()}).View());
            ++problems;
            continue;
        }
        CheckList(text.View(), vsebuild::Concat({platform, ": "}).View(), "any header", labeled, &report, &problems);
    }
    if (problems > 0)
    {
        vse::out::PrintError("debug_backend_lists: %zu problem(s)\n", problems);
        return 1;
    }
    vse::out::Print("debug_backend_lists: %zu labeled function(s) listed for Windows and macOS\n", labeled.Size());
    return 0;
}
