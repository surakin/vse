#include "name_boundary.h"

#include "cstr/format.h"
#include "log/output.h"
#include "os/command_line.h"

namespace gates
{
namespace
{

bool IsBlankChar(char c)
{
    return c == ' ' || c == '\t';
}

bool HasSourceExtension(StringView name)
{
    static const char* const kEnds[] = {".h", ".hpp", ".cpp", ".cc", ".inl", ".mm", ".c"};
    for (const char* e : kEnds)
    {
        if (name.EndsWith(e))
        {
            return true;
        }
    }
    return false;
}

// `^[ \t]*#[ \t]*(include|import)[ \t]*[<"]([^>"]*/)?(header)[>"]`: the text up to the first `>` or `"` after the
// opening one is the name, and the part after its last `/` is the header's file name.
bool IncludesHeader(StringView l, const NameBoundary& gate)
{
    usize i = 0;
    while (i < l.Length() && IsBlankChar(l[i]))
    {
        ++i;
    }
    if (i >= l.Length() || l[i] != '#')
    {
        return false;
    }
    ++i;
    while (i < l.Length() && IsBlankChar(l[i]))
    {
        ++i;
    }
    const StringView rest = l.Substring(i);
    if (rest.StartsWith("include"))
    {
        i += 7;
    }
    else if (rest.StartsWith("import"))
    {
        i += 6;
    }
    else
    {
        return false;
    }
    while (i < l.Length() && IsBlankChar(l[i]))
    {
        ++i;
    }
    if (i >= l.Length() || (l[i] != '<' && l[i] != '"'))
    {
        return false;
    }
    ++i;
    usize end = i;
    while (end < l.Length() && l[end] != '>' && l[end] != '"')
    {
        ++end;
    }
    if (end >= l.Length())
    {
        return false;
    }
    StringView name = l.Substring(i, end - i);
    for (usize k = name.Length(); k > 0; --k)
    {
        if (name[k - 1] == '/')
        {
            name = name.Substring(k);
            break;
        }
    }
    return gate.is_header(name);
}

// Calls `fn` with each maximal run of identifier characters of `code`; true when one answers true.
bool AnyToken(StringView code, bool (*fn)(StringView))
{
    usize i = 0;
    while (i < code.Length())
    {
        if (!IsIdentifierChar(code[i]))
        {
            ++i;
            continue;
        }
        usize end = i;
        while (end < code.Length() && IsIdentifierChar(code[end]))
        {
            ++end;
        }
        if (fn(code.Substring(i, end - i)))
        {
            return true;
        }
        i = end;
    }
    return false;
}

int Usage(const NameBoundary& gate, StringView detail)
{
    vse::out::PrintError("%s: %.*s\nusage: %s --root <tree> [--allowlist <file>]\n", gate.gate,
                         static_cast<int>(detail.Length()), detail.Data(), gate.gate);
    return 64;
}

}  // namespace

int RunNameBoundary(const NameBoundary& gate, int argc, char** argv)
{
    static const vse::os::CommandLineOption options[] = {{"root", true}, {"allowlist", true}};
    const vse::os::CommandLine<vse::HeapAllocator> line(vse::HeapAllocator::Default(), argc, argv,
                                                        vse::Span<const vse::os::CommandLineOption>(options, 2));
    StringView root_text;
    if (!line.Ok() || line.ArgCount() != 0 || !line.TryGetOption("root", root_text))
    {
        return Usage(gate, line.Ok() ? StringView("--root is required, and nothing else") : line.Error());
    }
    vse::io::Path root;
    if (!vse::io::Path::Parse(root_text, vse::io::NativePathStyle(), &root))
    {
        return Usage(gate, "--root is not a path");
    }
    StringView allowlist_path;
    Text default_allowlist = vsebuild::MakeText("");
    if (!line.TryGetOption("allowlist", allowlist_path))
    {
        default_allowlist = vsebuild::Concat({root_text, "/tools/", gate.gate, "/allowlist.txt"});
        allowlist_path = default_allowlist.View();
    }
    Report report;
    AllowList allow;
    allow.Load(allowlist_path, &report);

    static const StringView kExtensions[] = {".h", ".hpp", ".cpp", ".cc", ".inl", ".mm", ".c", "CMakeLists.txt"};
    List<Text> files;
    if (!ListSources(root, "engine;game;tools;tests", kExtensions, 8, &files))
    {
        vse::out::PrintError("%s: cannot read the tree under %s\n", gate.gate, root_text.Data());
        return 2;
    }
    usize scanned = 0;
    for (const Text& file : files)
    {
        const StringView f = file.View();
        StringView base = f;
        const usize slash = f.LastIndexOf('/');
        if (slash != f.Length())
        {
            base = f.Substring(slash + 1);
        }
        const bool is_cmake = base == "CMakeLists.txt";
        if (!is_cmake && !HasSourceExtension(base))
        {
            continue;  // `xCMakeLists.txt` is not the file the pattern names
        }
        if (f.Find("/fixtures/") != f.Length() || f.Find("/generated/") != f.Length())
        {
            continue;  // data for the tools' own tests
        }
        if (gate.is_home(f))
        {
            continue;  // the one place the library is named
        }
        ++scanned;
        const int entry = allow.Find(f);
        if (is_cmake && gate.is_cmake_home(f))
        {
            continue;  // the module's own CMake file links the library's target
        }
        Text whole = vsebuild::MakeText("");
        if (!ReadText(root, f, &whole))
        {
            vse::out::PrintError("%s: cannot read %s\n", gate.gate, file.CStr());
            return 2;
        }
        List<StringView> lines;
        Lines(whole.View(), &lines);
        CodeLines stripper;
        bool in_link = false;
        for (usize n = 0; n < lines.Size(); ++n)
        {
            const StringView l = lines[n];
            bool hit = false;
            if (is_cmake)
            {
                StringView code = l;
                const usize hash = code.IndexOf('#');
                if (hash != code.Length())
                {
                    code = code.Substring(0, hash);
                }
                if (code.Find("link_libraries") != code.Length())
                {
                    in_link = true;  // a link statement may span lines: look at each until its closing parenthesis
                }
                if (in_link && AnyToken(code, gate.is_target))
                {
                    hit = true;
                }
                if (in_link && code.IndexOf(')') != code.Length())
                {
                    in_link = false;
                }
            }
            else
            {
                const bool had_include = IncludesHeader(l, gate);
                CodeOptions code_options;
                code_options.strip_strings = true;
                Text code = vsebuild::MakeText("");
                if (!stripper.Next(l, code_options, &code))
                {
                    continue;
                }
                hit = had_include || AnyToken(code.View(), gate.is_name);
            }
            if (!hit)
            {
                continue;
            }
            if (entry >= 0)
            {
                allow.entries[static_cast<usize>(entry)].used = true;
                continue;
            }
            // The script put the line through `<SEMI>`, `<LB>` and `<RB>` tags and back; a line that held one of them
            // reads differently.
            Text shown = ReplaceAll(ReplaceAll(ReplaceAll(l, "<LB>", "[").View(), "<RB>", "]").View(), "<SEMI>", ";");
            char number[24];
            vse::FormatTo(number, sizeof(number), "%zu", n + 1);
            report.Problem(vsebuild::Concat({f, ":", number, ": ", gate.problem, Strip(shown.View())}).View());
        }
    }
    for (const AllowList::Entry& e : allow.entries)
    {
        if (!e.used)
        {
            report.Problem(vsebuild::Concat({allow.Path(), ": stale entry ", e.path.View(), ": ", gate.stale}).View());
        }
    }
    if (report.Count() > 0)
    {
        vse::out::PrintError("%s: %zu problem(s)\n", gate.gate, report.Count());
        return 1;
    }
    vse::out::Print("%s: %zu files clean\n", gate.gate, scanned);
    return 0;
}

}  // namespace gates
