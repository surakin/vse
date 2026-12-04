// settings_fixtures_check: the settings schema fixture check (Phase 11 Day 136). A C++ program since Phase 29 Day 528
// (it was check.cmake, run with cmake -P; the two gave the same report on the tree and on every fixture before the
// script was deleted).
//
//   settings_fixtures_check --root <tree>
//
// For every `SetSchemaVersion("<section>", N)` under engine/ and game/ (the real schemas), the fixture files
// `<section>_v<k>.cfg` for k = 1 .. N-1 must exist in tests/settings/fixtures/ and be listed in SCHEMAS.txt, and the
// test source named for each in SCHEMAS.txt must load it (the name as a string in its code). A new schema version
// without its predecessor's fixture and a migration test fails the build.
//
// Exit status: 0 clean; 1 problems; 2 a file could not be read; 64 wrong arguments.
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

bool IsSectionChar(char c)
{
    return (c >= 'a' && c <= 'z') || IsDigit(c) || c == '_' || c == '.';
}

struct Call
{
    Text section = vsebuild::MakeText("");
    usize version = 0;
};

// The calls of `text` written `SetSchemaVersion("<section>", N)` (the script's MATCHALL of
// `SetSchemaVersion\("[a-z0-9_.]+", *[0-9]+\)`), and how many times `SetSchemaVersion(` appears at all.
void FindCalls(StringView text, List<Call>* calls, usize* all)
{
    static const StringView kName = "SetSchemaVersion(";
    usize i = 0;
    while (i < text.Length())
    {
        const usize found = text.Substring(i).Find(kName);
        if (found == text.Length() - i)
        {
            return;
        }
        const usize at = i + found;
        ++*all;
        usize k = at + kName.Length();
        i = at + kName.Length();
        if (k >= text.Length() || text[k] != '"')
        {
            continue;
        }
        ++k;
        const usize section_start = k;
        while (k < text.Length() && IsSectionChar(text[k]))
        {
            ++k;
        }
        if (k == section_start || k + 1 >= text.Length() || text[k] != '"' || text[k + 1] != ',')
        {
            continue;
        }
        const usize section_end = k;
        k += 2;
        while (k < text.Length() && text[k] == ' ')
        {
            ++k;
        }
        const usize digits_start = k;
        usize version = 0;
        while (k < text.Length() && IsDigit(text[k]))
        {
            version = version * 10 + static_cast<usize>(text[k] - '0');
            ++k;
        }
        if (k == digits_start || k >= text.Length() || text[k] != ')')
        {
            continue;
        }
        Call call;
        call.section = vsebuild::MakeText(text.Substring(section_start, section_end - section_start));
        call.version = version;
        calls->Push(vse::Move(call));
        i = k + 1;
    }
}

// Whether `pattern` (where `.` is any character, as in the script's regular expression) matches `text` at `at`.
bool MatchesAt(StringView text, usize at, StringView pattern)
{
    if (at + pattern.Length() > text.Length())
    {
        return false;
    }
    for (usize i = 0; i < pattern.Length(); ++i)
    {
        if (pattern[i] != '.' && pattern[i] != text[at + i])
        {
            return false;
        }
    }
    return true;
}

// The script's `(^|\n)<name> <section> <k> ([^ \t\r\n]+)` on the text of SCHEMAS.txt: the test source of the first
// line that matches (`.` in the name and the section is any character), or false.
bool FindListed(StringView schemas, StringView name, StringView section, StringView k, Text* test_path)
{
    const Text pattern = vsebuild::Concat({name, " ", section, " ", k, " "});
    for (usize p = 0; p < schemas.Length(); ++p)
    {
        if (p != 0 && schemas[p - 1] != '\n')
        {
            continue;
        }
        if (!MatchesAt(schemas, p, pattern.View()))
        {
            continue;
        }
        usize start = p + pattern.Length();
        usize end = start;
        while (end < schemas.Length() && schemas[end] != ' ' && schemas[end] != '\t' && schemas[end] != '\r' &&
               schemas[end] != '\n')
        {
            ++end;
        }
        if (end > start)
        {
            *test_path = vsebuild::MakeText(schemas.Substring(start, end - start));
            return true;
        }
    }
    return false;
}

// `text` with the lines that are only a comment (`[ \t]*//` first) emptied, as the script's replacement of
// `(^|\n)[ \t]*//[^\n]*` by a newline.
Text WithoutCommentLines(StringView text)
{
    Text out = vsebuild::MakeText("");
    usize i = 0;
    while (i < text.Length())
    {
        usize end = text.Substring(i).IndexOf('\n') + i;
        const StringView line = text.Substring(i, end - i);
        usize k = 0;
        while (k < line.Length() && (line[k] == ' ' || line[k] == '\t'))
        {
            ++k;
        }
        if (!line.Substring(k).StartsWith("//"))
        {
            out.Append(line);
        }
        if (end < text.Length())
        {
            out.Append('\n');
        }
        i = end + 1;
    }
    return out;
}

}  // namespace

