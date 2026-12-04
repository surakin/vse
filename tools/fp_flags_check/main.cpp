// fp_flags_check: the floating-point flag check (Phase 29 Day 529; it was tests/physics/fp_flags_check.cmake over the
// configure-time function of cmake/EngineFpCheck.cmake). The physics step is deterministic only while the compiler
// neither contracts a * b + c to a fused multiply-add nor reassociates
// (docs/superpowers/specs/2026-11-16-physics-design.md, section 3): a command that turns either back on is a problem.
//
//   fp_flags_check --fixtures <dir> [--compile-commands <file>]
//   fp_flags_check --compile-commands <file>
//
// With `--fixtures` the check is tried on planted flags (the table below) and on two small compile databases (a clean
// one and one with `-ffast-math`); with `--compile-commands` it reads a build tree's compile_commands.json and fails on
// any command that carries a forbidden flag (a missing file is a note, not a failure: the tree wrote none).
//
// Forbidden: -ffast-math, -Ofast, -funsafe-math-optimizations, -fassociative-math, -freciprocal-math,
// -ffinite-math-only, -fno-signed-zeros, -ffp-contract=fast and =on, -mrecip, /fp:fast, /fp:contract and /fp:except-
// (the last two only widen what the compiler may do), -fp-model=fast.
//
// Exit status: 0 clean; 1 a forbidden flag (or the check itself is wrong); 64 wrong arguments.
#include "tool_test.h"

#include "log/output.h"
#include "os/command_line.h"

namespace
{

using gates::List;
using gates::StringView;
using gates::Text;
using vse::usize;

const char* const kForbidden[] = {"-ffast-math",
                                  "-Ofast",
                                  "-funsafe-math-optimizations",
                                  "-fassociative-math",
                                  "-freciprocal-math",
                                  "-ffinite-math-only",
                                  "-fno-signed-zeros",
                                  "-ffp-contract=fast",
                                  "-ffp-contract=on",
                                  "-mrecip",
                                  "/fp:fast",
                                  "/fp:contract",
                                  "/fp:except-",
                                  "-fp-model=fast"};

// The first forbidden flag in a list of words, or an empty view.
StringView ForbiddenIn(const List<StringView>& words)
{
    for (const StringView w : words)
    {
        for (const char* bad : kForbidden)
        {
            if (w == bad)
            {
                return StringView(bad);
            }
        }
    }
    return StringView();
}

// The words of a command line: split at blanks (a quote keeps its blanks together).
void Words(StringView text, List<StringView>* out)
{
    usize i = 0;
    while (i < text.Length())
    {
        while (i < text.Length() && (text[i] == ' ' || text[i] == '\t' || text[i] == '\n'))
        {
            ++i;
        }
        const usize start = i;
        char quote = 0;
        while (i < text.Length() && (quote != 0 || (text[i] != ' ' && text[i] != '\t' && text[i] != '\n')))
        {
            if (quote == 0 && (text[i] == '"' || text[i] == '\''))
            {
                quote = text[i];
            }
            else if (text[i] == quote)
            {
                quote = 0;
            }
            ++i;
        }
        if (i > start)
        {
            out->Push(text.Substring(start, i - start));
        }
    }
}

// The JSON strings of a file, unescaped (`\"`, `\\`, `\/`, `\n`, `\t`; `\uXXXX` stays as it is).
void JsonStrings(StringView text, List<Text>* out)
{
    for (usize i = 0; i < text.Length(); ++i)
    {
        if (text[i] != '"')
        {
            continue;
        }
        Text value = vsebuild::MakeText("");
        ++i;
        while (i < text.Length() && text[i] != '"')
        {
            if (text[i] == '\\' && i + 1 < text.Length())
            {
                ++i;
                const char c = text[i];
                value.Append(c == 'n' ? '\n' : c == 't' ? '\t' : c);
            }
            else
            {
                value.Append(text[i]);
            }
            ++i;
        }
        out->Push(vse::Move(value));
    }
}

// The forbidden flag one entry of a compile database holds in its command or arguments, or an empty text. The entry
// that builds the control of the contraction probe (`-DFP_PROBE_NAME=ProbeControl`) allows contraction on purpose, to
// show the probe can see it.
Text EntryProblem(StringView entry)
{
    List<Text> strings;
    JsonStrings(entry, &strings);
    Text found = vsebuild::MakeText("");
    for (const Text& s : strings)
    {
        List<StringView> words;
        Words(s.View(), &words);
        for (const StringView w : words)
        {
            if (w == "-DFP_PROBE_NAME=ProbeControl")
            {
                return vsebuild::MakeText("");
            }
        }
        const StringView bad = ForbiddenIn(words);
        if (bad.Length() > 0 && found.Length() == 0)
        {
            found = vsebuild::MakeText(bad);
        }
    }
    return found;
}

// The forbidden flag a compile database holds in any entry, or an empty text. The entries are the objects `{...}` of
// the file.
Text DatabaseProblem(StringView json)
{
    usize depth = 0;
    usize begin = 0;
    bool in_string = false;
    for (usize i = 0; i < json.Length(); ++i)
    {
        const char c = json[i];
        if (in_string)
        {
            if (c == '\\')
            {
                ++i;
            }
            else if (c == '"')
            {
                in_string = false;
            }
            continue;
        }
        if (c == '"')
        {
            in_string = true;
        }
        else if (c == '{')
        {
            if (depth++ == 0)
            {
                begin = i;
            }
        }
        else if (c == '}' && depth > 0 && --depth == 0)
        {
            const Text bad = EntryProblem(json.Substring(begin, i - begin + 1));
            if (bad.Length() > 0)
            {
                return vsebuild::MakeText(bad.View());
            }
        }
    }
    return vsebuild::MakeText("");
}

StringView ProblemOf(StringView flags)
{
    List<StringView> words;
    Words(flags, &words);
    return ForbiddenIn(words);
}

void ExpectProblem(StringView flags, StringView expected)
{
    const StringView found = ProblemOf(flags);
    if (found != expected)
    {
        gates::Die(vsebuild::Concat({"the check of \"", flags, "\" gave \"", found, "\", expected \"", expected, "\""})
                       .View());
    }
}

int Usage(StringView detail)
{
    vse::out::PrintError("fp_flags_check: %.*s\nusage: fp_flags_check [--fixtures <dir>] [--compile-commands <file>]\n",
                         static_cast<int>(detail.Length()), detail.Data());
    return 64;
}

}  // namespace

