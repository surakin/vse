// docs_phase_check: the documentation phase gate. A C++ program since Phase 29 Day 528 (it was check.cmake, run with
// cmake -P; the two gave the same report on the tree and on every fixture before the script was deleted).
//
//   docs_phase_check --root <tree>
//
// The published documentation never names the project's development phases or days: they only guided the work (plans/,
// STATUS.md and KNOWN-ISSUES.md keep them). Checked: the pages under docs/guide/, docs/tutorials/ and docs/reference/,
// docs/DOC-CONVENTIONS.md, README.md, and the doc comments (`///`, `///<`, `//!`) of the headers under engine/, game/,
// tools/ and include/ (docs/reference/ is generated from them). A reference is `Phase N`, `Phases N`, `Day N` or
// `Days N` (the word and a number), or the word `Phase` or `Day` ending a line (a wrapped reference).
//
// Exit status: 0 clean; 1 problems; 2 a file or directory could not be read; 64 wrong arguments.
#include "gate_support.h"

#include "cstr/format.h"
#include "io/directory.h"
#include "log/output.h"

namespace
{

using gates::List;
using gates::StringView;
using gates::Text;
using vse::usize;

bool IsDigit(char c)
{
    return c >= '0' && c <= '9';
}

// `(^|[^A-Za-z0-9_])(Phases?|Days?) [0-9]+|(^|[^A-Za-z0-9_])(Phases?|Days?)[ \t]*$`
bool HasReference(StringView s)
{
    static const char* const kWords[] = {"Phase", "Day"};
    for (usize i = 0; i < s.Length(); ++i)
    {
        if (i > 0 && gates::IsIdentifierChar(s[i - 1]))
        {
            continue;
        }
        for (const char* word : kWords)
        {
            StringView rest = s.Substring(i);
            if (!rest.StartsWith(word))
            {
                continue;
            }
            usize k = i + StringView(word).Length();
            if (k < s.Length() && s[k] == 's')
            {
                ++k;
            }
            if (k + 1 < s.Length() && s[k] == ' ' && IsDigit(s[k + 1]))
            {
                return true;
            }
            usize end = k;
            while (end < s.Length() && (s[end] == ' ' || s[end] == '\t'))
            {
                ++end;
            }
            if (end == s.Length())
            {
                return true;
            }
        }
    }
    return false;
}

}  // namespace

int main(int argc, char** argv)
{
    gates::GateArguments args;
    int status = 0;
    if (!gates::ParseGateArguments("docs_phase_check", argc, argv, &args, &status))
    {
        return status;
    }
    gates::Report report;

    static const StringView kPageExtensions[] = {".md", ".txt"};
    List<Text> pages;
    if (!gates::ListSources(args.root, "docs/guide;docs/tutorials;docs/reference", kPageExtensions, 2, &pages))
    {
        vse::out::PrintError("docs_phase_check: cannot read the tree under %s\n", args.root_text.CStr());
        return 2;
    }
    static const char* const kSingles[] = {"docs/DOC-CONVENTIONS.md", "README.md"};
    for (const char* single : kSingles)
    {
        if (vse::io::Exists(args.root.Join(single)))
        {
            pages.Push(vsebuild::MakeText(single));
        }
    }
    static const StringView kHeaderExtensions[] = {".h", ".hpp"};
    List<Text> headers;
    if (!gates::ListSources(args.root, "engine;game;tools;include", kHeaderExtensions, 2, &headers))
    {
        vse::out::PrintError("docs_phase_check: cannot read the tree under %s\n", args.root_text.CStr());
        return 2;
    }

    usize scanned = 0;
    for (int pass = 0; pass < 2; ++pass)
    {
        for (const Text& file : pass == 0 ? pages : headers)
        {
            const StringView f = file.View();
            if (f.Find("/fixtures/") != f.Length())
            {
                continue;
            }
            if (pass == 1 && (f.Find("/generated/") != f.Length() || f.StartsWith("third_party/")))
            {
                continue;
            }
            ++scanned;
            Text whole = vsebuild::MakeText("");
            if (!gates::ReadText(args.root, f, &whole))
            {
                vse::out::PrintError("docs_phase_check: cannot read %s\n", file.CStr());
                return 2;
            }
            List<StringView> lines;
            gates::Lines(whole.View(), &lines);
            for (usize n = 0; n < lines.Size(); ++n)
            {
                const StringView l = lines[n];
                bool hit = false;
                if (pass == 0)
                {
                    hit = HasReference(l);
                }
                else
                {
                    // The comment is what follows the first `//`, and it must be a doc comment (`///` or `//!`).
                    const usize at = l.Find("//");
                    if (at != l.Length())
                    {
                        const StringView comment = l.Substring(at);
                        hit = comment.Length() >= 3 && (comment[2] == '/' || comment[2] == '!') &&
                              HasReference(comment);
                    }
                }
                if (hit)
                {
                    char number[24];
                    vse::FormatTo(number, sizeof(number), "%zu", n + 1);
                    report.Problem(vsebuild::Concat({f, ":", number,
                                                     pass == 0 ? ": names a development phase or day"
                                                               : ": doc comment names a development phase or day"})
                                       .View());
                }
            }
        }
    }
    if (report.Count() > 0)
    {
        vse::out::PrintError("docs_phase_check: %zu problem(s) in %zu files\n", report.Count(), scanned);
        return 1;
    }
    vse::out::Print("docs_phase_check: %zu files clean\n", scanned);
    return 0;
}
