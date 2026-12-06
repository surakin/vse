// engine_library_check: the checks of the C API and the shared library that were CMake scripts under
// tests/engine_library (Phase 29 Day 529): the ABI snapshot, its update, the shared option, the coverage of the C table
// by engine.h, the tutorial page against its program, and the compile of the header for iOS.
//
//   engine_library_check --mode abi_snapshot --generator <program> --snapshot <file>
//   engine_library_check --mode abi_snapshot_update --generator <program> --snapshot <file>
//   engine_library_check --mode option --root <tree> (--cache <CMakeCache.txt> | --choices <vsebuild.conf>)
//   engine_library_check --mode h_coverage --c-header <engine_c.h> --cxx-header <engine.h>
//   engine_library_check --mode tutorial_doc --program <file.c> --doc <page.md>
//   engine_library_check --mode ios_header --compiler <clang> --include <dir> --source <file.c>
//
// Exit status: 0 passed; 1 failed (the message says why); 2 a file could not be read; 64 wrong arguments.
#include "tool_test.h"

#include "cstr/format.h"
#include "log/output.h"
#include "os/command_line.h"

namespace
{

using gates::List;
using gates::StringView;
using gates::Text;
using vse::usize;

[[noreturn]] void Fail(StringView message)
{
    gates::Die(message);
}

Text WithoutCarriageReturns(StringView text)
{
    Text out = vsebuild::MakeText("");
    for (usize i = 0; i < text.Length(); ++i)
    {
        if (text[i] != '\r')
        {
            out.Append(text[i]);
        }
    }
    return out;
}

bool IsDigit(char c)
{
    return c >= '0' && c <= '9';
}

// The first `version <major>.<minor>` of a text.
bool FindVersion(StringView text, usize* major, usize* minor)
{
    const StringView key("version ");
    usize from = 0;
    while (from < text.Length())
    {
        const usize found = text.Substring(from).Find(key);
        if (found == text.Length() - from)
        {
            return false;
        }
        usize i = from + found + key.Length();
        from += found + 1;
        usize m = 0;
        usize digits = 0;
        while (i < text.Length() && IsDigit(text[i]))
        {
            m = m * 10 + static_cast<usize>(text[i] - '0');
            ++i;
            ++digits;
        }
        if (digits == 0 || i >= text.Length() || text[i] != '.')
        {
            continue;
        }
        ++i;
        usize n = 0;
        usize more = 0;
        while (i < text.Length() && IsDigit(text[i]))
        {
            n = n * 10 + static_cast<usize>(text[i] - '0');
            ++i;
            ++more;
        }
        if (more > 0)
        {
            *major = m;
            *minor = n;
            return true;
        }
    }
    return false;
}

Text Number(usize n)
{
    char buffer[24];
    vse::FormatTo(buffer, sizeof(buffer), "%zu", n);
    return vsebuild::MakeText(buffer);
}

Text GeneratorOutput(StringView generator)
{
    gates::ToolRun run = gates::RunTool(generator, List<Text>());
    if (run.code != 0)
    {
        Fail("the generator failed");
    }
    return WithoutCarriageReturns(run.output.View());  // the Windows C runtime ends the lines with CR LF
}

bool HasLine(const List<StringView>& lines, StringView line)
{
    for (const StringView l : lines)
    {
        if (l == line)
        {
            return true;
        }
    }
    return false;
}

int AbiSnapshot(StringView generator, StringView snapshot)
{
    const Text generated = GeneratorOutput(generator);
    const Text recorded = WithoutCarriageReturns(gates::ReadOrDie(snapshot).View());
    if (generated.View() == recorded.View())
    {
        vse::out::Print("abi_snapshot: the snapshot matches\n");
        return 0;
    }
    List<StringView> new_lines;
    List<StringView> old_lines;
    gates::Lines(generated.View(), &new_lines);
    gates::Lines(recorded.View(), &old_lines);
    List<Text> problems;
    usize old_major = 0;
    usize old_minor = 0;
    usize new_major = 0;
    usize new_minor = 0;
    if (!FindVersion(recorded.View(), &old_major, &old_minor) || !FindVersion(generated.View(), &new_major, &new_minor))
    {
        problems.Push(vsebuild::MakeText("no `version MAJOR.MINOR` line in the snapshot or in the generator's output"));
    }
    else if (new_major != old_major)
    {
        problems.Push(
            vsebuild::Concat({"the major version changed (", Number(old_major).View(), " to ", Number(new_major).View(),
                              "): a new major is a new snapshot, decided by hand"}));
    }
    else if (new_minor <= old_minor)
    {
        problems.Push(
            vsebuild::Concat({"the ABI changed but the minor version is still ", Number(new_minor).View(),
                              ": bump ENGINE_ABI_VERSION_MINOR (abi/engine.exports and engine_abi_version.h)"}));
    }
    for (const StringView line : old_lines)
    {
        if ((line.StartsWith("status ") || line.StartsWith("field ")) && !HasLine(new_lines, line))
        {
            problems.Push(vsebuild::Concat({"changed or removed: ", line}));
        }
    }
    if (problems.Size() > 0)
    {
        Text text = vsebuild::MakeText("");
        for (const Text& p : problems)
        {
            text.Append("\n  ");
            text.Append(p.View());
        }
        Fail(vsebuild::Concat({"abi_snapshot: the C API changed incompatibly:", text.View()}).View());
    }
    vse::out::Print(
        "abi_snapshot: an append under a higher minor version (%zu.%zu to %zu.%zu): regenerate abi/engine_api.snapshot "
        "with the target engine_abi_snapshot_update\n",
        old_major, old_minor, new_major, new_minor);
    return 0;
}

int AbiSnapshotUpdate(StringView generator, StringView snapshot)
{
    // The snapshot is LF on every system.
    gates::WriteOrDie(snapshot, GeneratorOutput(generator).View());
    return 0;
}

// The text of a file's line that starts with `prefix`; the lines are counted in `count`.
void LinesStartingWith(StringView text, StringView prefix, List<StringView>* out)
{
    List<StringView> lines;
    gates::Lines(text, &lines);
    for (const StringView l : lines)
    {
        if (l.StartsWith(prefix))
        {
            out->Push(l);
        }
    }
}

bool EndsWithAny(StringView line, const char* a, const char* b)
{
    return line.EndsWith(a) || line.EndsWith(b);
}

int OptionCheck(StringView root, StringView cache, StringView choices)
{
    Text this_configuration = vsebuild::MakeText("");
    if (cache.Length() > 0)
    {
        List<StringView> lines;
        const Text cache_text = gates::ReadOrDie(cache);  // the views in `lines` point into it
        LinesStartingWith(cache_text.View(), "ENGINE_BUILD_SHARED:BOOL=", &lines);
        if (lines.Size() != 1)
        {
            Fail(vsebuild::Concat({"ENGINE_BUILD_SHARED is not in ", cache}).View());
        }
        if (!EndsWithAny(lines[0], "=ON", "=OFF"))
        {
            Fail(vsebuild::Concat({"ENGINE_BUILD_SHARED is not a boolean: ", lines[0]}).View());
        }
        this_configuration = vsebuild::MakeText(lines[0]);
    }
    else
    {
        // vsebuild's tree keeps the choice in vsebuild.conf: `shared = on` or `off`.
        List<StringView> lines;
        const Text choices_text = gates::ReadOrDie(choices);  // the views in `lines` point into it
        LinesStartingWith(choices_text.View(), "shared", &lines);
        usize found = 0;
        for (const StringView l : lines)
        {
            const StringView rest = gates::Strip(l.Substring(6));
            if (rest.StartsWith("="))
            {
                const StringView value = gates::Strip(rest.Substring(1));
                ++found;
                if (value != "on" && value != "off")
                {
                    Fail(vsebuild::Concat({"shared is not a boolean: ", l}).View());
                }
                this_configuration = vsebuild::Concat({"shared = ", value});
            }
        }
        if (found != 1)
        {
            Fail(vsebuild::Concat({"shared is not in ", choices}).View());
        }
    }
    // The declared default, in every platform branch of the root CMakeLists.txt, is OFF.
    const Text declared_file = vsebuild::Concat({root, "/CMakeLists.txt"});
    List<StringView> all;
    const Text declared_text = gates::ReadOrDie(declared_file.View());  // the views in `all` point into it
    gates::Lines(declared_text.View(), &all);
    usize declared = 0;
    for (const StringView l : all)
    {
        usize i = 0;
        while (i < l.Length() && (l[i] == ' ' || l[i] == '\t'))
        {
            ++i;
        }
        if (!l.Substring(i).StartsWith("option(ENGINE_BUILD_SHARED "))
        {
            continue;
        }
        ++declared;
        usize end = l.Length();
        while (end > 0 && (l[end - 1] == ' ' || l[end - 1] == '\t'))
        {
            --end;
        }
        if (!l.Substring(0, end).EndsWith("OFF)"))
        {
            Fail(vsebuild::Concat({"ENGINE_BUILD_SHARED must default to OFF: ", l}).View());
        }
    }
    if (declared < 1)
    {
        Fail(vsebuild::Concat({"no option(ENGINE_BUILD_SHARED ...) in ", declared_file.View()}).View());
    }
    vse::out::Print("engine_shared_option: declared OFF %zu time(s); this configuration: %s\n", declared,
                    this_configuration.CStr());
    return 0;
}

bool IsNameChar(char c)
{
    return (c >= 'a' && c <= 'z') || c == '_' || IsDigit(c);
}

// `(->|engine_api::)[ \t\n]*name[^a-z_0-9]`
bool Calls(StringView text, StringView name)
{
    static const char* const kIntroducers[] = {"->", "engine_api::"};
    for (const char* introducer : kIntroducers)
    {
        const usize length = StringView(introducer).Length();
        for (usize at = text.Find(introducer); at != text.Length();)
        {
            usize i = at + length;
            while (i < text.Length() && (text[i] == ' ' || text[i] == '\t' || text[i] == '\n'))
            {
                ++i;
            }
            if (text.Substring(i).StartsWith(name) && i + name.Length() < text.Length() &&
                !IsNameChar(text[i + name.Length()]))
            {
                return true;
            }
            const usize next = text.Substring(at + 1).Find(introducer);
            if (next == text.Length() - at - 1)
            {
                break;
            }
            at = at + 1 + next;
        }
    }
    return false;
}

int HeaderCoverage(StringView c_header, StringView cxx_header)
{
    const Text c_text = gates::ReadOrDie(c_header);
    const Text cxx_text = gates::ReadOrDie(cxx_header);
    const usize begin = c_text.View().Find("typedef struct engine_api");
    const usize end = c_text.View().Find("} engine_api;");
    if (begin == c_text.Length() || end == c_text.Length() || end < begin)
    {
        Fail(vsebuild::Concat({"engine_h_coverage: the table is not in ", c_header}).View());
    }
    const StringView table = c_text.View().Substring(begin, end - begin);
    // The members: `(*name)` with blanks allowed after the star.
    usize count = 0;
    Text missing = vsebuild::MakeText("");
    for (usize i = 0; i + 1 < table.Length(); ++i)
    {
        if (table[i] != '(' || table[i + 1] != '*')
        {
            continue;
        }
        usize k = i + 2;
        while (k < table.Length() && (table[k] == ' ' || table[k] == '\t'))
        {
            ++k;
        }
        const usize name_begin = k;
        while (k < table.Length() && IsNameChar(table[k]))
        {
            ++k;
        }
        if (k == name_begin || k >= table.Length() || table[k] != ')')
        {
            continue;
        }
        const StringView name = table.Substring(name_begin, k - name_begin);
        ++count;
        if (!Calls(cxx_text.View(), name))
        {
            missing.Append(' ');
            missing.Append(name);
        }
        i = k;
    }
    if (count < 90)
    {
        Fail(vsebuild::Concat({"engine_h_coverage: only ", Number(count).View(),
                               " table members found (the parser is out of step with the header)"})
                 .View());
    }
    if (missing.Length() > 0)
    {
        Fail(vsebuild::Concat(
                 {"engine_h_coverage: engine.h does not call these functions of the table:", missing.View()})
                 .View());
    }
    vse::out::Print("engine_h_coverage: %zu table members, all used by engine.h\n", count);
    return 0;
}

int TutorialDoc(StringView program_path, StringView doc_path)
{
    const Text program = gates::ReadOrDie(program_path);
    const Text doc = gates::ReadOrDie(doc_path);
    const usize begin = doc.View().Find("```c\n");
    if (begin == doc.Length())
    {
        Fail(vsebuild::Concat({doc_path, " has no ```c block"}).View());
    }
    const StringView rest = doc.View().Substring(begin + 5);
    const usize end = rest.Find("\n```");
    const StringView block = rest.Substring(0, end == rest.Length() ? rest.Length() : end + 1);
    if (block != program.View())
    {
        Fail(vsebuild::Concat({"the first ```c block of ", doc_path, " differs from ", program_path}).View());
    }
    return 0;
}

int IosHeader(StringView compiler, StringView include, StringView source)
{
    static const char* const kLanguages[][2] = {{"c", "-std=c11"}, {"c++", "-std=c++20"}};
    for (const auto& language : kLanguages)
    {
        List<Text> args;
        for (const char* a : {"-target", "arm64-apple-ios15.0", "-ffreestanding", "-fsyntax-only", "-x"})
        {
            args.Push(vsebuild::MakeText(a));
        }
        args.Push(vsebuild::MakeText(language[0]));
        for (const char* a : {language[1], "-pedantic", "-Wall", "-Wextra", "-Werror", "-I"})
        {
            args.Push(vsebuild::MakeText(a));
        }
        args.Push(vsebuild::MakeText(include));
        args.Push(vsebuild::MakeText(source));
        const gates::ToolRun run = gates::RunTool(compiler, args, true);
        if (run.code != 0)
        {
            Fail(vsebuild::Concat(
                     {"engine_c.h does not compile as ", language[0], " for arm64-apple-ios15.0:\n", run.output.View()})
                     .View());
        }
        vse::out::Print("engine_c.h compiles as %s for arm64-apple-ios15.0\n", language[0]);
    }
    return 0;
}

int Usage(StringView detail)
{
    vse::out::PrintError(
        "engine_library_check: %.*s\nusage: engine_library_check --mode abi_snapshot|abi_snapshot_update|"
        "option|h_coverage|tutorial_doc|ios_header [the options of the mode; see main.cpp]\n",
        static_cast<int>(detail.Length()), detail.Data());
    return 64;
}

}  // namespace

