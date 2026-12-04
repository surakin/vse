// backend_lists_check: the backend list gates (Phase 29 Day 529; they were tests/debug/check_backend_lists.cmake and
// tests/audio/check_audio_backend_lists.cmake, run with cmake -P).
//
//   backend_lists_check --kind debug --root <tree>
//   backend_lists_check --kind audio|io|net|settings --root <tree> [--backend-file <file>]
//   backend_lists_check --kind window --root <tree> [--backend-file <file>]
//   backend_lists_check --kind lifecycle --root <tree>
//
// Every function whose doc comment carries a `/// - Backend:` label must have a `### ` section (its name in backticks
// on the heading) in the BACKEND.md of each platform, so the checklists of the other platforms cannot fall behind the
// headers; the reverse holds too: a heading that names a function must name one that carries the label. `debug` reads
// the headers under engine/foundation (the file layer and the settings system have lists of their own) and the Windows
// and macOS lists under engine/foundation/os; `audio`, `io`, `net` and `settings` read the headers of one directory
// (engine/audio, engine/foundation/io, engine/net, engine/foundation/settings) and its BACKEND.md; `window` checks that
// every directory under engine/platform has a section in engine/platform/BACKEND.md and the reverse; `lifecycle` checks
// the device lifecycle functions of the RHI interfaces against engine/rhi/BACKEND-LIFECYCLE.md.
//
// Exit status: 0 clean; 1 problems; 2 a file could not be read; 64 wrong arguments.
#include "gate_support.h"

#include "cstr/format.h"
#include "io/directory.h"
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

// The names the `### ` headings of a checklist put in backticks (`[A-Za-z_][A-Za-z0-9_]*`).
void ListedNames(StringView text, List<Text>* listed)
{
    List<StringView> lines;
    gates::Lines(text, &lines);
    for (const StringView line : lines)
    {
        if (!line.StartsWith("### "))
        {
            continue;
        }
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
            listed->Push(vsebuild::MakeText(line.Substring(i + 1, end - i - 1)));
            i = end + 1;
        }
    }
}

// Every directory under engine/platform has a section in BACKEND.md, and every section names such a directory.
int CheckWindow(StringView root_text, StringView backend_file)
{
    List<Text> dirs;
    vse::Vector<vse::io::DirectoryItem> items;
    vse::io::Path platform;
    if (vse::io::Path::Parse(vsebuild::Concat({root_text, "/engine/platform"}).View(), vse::io::NativePathStyle(),
                             &platform) &&
        vse::io::ListDirectory(platform, true, &items).Ok())
    {
        for (const vse::io::DirectoryItem& item : items)
        {
            if (item.type == vse::io::FileType::Directory)
            {
                dirs.Push(vsebuild::MakeText(item.name.View()));
            }
        }
    }
    gates::Report report;
    usize problems = 0;
    if (dirs.Size() == 0)
    {
        report.Problem(
            vsebuild::Concat({"no platform directories found under ", root_text, "/engine/platform"}).View());
        ++problems;
    }
    const Text file = backend_file.Length() > 0 ? vsebuild::MakeText(backend_file)
                                                : vsebuild::Concat({root_text, "/engine/platform/BACKEND.md"});
    Text text = vsebuild::MakeText("");
    if (!gates::ReadTextAt(file.View(), &text))
    {
        vse::out::PrintError("error: missing %s\n", file.CStr());
        return 1;
    }
    List<Text> listed;
    ListedNames(text.View(), &listed);
    for (const Text& bare : listed)
    {
        if (!Contains(dirs, bare.View()))
        {
            report.Problem(vsebuild::Concat({"BACKEND.md has a section for `", bare.View(),
                                             "`, which is not a directory under engine/platform"})
                               .View());
            ++problems;
        }
    }
    for (const Text& name : dirs)
    {
        if (!Contains(listed, name.View()))
        {
            report.Problem(
                vsebuild::Concat({"engine/platform/", name.View(), " has no ### section in BACKEND.md"}).View());
            ++problems;
        }
    }
    if (problems > 0)
    {
        vse::out::PrintError("window_backend_lists: %zu problem(s)\n", problems);
        return 1;
    }
    vse::out::Print("window_backend_lists: %zu platform directories listed\n", dirs.Size());
    return 0;
}