int main(int argc, char** argv)
{
    static const vse::os::CommandLineOption options[] = {{"fixtures", true}, {"compile-commands", true}};
    const vse::os::CommandLine<vse::HeapAllocator> line(vse::HeapAllocator::Default(), argc, argv,
                                                        vse::Span<const vse::os::CommandLineOption>(options, 2));
    StringView fixtures;
    StringView database;
    if (!line.Ok() || line.ArgCount() != 0)
    {
        return Usage(line.Ok() ? StringView("no positional arguments") : line.Error());
    }
    line.TryGetOption("fixtures", fixtures);
    line.TryGetOption("compile-commands", database);
    if (fixtures.Length() == 0 && database.Length() == 0)
    {
        return Usage("--fixtures or --compile-commands is required");
    }
    if (fixtures.Length() > 0)
    {
        ExpectProblem("", "");
        ExpectProblem("-O2 -g -Wall", "");
        ExpectProblem("-O3 -march=native", "");
        ExpectProblem("-ffp-contract=off -fno-fast-math", "");
        ExpectProblem("/fp:precise /O2", "");
        ExpectProblem("-O2 -ffast-math", "-ffast-math");
        ExpectProblem("-Ofast", "-Ofast");
        ExpectProblem("-O2 -funsafe-math-optimizations -g", "-funsafe-math-optimizations");
        ExpectProblem("-ffp-contract=fast", "-ffp-contract=fast");
        ExpectProblem("-ffp-contract=on", "-ffp-contract=on");
        ExpectProblem("/O2 /fp:fast", "/fp:fast");
        ExpectProblem("-freciprocal-math", "-freciprocal-math");
        ExpectProblem("-fno-signed-zeros", "-fno-signed-zeros");
        // A compile database with a fast-math flag in a command or in an argument list is refused; a clean one is
        // accepted.
        const Text clean = gates::ReadOrDie(vsebuild::Concat({fixtures, "/compile_commands_clean.json"}).View());
        if (DatabaseProblem(clean.View()).Length() != 0)
        {
            gates::Die("the clean compile database was refused");
        }
        const Text planted = gates::ReadOrDie(vsebuild::Concat({fixtures, "/compile_commands_fast_math.json"}).View());
        const Text found = DatabaseProblem(planted.View());
        if (found.View() != "-ffast-math")
        {
            gates::Die(
                vsebuild::Concat({"the planted compile database gave \"", found.View(), "\", expected \"-ffast-math\""})
                    .View());
        }
        vse::out::Print("the floating-point flag check refuses planted flags and accepts clean ones\n");
    }
    if (database.Length() > 0)
    {
        if (!gates::PathExists(database))
        {
            vse::out::Print("note: %.*s does not exist: no compile commands checked\n",
                            static_cast<int>(database.Length()), database.Data());
            return 0;
        }
        const Text json = gates::ReadOrDie(database);
        const Text bad = DatabaseProblem(json.View());
        if (bad.Length() > 0)
        {
            vse::out::PrintError(
                "error: %.*s contains %s: the physics step must be bit-identical on every machine, and this "
                "flag lets the compiler change floating-point results (docs/superpowers/specs/"
                "2026-11-16-physics-design.md, section 3). Remove it.\n",
                static_cast<int>(database.Length()), database.Data(), bad.CStr());
            return 1;
        }
        vse::out::Print("fp_flags_check: no forbidden flag in %.*s\n", static_cast<int>(database.Length()),
                        database.Data());
    }
    return 0;
}