int main(int argc, char** argv)
{
    static const vse::os::CommandLineOption options[] = {
        {"mode", true},     {"generator", true}, {"snapshot", true},   {"root", true},    {"cache", true},
        {"choices", true},  {"c-header", true},  {"cxx-header", true}, {"program", true}, {"doc", true},
        {"compiler", true}, {"include", true},   {"source", true}};
    const vse::os::CommandLine<vse::HeapAllocator> line(vse::HeapAllocator::Default(), argc, argv,
                                                        vse::Span<const vse::os::CommandLineOption>(options, 13));
    StringView mode;
    if (!line.Ok() || line.ArgCount() != 0 || !line.TryGetOption("mode", mode))
    {
        return Usage(line.Ok() ? StringView("--mode is required, and nothing else") : line.Error());
    }
    auto get = [&](const char* name)
    {
        StringView v;
        line.TryGetOption(name, v);
        return v;
    };
    if (mode == "abi_snapshot" || mode == "abi_snapshot_update")
    {
        if (get("generator").Length() == 0 || get("snapshot").Length() == 0)
        {
            return Usage("--generator and --snapshot are required");
        }
        return mode == "abi_snapshot" ? AbiSnapshot(get("generator"), get("snapshot"))
                                      : AbiSnapshotUpdate(get("generator"), get("snapshot"));
    }
    if (mode == "option")
    {
        if (get("root").Length() == 0 || (get("cache").Length() == 0) == (get("choices").Length() == 0))
        {
            return Usage("--root and one of --cache and --choices are required");
        }
        return OptionCheck(get("root"), get("cache"), get("choices"));
    }
    if (mode == "h_coverage")
    {
        if (get("c-header").Length() == 0 || get("cxx-header").Length() == 0)
        {
            return Usage("--c-header and --cxx-header are required");
        }
        return HeaderCoverage(get("c-header"), get("cxx-header"));
    }
    if (mode == "tutorial_doc")
    {
        if (get("program").Length() == 0 || get("doc").Length() == 0)
        {
            return Usage("--program and --doc are required");
        }
        return TutorialDoc(get("program"), get("doc"));
    }
    if (mode == "ios_header")
    {
        if (get("compiler").Length() == 0 || get("include").Length() == 0 || get("source").Length() == 0)
        {
            return Usage("--compiler, --include and --source are required");
        }
        return IosHeader(get("compiler"), get("include"), get("source"));
    }
    return Usage("unknown --mode");
}