// The device lifecycle functions of the RHI interfaces (the list below, in step with them) against
// BACKEND-LIFECYCLE.md.
int CheckLifecycle(StringView root_text)
{
    static const char* const kRequired[] = {"Quiesce",      "Resources",         "InFrame",           "Epoch",
                                            "Adapter",      "RecreateSurface",   "InjectDeviceLoss",  "WaitIdle",
                                            "DeviceLost",   "Reconfigure",       "ActualPresentMode", "GetColorSpace",
                                            "Capabilities", "EnumerateAdapters", "CreateDevice"};
    Text all = vsebuild::MakeText("");
    for (const char* header : {"device.h", "swapchain.h", "adapter.h", "rhi.h"})
    {
        Text one_header = vsebuild::MakeText("");
        if (!gates::ReadTextAt(vsebuild::Concat({root_text, "/engine/rhi/", header}).View(), &one_header))
        {
            vse::out::PrintError("backend_lists_check: cannot read engine/rhi/%s\n", header);
            return 2;
        }
        all.Append(one_header.View());
        all.Append('\n');
    }
    Text list_text = vsebuild::MakeText("");
    if (!gates::ReadTextAt(vsebuild::Concat({root_text, "/engine/rhi/BACKEND-LIFECYCLE.md"}).View(), &list_text))
    {
        vse::out::PrintError("backend_lists_check: cannot read engine/rhi/BACKEND-LIFECYCLE.md\n");
        return 2;
    }
    List<Text> listed;
    ListedNames(list_text.View(), &listed);
    gates::Report report;
    usize problems = 0;
    for (const char* fn : kRequired)
    {
        // `[ \t:]Name\(` somewhere in the interface headers.
        bool declared = false;
        const StringView name(fn);
        for (usize at = all.View().Find(name); at != all.Length() && !declared;)
        {
            const bool before = at > 0 &&
                                (all.View()[at - 1] == ' ' || all.View()[at - 1] == '\t' || all.View()[at - 1] == ':');
            declared = before && at + name.Length() < all.Length() && all.View()[at + name.Length()] == '(';
            const usize next = all.View().Substring(at + 1).Find(name);
            at = next == all.Length() - at - 1 ? all.Length() : at + 1 + next;
        }
        if (!declared)
        {
            report.Problem(
                vsebuild::Concat({"the interface headers no longer declare ", name, ": update the gate's list"})
                    .View());
            ++problems;
        }
        if (!Contains(listed, name))
        {
            report.Problem(
                vsebuild::Concat({"engine/rhi/BACKEND-LIFECYCLE.md has no ### section for `", name, "`"}).View());
            ++problems;
        }
    }
    for (const Text& n : listed)
    {
        bool required = false;
        for (const char* fn : kRequired)
        {
            required = required || n.View() == fn;
        }
        if (!required)
        {
            report.Problem(
                vsebuild::Concat({"engine/rhi/BACKEND-LIFECYCLE.md has a section for `", n.View(),
                                  "`, which the gate does not require (add it to the list or remove the section)"})
                    .View());
            ++problems;
        }
    }
    if (problems > 0)
    {
        vse::out::PrintError("%zu problem(s) with the lifecycle checklist\n", problems);
        return 1;
    }
    vse::out::Print("all %zu lifecycle functions are listed\n", sizeof(kRequired) / sizeof(kRequired[0]));
    return 0;
}

int Usage(StringView detail)
{
    vse::out::PrintError(
        "backend_lists_check: %.*s\nusage: backend_lists_check --kind debug|audio|io|net|settings|window|lifecycle --root <tree> [--backend-file <file>]\n",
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
    if (!line.Ok() || line.ArgCount() != 0 || !line.TryGetOption("kind", kind) || !line.TryGetOption("root", root_text))
    {
        return Usage(line.Ok() ? StringView("--kind and --root are required") : line.Error());
    }
    // The kinds that read the headers of one directory.
    struct Directory
    {
        const char* kind;
        const char* dir;
    };
    static const Directory kDirectories[] = {{"audio", "engine/audio"},
                                             {"io", "engine/foundation/io"},
                                             {"net", "engine/net"},
                                             {"settings", "engine/foundation/settings"}};
    const Directory* one = nullptr;
    for (const Directory& d : kDirectories)
    {
        if (kind == d.kind)
        {
            one = &d;
        }
    }
    if (one == nullptr && kind != "debug" && kind != "window" && kind != "lifecycle")
    {
        return Usage("--kind is debug, audio, io, net, settings, window or lifecycle");
    }
    vse::io::Path root;
    if (!vse::io::Path::Parse(root_text, vse::io::NativePathStyle(), &root))
    {
        return Usage("--root is not a path");
    }
    StringView backend_file;
    line.TryGetOption("backend-file", backend_file);
    if (kind == "window")
    {
        return CheckWindow(root_text, backend_file);
    }
    if (kind == "lifecycle")
    {
        return CheckLifecycle(root_text);
    }

    static const StringView kExtensions[] = {".h"};
    List<Text> headers;
    if (!gates::ListSources(root, one != nullptr ? one->dir : "engine/foundation", kExtensions, 1, &headers))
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
        const usize prefix = one != nullptr ? StringView(one->dir).Length() + 1 : 0;
        if (one != nullptr ? h.Substring(prefix).IndexOf('/') != h.Length() - prefix
                           : (h.StartsWith("engine/foundation/io/") || h.StartsWith("engine/foundation/settings/")))
        {
            continue;  // the file layer and the settings system have lists of their own; the others read one directory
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
        report.Problem(one != nullptr ? vsebuild::Concat({"no Backend: labels found under ", root_text, "/", one->dir,
                                                          "; the labels have been lost"})
                                            .View()
                                      : "no Backend: labels found under the tree; the labels have been lost");
        ++problems;
    }

    if (one != nullptr)
    {
        const Text file = backend_file.Length() > 0 ? vsebuild::MakeText(backend_file)
                                                    : vsebuild::Concat({root_text, "/", one->dir, "/BACKEND.md"});
        Text text = vsebuild::MakeText("");
        if (!gates::ReadTextAt(file.View(), &text))
        {
            vse::out::PrintError("error: missing %s\n", file.CStr());
            return 1;
        }
        CheckList(text.View(), "", vsebuild::Concat({"any ", one->kind, " header"}).View(), labeled, &report,
                  &problems);
        if (problems > 0)
        {
            vse::out::PrintError("%s_backend_lists: %zu problem(s)\n", one->kind, problems);
            return 1;
        }
        vse::out::Print("%s_backend_lists: %zu functions listed\n", one->kind, labeled.Size());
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
