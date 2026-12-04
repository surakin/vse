// database_sql_check: the SQL text gate (Phase 19 Day 252). A C++ program since Phase 29 Day 528 (it was check.cmake,
// run with cmake -P; the two gave the same report on the tree and on every fixture before the script was deleted).
//
//   database_sql_check --root <tree> [--allowlist <file>]
//
// SQL reaches the database interface only as a `SqlText`, which a literal converts to at compile time.
// `SqlText::Unchecked` is the one way to build one from run-time text (a backend building a savepoint statement from a
// validated name), so it may be named only under a path in the allow list (`path-prefix|reason`); tests/ may use it
// freely. Comments and string literals are exempt. A stale allow-list entry (it exempts nothing) fails.
//
// Exit status: 0 clean; 1 problems; 2 a file or directory could not be read; 64 wrong arguments.
#include "gate_support.h"

#include "cstr/format.h"
#include "log/output.h"

namespace
{

using gates::List;
using gates::StringView;
using gates::Text;
using vse::usize;

bool IsBlankChar(char c)
{
    return c == ' ' || c == '\t';
}

// The script's `"[^"]*"` replaced by `""`: each closed pair, left to right; a quote with no partner stays.
Text StripPairs(StringView s)
{
    Text out = vsebuild::MakeText("");
    for (usize i = 0; i < s.Length();)
    {
        if (s[i] == '"')
        {
            usize j = i + 1;
            while (j < s.Length() && s[j] != '"')
            {
                ++j;
            }
            if (j < s.Length())
            {
                out.Append("\"\"");
                i = j + 1;
                continue;
            }
        }
        out.Append(s[i]);
        ++i;
    }
    return out;
}

// `(^|[^A-Za-z0-9_])Unchecked[ \t]*\(`
bool CallsUnchecked(StringView code)
{
    usize at = 0;
    while (true)
    {
        const usize found = code.Substring(at).Find("Unchecked");
        if (found == code.Length() - at)
        {
            return false;
        }
        const usize start = at + found;
        const usize end = start + 9;
        const bool before_ok = start == 0 || !gates::IsIdentifierChar(code[start - 1]);
        usize k = end;
        while (k < code.Length() && IsBlankChar(code[k]))
        {
            ++k;
        }
        if (before_ok && k < code.Length() && code[k] == '(')
        {
            return true;
        }
        at = start + 1;
    }
}

}  // namespace

int main(int argc, char** argv)
{
    gates::GateArguments args;
    int status = 0;
    if (!gates::ParseGateArguments("database_sql_check", argc, argv, &args, &status))
    {
        return status;
    }
    gates::Report report;
    gates::AllowList allow;
    allow.Load(args.allowlist.View(), &report);

    static const StringView kExtensions[] = {".h", ".hpp", ".cpp", ".inl", ".cc", ".mm"};
    List<Text> files;
    if (!gates::ListSources(args.root, "engine;game;tools", kExtensions, 6, &files))
    {
        vse::out::PrintError("database_sql_check: cannot read the tree under %s\n", args.root_text.CStr());
        return 2;
    }
    for (const Text& file : files)
    {
        const StringView f = file.View();
        if (f.StartsWith("tools/database_sql_check/"))
        {
            continue;
        }
        Text whole = vsebuild::MakeText("");
        if (!gates::ReadText(args.root, f, &whole))
        {
            vse::out::PrintError("database_sql_check: cannot read %s\n", file.CStr());
            return 2;
        }
        List<StringView> lines;
        gates::Lines(whole.View(), &lines);
        for (usize n = 0; n < lines.Size(); ++n)
        {
            // The script read the line with `;`, `[` and `]` tagged, and printed it so.
            const Text line = gates::TagText(lines[n]);
            StringView code = line.View();
            const usize slashes = code.Find("//");
            if (slashes != code.Length())
            {
                code = code.Substring(0, slashes);
            }
            const Text stripped = StripPairs(code);
            if (!CallsUnchecked(stripped.View()))
            {
                continue;
            }
            bool allowed = false;
            for (gates::AllowList::Entry& e : allow.entries)
            {
                if (f.StartsWith(e.path.View()))
                {
                    allowed = true;
                    e.used = true;
                }
            }
            if (!allowed)
            {
                char number[24];
                vse::FormatTo(number, sizeof(number), "%zu", n + 1);
                report.Problem(
                    vsebuild::Concat({f, ":", number, ": SqlText::Unchecked outside the allow list: ", line.View()})
                        .View());
            }
        }
    }
    for (const gates::AllowList::Entry& e : allow.entries)
    {
        bool used = false;
        for (const gates::AllowList::Entry& other : allow.entries)
        {
            used = used || (other.used && other.path.View() == e.path.View());
        }
        if (!used)
        {
            report.Problem(vsebuild::Concat({"stale entry ", e.path.View(), " in ", allow.Path(),
                                             ": nothing under it uses SqlText::Unchecked"})
                               .View());
        }
    }
    if (report.Count() > 0)
    {
        vse::out::PrintError("database_sql_check: %zu problem(s)\n", report.Count());
        return 1;
    }
    vse::out::Print("database_sql_check: ok\n");
    return 0;
}