int main(int argc, char** argv)
{
    gates::GateArguments args;
    int status = 0;
    if (!gates::ParseGateArguments("settings_fixtures_check", argc, argv, &args, &status))
    {
        return status;
    }
    gates::Report report;
    const Text fixtures_dir = vsebuild::Concat({args.root_text.View(), "/tests/settings/fixtures"});
    Text schemas = vsebuild::MakeText("");
    if (!gates::ReadText(args.root, "tests/settings/fixtures/SCHEMAS.txt", &schemas))
    {
        vse::out::PrintError("settings_fixtures_check: cannot read %s/SCHEMAS.txt\n", fixtures_dir.CStr());
        return 2;
    }

    static const StringView kExtensions[] = {".cpp", ".h"};
    List<Text> files;
    if (!gates::ListSources(args.root, "engine;game", kExtensions, 2, &files))
    {
        vse::out::PrintError("settings_fixtures_check: cannot read the tree under %s\n", args.root_text.CStr());
        return 2;
    }
    List<Call> found;
    for (const Text& file : files)
    {
        const StringView f = file.View();
        Text text = vsebuild::MakeText("");
        if (!gates::ReadText(args.root, f, &text))
        {
            vse::out::PrintError("settings_fixtures_check: cannot read %s\n", file.CStr());
            return 2;
        }
        List<Call> calls;
        usize all = 0;
        FindCalls(text.View(), &calls, &all);
        const bool registry = f.EndsWith("settings/registry.h") || f.EndsWith("settings/registry.cpp");
        if (all > calls.Size() && !registry)
        {
            report.Problem(vsebuild::Concat({args.root_text.View(), "/", f,
                                             ": SetSchemaVersion must be called with a literal section and version "
                                             "(SetSchemaVersion(\"renderer\", 3)) so this check can see it"})
                               .View());
        }
        for (Call& call : calls)
        {
            bool seen = false;
            for (const Call& other : found)
            {
                seen = seen || (other.version == call.version && other.section.View() == call.section.View());
            }
            if (!seen)
            {
                found.Push(vse::Move(call));
            }
        }
    }
    for (const Call& entry : found)
    {
        if (entry.version < 2)
        {
            continue;
        }
        const StringView section = entry.section.View();
        char version_text[24];
        vse::FormatTo(version_text, sizeof(version_text), "%zu", entry.version);
        for (usize k = 1; k < entry.version; ++k)
        {
            char k_text[24];
            vse::FormatTo(k_text, sizeof(k_text), "%zu", k);
            const Text name = vsebuild::Concat({section, "_v", k_text, ".cfg"});
            if (!vse::io::Exists(args.root.Join("tests/settings/fixtures").Join(name.View())))
            {
                report.Problem(vsebuild::Concat({"schema ", section, " is at version ", version_text, ": the fixture ",
                                                 name.View(), " (the file format of schema ", k_text,
                                                 ") is missing in tests/settings/fixtures"})
                                   .View());
            }
            Text test_path = vsebuild::MakeText("");
            if (!FindListed(schemas.View(), name.View(), section, k_text, &test_path))
            {
                report.Problem(
                    vsebuild::Concat({name.View(), " is not listed in tests/settings/fixtures/SCHEMAS.txt as `",
                                      name.View(), " ", section, " ", k_text, " <test source>`"})
                        .View());
            }
            else if (!vse::io::Exists(args.root.Join(test_path.View())))
            {
                report.Problem(vsebuild::Concat({name.View(), ": the test source ", test_path.View(),
                                                 " named in SCHEMAS.txt does not exist"})
                                   .View());
            }
            else
            {
                Text test_text = vsebuild::MakeText("");
                if (!gates::ReadText(args.root, test_path.View(), &test_text))
                {
                    vse::out::PrintError("settings_fixtures_check: cannot read %s\n", test_path.CStr());
                    return 2;
                }
                const Text code = WithoutCommentLines(test_text.View());
                const Text quoted = vsebuild::Concat({"\"", name.View(), "\""});
                if (code.View().Find(quoted.View()) == code.Length())
                {
                    report.Problem(vsebuild::Concat({test_path.View(), " does not load the fixture ", name.View(),
                                                     " (the name must appear as a string in its code)"})
                                       .View());
                }
            }
        }
    }
    if (report.Count() > 0)
    {
        vse::out::PrintError("settings_fixtures: %zu problem(s)\n", report.Count());
        return 1;
    }
    vse::out::Print("settings_fixtures: %zu schema(s) checked\n", found.Size());
    return 0;
}
