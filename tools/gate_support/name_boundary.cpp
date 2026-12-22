#include "name_boundary.h"

#include "buildfile/build_file.h"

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

}  // namespace

bool ListBoundaryFiles(const vse::io::Path& root, List<Text>* files)
{
    static const StringView kExtensions[] = {".h", ".hpp", ".cpp", ".cc", ".inl", ".mm", ".c", "build.conf"};
    List<Text> listed;
    if (!ListSources(root, "engine;game;demos;benches;tools;tests", kExtensions, 8, &listed))
    {
        return false;
    }
    for (Text& file : listed)
    {
        const StringView f = file.View();
        StringView base = f;
        const usize slash = f.LastIndexOf('/');
        if (slash != f.Length())
        {
            base = f.Substring(slash + 1);
        }
        if (base != "build.conf" && !HasSourceExtension(base))
        {
            continue;  // `xbuild.conf` is not the file the pattern names
        }
        if (f.Find("/fixtures/") != f.Length() || f.Find("/generated/") != f.Length())
        {
            continue;  // data for the tools' own tests
        }
        files->Push(vse::Move(file));
    }
    return true;
}

int RunNameBoundary(const NameBoundary& gate, int argc, char** argv)
{
    GateArguments args;
    int status = 0;
    if (!ParseGateArguments(gate.gate, argc, argv, &args, &status))
    {
        return status;
    }
    const vse::io::Path& root = args.root;
    Report report;
    AllowList allow;
    allow.Load(args.allowlist.View(), &report);

    List<Text> files;
    if (!ListBoundaryFiles(root, &files))
    {
        vse::out::PrintError("%s: cannot read the tree under %s\n", gate.gate, args.root_text.CStr());
        return 2;
    }
    usize scanned = 0;
    for (const Text& file : files)
    {
        const StringView f = file.View();
        const bool is_build_file = f.EndsWith("build.conf");
        if (gate.is_home(f))
        {
            continue;  // the one place the library is named
        }
        ++scanned;
        const int entry = allow.Find(f);
        if (is_build_file && gate.is_build_home(f))
        {
            continue;  // the module's own build file links the library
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
        List<vse::u32> link_lines;  // the lines of a build file that link the library
        if (is_build_file)
        {
            vsebuild::BuildFile build;
            List<vsebuild::BuildFileProblem> problems;  // the build tool reports them
            vsebuild::ParseBuildFile(f, whole.View(), &build, &problems);
            List<vsebuild::BuildLink> links;
            vsebuild::BuildLinks(build, &links);
            for (const vsebuild::BuildLink& link : links)
            {
                if (gate.is_target(link.name.View()))
                {
                    link_lines.Push(link.line);
                }
            }
        }
        for (usize n = 0; n < lines.Size(); ++n)
        {
            const StringView l = lines[n];
            bool hit = false;
            if (is_build_file)
            {
                for (const vse::u32 at : link_lines)
                {
                    hit = hit || at == n + 1;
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
