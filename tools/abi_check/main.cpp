// abi_check: the ABI gate for the shared engine library (Phase 23 Day 344). A C++ program since Phase 29 Day 528 (it
// was check.cmake, run with cmake -P; the two gave the same report on the tree and on every fixture before the script
// was deleted).
//
//   abi_check --exports <abi/engine.exports> --version-header <engine_abi_version.h>
//             [--library <libengine.so> --nm <nm> [--nm-style macho] | --nm-output <file of `nm -D --defined-only`>
//              | --library <engine.dll> --dumpbin <dumpbin.exe> | --dumpbin-output <file of `dumpbin /exports`>]
//             [--previous <the last list> | --git-root <repo>] [--c-header <engine_c.h> [--c-compiler <cc>
//             [--c-system-includes <dir|dir|...>]]]
//
// Checks, each failing with a message that names the fix:
// 1. The version line of the export list and ENGINE_ABI_VERSION_MAJOR/MINOR of the version header are the same.
// 2. (with a library) The library's exported symbols are exactly the list: no symbol outside it, none missing.
// 3. (with the last list: `--previous`, or `git show HEAD:abi/engine.exports` of `--git-root`) A removed symbol needs
//    a higher major version, an added symbol a higher minor (or major) version, and the version never goes down: a
//    change of the ABI is a decision, not an accident.
// 4. (with the C header) The header is valid C11 (`-std=c11 -pedantic -Wall -Wextra -Werror -fsyntax-only`) and holds
//    no C++ token (class, namespace, template, `::`, std, nullptr, true, false, `extern "C"` outside a
//    `#ifdef __cplusplus` block) in its code (comments and strings are not code).
//
// Exit status: 0 clean; 1 problems; 2 a file could not be read; 64 wrong arguments.
#include "gate_support.h"

#include "cstr/format.h"
#include "io/file.h"
#include "io/file_system.h"
#include "log/output.h"
#include "os/command_line.h"
#include "os/process.h"
#include "os/os.h"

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

bool IsBlank(char c)
{
    return c == ' ' || c == '\t';
}

bool AllDigits(StringView s)
{
    if (s.Length() == 0)
    {
        return false;
    }
    for (usize i = 0; i < s.Length(); ++i)
    {
        if (!IsDigit(s[i]))
        {
            return false;
        }
    }
    return true;
}

// A version number as CMake's `if(a LESS b)` reads it: a number, or nothing (an empty or non-numeric text makes every
// comparison false).
bool ToNumber(const Text& t, vse::u64* out)
{
    if (!AllDigits(t.View()))
    {
        return false;
    }
    vse::u64 v = 0;
    for (usize i = 0; i < t.Length(); ++i)
    {
        v = v * 10 + static_cast<vse::u64>(t.View()[i] - '0');
    }
    *out = v;
    return true;
}

bool Greater(const Text& a, const Text& b)
{
    vse::u64 x = 0;
    vse::u64 y = 0;
    return ToNumber(a, &x) && ToNumber(b, &y) && x > y;
}

bool Less(const Text& a, const Text& b)
{
    return Greater(b, a);
}

bool EqualNumbers(const Text& a, const Text& b)
{
    vse::u64 x = 0;
    vse::u64 y = 0;
    return ToNumber(a, &x) && ToNumber(b, &y) && x == y;
}

// A list of exports: the version line, `status unreleased` and the symbols, as `read_exports_text` of the script read
// them.
struct ExportList
{
    Text major = vsebuild::MakeText("");
    Text minor = vsebuild::MakeText("");
    List<Text> symbols;
    bool unreleased = false;
};

// `^version ([0-9]+)\.([0-9]+)$`
bool IsVersionLine(StringView line, Text* major, Text* minor)
{
    if (!line.StartsWith("version "))
    {
        return false;
    }
    const StringView rest = line.Substring(8);
    const usize dot = rest.IndexOf('.');
    if (dot == rest.Length() || !AllDigits(rest.Substring(0, dot)) || !AllDigits(rest.Substring(dot + 1)))
    {
        return false;
    }
    *major = vsebuild::MakeText(rest.Substring(0, dot));
    *minor = vsebuild::MakeText(rest.Substring(dot + 1));
    return true;
}

// `^[A-Za-z_][A-Za-z0-9_]*$`
bool IsSymbolName(StringView s)
{
    if (s.Length() == 0 || IsDigit(s[0]) || !gates::IsIdentifierChar(s[0]))
    {
        return false;
    }
    for (usize i = 1; i < s.Length(); ++i)
    {
        if (!gates::IsIdentifierChar(s[i]))
        {
            return false;
        }
    }
    return true;
}

void ReadExports(StringView text, StringView origin, ExportList* out, gates::Report* report)
{
    List<StringView> lines;
    gates::Lines(text, &lines);
    for (const StringView raw : lines)
    {
        // The script held the text with `;`, `[` and `]` tagged and quoted a bad line so.
        const Text tagged = gates::TagText(gates::Strip(raw));
        const StringView line = tagged.View();
        if (line.Length() == 0 || line[0] == '#')
        {
            continue;
        }
        if (IsVersionLine(line, &out->major, &out->minor))
        {
            continue;
        }
        if (line == "status unreleased")
        {
            out->unreleased = true;
        }
        else if (IsSymbolName(line))
        {
            out->symbols.Push(vsebuild::MakeText(line));
        }
        else
        {
            report->Problem(vsebuild::Concat({origin, ": not a version line or a symbol name: ", line}).View());
        }
    }
}

bool Contains(const List<Text>& list, StringView name)
{
    for (const Text& t : list)
    {
        if (t.View() == name)
        {
            return true;
        }
    }
    return false;
}

// The text of a process's run.
struct RunResult
{
    bool succeeded = false;  // started and exited with code 0
    Text out = vsebuild::MakeText("");
    Text err = vsebuild::MakeText("");
};

RunResult Run(StringView program, const List<Text>& arguments, vse::os::ProcessOutput out_to,
              vse::os::ProcessOutput err_to)
{
    RunResult result;
    List<StringView> views;
    for (const Text& a : arguments)
    {
        views.Push(a.View());
    }
    vse::os::ProcessOptions options;
    options.program = program;
    options.search_path = true;
    options.arguments = vse::Span<const StringView>(views.Data(), views.Size());
    options.stdout_to = out_to;
    options.stderr_to = err_to;
    vse::os::Process process;
    if (vse::os::Process::Spawn(options, &process) != vse::os::SpawnError::None)
    {
        return result;
    }
    vse::Vector<vse::u8, vse::HeapAllocator> out_bytes;
    vse::Vector<vse::u8, vse::HeapAllocator> err_bytes;
    process.CollectOutput(&out_bytes, &err_bytes);
    vse::os::ProcessExit exit;
    const bool waited = process.Wait(&exit);
    result.out = vsebuild::MakeText(StringView(reinterpret_cast<const char*>(out_bytes.Data()), out_bytes.Size()));
    result.err = vsebuild::MakeText(StringView(reinterpret_cast<const char*>(err_bytes.Data()), err_bytes.Size()));
    result.succeeded = waited && exit.Succeeded();
    return result;
}

// `<address> <type> <name>`: `^[0-9a-fA-F]+ ([A-Za-z]) ([^ ]+)$` on a stripped line.
bool IsNmLine(StringView line, char* type, StringView* name)
{
    usize i = 0;
    while (i < line.Length() &&
           (IsDigit(line[i]) || (line[i] >= 'a' && line[i] <= 'f') || (line[i] >= 'A' && line[i] <= 'F')))
    {
        ++i;
    }
    if (i == 0 || i + 3 >= line.Length() || line[i] != ' ' || line[i + 2] != ' ')
    {
        return false;
    }
    const char t = line[i + 1];
    if (!((t >= 'a' && t <= 'z') || (t >= 'A' && t <= 'Z')))
    {
        return false;
    }
    const StringView rest = line.Substring(i + 3);
    if (rest.IndexOf(' ') != rest.Length())
    {
        return false;
    }
    *type = t;
    *name = rest;
    return true;
}

// The lines of a text as a CMake list holds them: split at `\n`, and then at each `;` (the dumpbin and nm text was not
// protected from it).
void ListLines(StringView text, List<Text>* lines)
{
    List<StringView> raw;
    gates::Split(text, '\n', &raw);
    for (const StringView l : raw)
    {
        List<StringView> parts;
        gates::Split(l, ';', &parts);
        for (const StringView p : parts)
        {
            lines->Push(vsebuild::MakeText(p));
        }
    }
}

// The rows of `dumpbin /exports` after its `ordinal hint RVA name` header, as the `nm` form `0 T <name>` the comparison
// reads.
Text DumpbinAsNm(StringView dumpbin)
{
    Text nm = vsebuild::MakeText("");
    List<Text> lines;
    ListLines(dumpbin, &lines);
    bool in_table = false;
    for (const Text& raw : lines)
    {
        const StringView line = gates::Strip(raw.View());
        // `^ordinal +hint +RVA +name$`
        List<StringView> words;
        usize i = 0;
        while (i < line.Length())
        {
            while (i < line.Length() && line[i] == ' ')
            {
                ++i;
            }
            usize end = i;
            while (end < line.Length() && line[end] != ' ')
            {
                ++end;
            }
            if (end > i)
            {
                words.Push(line.Substring(i, end - i));
            }
            i = end;
        }
        const bool only_spaces = line.IndexOf('\t') == line.Length();
        if (only_spaces && words.Size() == 4 && words[0] == "ordinal" && words[1] == "hint" && words[2] == "RVA" &&
            words[3] == "name")
        {
            in_table = true;
        }
        else if (line == "Summary")
        {
            in_table = false;
        }
        else if (in_table && only_spaces && words.Size() >= 4 && AllDigits(words[0]))
        {
            bool hex = true;
            for (usize w = 1; w <= 2; ++w)
            {
                for (usize k = 0; k < words[w].Length(); ++k)
                {
                    const char c = words[w][k];
                    hex = hex && (IsDigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'));
                }
            }
            if (hex)
            {
                nm.Append("0 T ");
                nm.Append(words[3]);
                nm.Append('\n');
            }
        }
    }
    return nm;
}

// `^[ \t]*#[ \t]*` and then `word`: the text after the word, or false.
bool AfterDirective(StringView line, StringView word, StringView* after)
{
    usize i = 0;
    while (i < line.Length() && IsBlank(line[i]))
    {
        ++i;
    }
    if (i >= line.Length() || line[i] != '#')
    {
        return false;
    }
    ++i;
    while (i < line.Length() && IsBlank(line[i]))
    {
        ++i;
    }
    if (!line.Substring(i).StartsWith(word))
    {
        return false;
    }
    *after = line.Substring(i + word.Length());
    return true;
}

// `^[ \t]*#[ \t]*(ifdef[ \t]+__cplusplus|if[ \t]+defined[ \t]*\(?[ \t]*__cplusplus)`
bool OpensCplusplusBlock(StringView line)
{
    StringView after;
    if (AfterDirective(line, "ifdef", &after) && after.Length() > 0 && IsBlank(after[0]))
    {
        usize k = 0;
        while (k < after.Length() && IsBlank(after[k]))
        {
            ++k;
        }
        if (after.Substring(k).StartsWith("__cplusplus"))
        {
            return true;
        }
    }
    if (AfterDirective(line, "if", &after) && after.Length() > 0 && IsBlank(after[0]))
    {
        usize k = 0;
        while (k < after.Length() && IsBlank(after[k]))
        {
            ++k;
        }
        if (!after.Substring(k).StartsWith("defined"))
        {
            return false;
        }
        k += 7;
        while (k < after.Length() && IsBlank(after[k]))
        {
            ++k;
        }
        if (k < after.Length() && after[k] == '(')
        {
            ++k;
        }
        while (k < after.Length() && IsBlank(after[k]))
        {
            ++k;
        }
        return after.Substring(k).StartsWith("__cplusplus");
    }
    return false;
}

bool IsCppToken(StringView token)
{
    static const char* const kTokens[] = {"class",   "namespace", "template", "nullptr",  "true",
                                          "false",   "std",       "typename", "operator", "public",
                                          "private", "protected", "virtual",  "constexpr"};
    return gates::InList(kTokens, sizeof(kTokens) / sizeof(kTokens[0]), token);
}

bool HasCppToken(StringView code)
{
    if (code.Find("::") != code.Length())
    {
        return true;
    }
    usize i = 0;
    while (i < code.Length())
    {
        if (!gates::IsIdentifierChar(code[i]))
        {
            ++i;
            continue;
        }
        usize end = i;
        while (end < code.Length() && gates::IsIdentifierChar(code[end]))
        {
            ++end;
        }
        if (IsCppToken(code.Substring(i, end - i)))
        {
            return true;
        }
        i = end;
    }
    return false;
}

// The name of a compiler's program without its directory and its extension, in lower case (CMake's `NAME_WE`, which
// cuts at the first dot).
Text CompilerName(StringView path)
{
    StringView name = path;
    for (usize i = path.Length(); i > 0; --i)
    {
        if (path[i - 1] == '/' || path[i - 1] == '\\')
        {
            name = path.Substring(i);
            break;
        }
    }
    const usize dot = name.IndexOf('.');
    name = name.Substring(0, dot);
    Text lower = vsebuild::MakeText("");
    for (usize i = 0; i < name.Length(); ++i)
    {
        lower.Append(name[i] >= 'A' && name[i] <= 'Z' ? static_cast<char>(name[i] - 'A' + 'a') : name[i]);
    }
    return lower;
}

int Usage(StringView detail)
{
    vse::out::PrintError("abi_check: %.*s\nusage: abi_check --exports <file> --version-header <file> [--library <file> "
                         "--nm <nm> [--nm-style macho] | --nm-output <file> | --dumpbin <exe> | --dumpbin-output "
                         "<file>] [--previous <file> | --git-root <repo>] [--c-header <file> [--c-compiler <cc> "
                         "[--c-system-includes <dir|dir>]]]\n",
                         static_cast<int>(detail.Length()), detail.Data());
    return 64;
}

}  // namespace

int main(int argc, char** argv)
{
    static const vse::os::CommandLineOption options[] = {
        {"exports", true},          {"version-header", true}, {"library", true},  {"nm", true},
        {"nm-style", true},         {"nm-output", true},      {"dumpbin", true},  {"dumpbin-output", true},
        {"previous", true},         {"git-root", true},       {"c-header", true}, {"c-compiler", true},
        {"c-system-includes", true}};
    const vse::os::CommandLine<vse::HeapAllocator> line(vse::HeapAllocator::Default(), argc, argv,
                                                        vse::Span<const vse::os::CommandLineOption>(options, 13));
    if (!line.Ok() || line.ArgCount() != 0)
    {
        return Usage(line.Ok() ? StringView("no positional arguments") : line.Error());
    }
    StringView exports_path;
    StringView version_header_path;
    if (!line.TryGetOption("exports", exports_path) || !line.TryGetOption("version-header", version_header_path) ||
        exports_path.Length() == 0 || version_header_path.Length() == 0)
    {
        return Usage("--exports and --version-header are required");
    }
    StringView library;
    StringView nm;
    StringView nm_style;
    StringView nm_output;
    StringView dumpbin;
    StringView dumpbin_output;
    StringView previous_path;
    StringView git_root;
    StringView c_header;
    StringView c_compiler;
    StringView c_system_includes;
    line.TryGetOption("library", library);
    line.TryGetOption("nm", nm);
    line.TryGetOption("nm-style", nm_style);
    line.TryGetOption("nm-output", nm_output);
    line.TryGetOption("dumpbin", dumpbin);
    line.TryGetOption("dumpbin-output", dumpbin_output);
    line.TryGetOption("previous", previous_path);
    line.TryGetOption("git-root", git_root);
    line.TryGetOption("c-header", c_header);
    line.TryGetOption("c-compiler", c_compiler);
    line.TryGetOption("c-system-includes", c_system_includes);

    gates::Report report;
    Text exports_text = vsebuild::MakeText("");
    if (!gates::ReadTextAt(exports_path, &exports_text))
    {
        vse::out::PrintError("abi_check: cannot read %.*s\n", static_cast<int>(exports_path.Length()),
                             exports_path.Data());
        return 2;
    }
    ExportList now;
    ReadExports(exports_text.View(), exports_path, &now, &report);
    if (now.major.Length() == 0)
    {
        report.Problem(vsebuild::Concat({exports_path, ": no `version MAJOR.MINOR` line"}).View());
    }
    bool duplicate = false;
    for (usize i = 0; i < now.symbols.Size() && !duplicate; ++i)
    {
        for (usize j = i + 1; j < now.symbols.Size() && !duplicate; ++j)
        {
            duplicate = now.symbols[i].View() == now.symbols[j].View();
        }
    }
    if (duplicate)
    {
        report.Problem(vsebuild::Concat({exports_path, ": a symbol is listed twice"}).View());
    }

    // 1. The version header.
    Text header_text = vsebuild::MakeText("");
    if (!gates::ReadTextAt(version_header_path, &header_text))
    {
        vse::out::PrintError("abi_check: cannot read %.*s\n", static_cast<int>(version_header_path.Length()),
                             version_header_path.Data());
        return 2;
    }
    Text header_major = vsebuild::MakeText("");
    Text header_minor = vsebuild::MakeText("");
    for (int which = 0; which < 2; ++which)
    {
        const StringView key = which == 0 ? "#define ENGINE_ABI_VERSION_MAJOR " : "#define ENGINE_ABI_VERSION_MINOR ";
        Text* target = which == 0 ? &header_major : &header_minor;
        usize at = 0;
        while (at < header_text.Length())
        {
            const usize found = header_text.View().Substring(at).Find(key);
            if (found == header_text.Length() - at)
            {
                break;
            }
            usize k = at + found + key.Length();
            const usize start = k;
            while (k < header_text.Length() && IsDigit(header_text.View()[k]))
            {
                ++k;
            }
            if (k > start)
            {
                *target = vsebuild::MakeText(header_text.View().Substring(start, k - start));
                break;
            }
            at = at + found + 1;
        }
    }
    if (vsebuild::Concat({header_major.View(), ".", header_minor.View()}).View() !=
        vsebuild::Concat({now.major.View(), ".", now.minor.View()}).View())
    {
        report.Problem(
            vsebuild::Concat({version_header_path, " says ", header_major.View(), ".", header_minor.View(), " but ",
                              exports_path, " says ", now.major.View(), ".", now.minor.View(), ": bump both together"})
                .View());
    }

    // 2. The library.
    bool have_library = false;
    Text nm_text = vsebuild::MakeText("");
    const bool macho = nm_style == "macho";
    if (library.Length() > 0 && nm.Length() > 0 && macho)
    {
        List<Text> args;
        args.Push(vsebuild::MakeText("-gU"));
        args.Push(vsebuild::MakeText(library));
        RunResult run = Run(nm, args, vse::os::ProcessOutput::Pipe, vse::os::ProcessOutput::Pipe);
        if (!run.succeeded)
        {
            report.Problem(vsebuild::Concat({nm, " -gU failed on ", library, ": ", run.err.View()}).View());
        }
        else
        {
            nm_text = vse::Move(run.out);
            have_library = true;
        }
    }
    else if (library.Length() > 0 && nm.Length() > 0)
    {
        List<Text> args;
        args.Push(vsebuild::MakeText("-D"));
        args.Push(vsebuild::MakeText("--defined-only"));
        args.Push(vsebuild::MakeText(library));
        RunResult run = Run(nm, args, vse::os::ProcessOutput::Pipe, vse::os::ProcessOutput::Pipe);
        if (!run.succeeded)
        {
            report.Problem(vsebuild::Concat({nm, " -D failed on ", library, ": ", run.err.View()}).View());
        }
        else
        {
            nm_text = vse::Move(run.out);
            have_library = true;
        }
    }
    else if (nm_output.Length() > 0)
    {
        if (!gates::ReadTextAt(nm_output, &nm_text))
        {
            vse::out::PrintError("abi_check: cannot read %.*s\n", static_cast<int>(nm_output.Length()),
                                 nm_output.Data());
            return 2;
        }
        have_library = true;
    }
    // Windows: a DLL's exports are its export table, read with `dumpbin /exports`, and turned into the nm form.
    Text dumpbin_text = vsebuild::MakeText("");
    if (library.Length() > 0 && dumpbin.Length() > 0)
    {
        List<Text> args;
        args.Push(vsebuild::MakeText("-nologo"));
        args.Push(vsebuild::MakeText("-exports"));
        args.Push(vsebuild::MakeText(library));
        RunResult run = Run(dumpbin, args, vse::os::ProcessOutput::Pipe, vse::os::ProcessOutput::Pipe);
        if (!run.succeeded)
        {
            report.Problem(vsebuild::Concat({dumpbin, " -exports failed on ", library, ": ", run.err.View()}).View());
        }
        else
        {
            dumpbin_text = vse::Move(run.out);
        }
    }
    else if (dumpbin_output.Length() > 0)
    {
        if (!gates::ReadTextAt(dumpbin_output, &dumpbin_text))
        {
            vse::out::PrintError("abi_check: cannot read %.*s\n", static_cast<int>(dumpbin_output.Length()),
                                 dumpbin_output.Data());
            return 2;
        }
    }
    if (dumpbin_text.Length() > 0)
    {
        have_library = true;
        nm_text = DumpbinAsNm(dumpbin_text.View());
    }
    if (have_library)
    {
        List<Text> exported;
        List<Text> nm_lines;
        ListLines(nm_text.View(), &nm_lines);
        for (const Text& raw : nm_lines)
        {
            const StringView nm_line = gates::Strip(raw.View());
            // `<address> <type> <name>[@@VERSION]`: absolute symbols (type A) are the version nodes themselves.
            char type = 0;
            StringView name_view;
            if (!IsNmLine(nm_line, &type, &name_view))
            {
                continue;
            }
            if (type == 'A' || name_view == "_init" || name_view == "_fini" || name_view == "_edata" ||
                name_view == "_end" || name_view == "__bss_start")
            {
                continue;  // version nodes (absolute) and the linker's own boundary symbols are not exports
            }
            const usize at = name_view.IndexOf('@');
            Text name = vsebuild::MakeText(name_view.Substring(0, at));
            if (macho)
            {
                if (name.Length() == 0 || name.View()[0] != '_')
                {
                    report.Problem(vsebuild::Concat({"the library exports ", name.View(),
                                                     ", which has no C symbol prefix `_`: not a C function"})
                                       .View());
                    continue;
                }
                name = vsebuild::MakeText(name.View().Substring(1));
            }
            if (name.Length() > 0)
            {
                exported.Push(vse::Move(name));
            }
        }
        for (const Text& name : exported)
        {
            if (!Contains(now.symbols, name.View()))
            {
                report.Problem(vsebuild::Concat({"the library exports ", name.View(),
                                                 ", which abi/engine.exports does not list: mark nothing but the C "
                                                 "API with ENGINE_API, or add the line and bump the version"})
                                   .View());
            }
        }
        for (const Text& name : now.symbols)
        {
            if (!Contains(exported, name.View()))
            {
                report.Problem(
                    vsebuild::Concat({"abi/engine.exports lists ", name.View(), ", which the library does not export"})
                        .View());
            }
        }
    }

    // 3. The last list (not before the first release: `status unreleased`).
    bool have_previous = false;
    Text previous_text = vsebuild::MakeText("");
    if (previous_path.Length() > 0)
    {
        if (!gates::ReadTextAt(previous_path, &previous_text))
        {
            vse::out::PrintError("abi_check: cannot read %.*s\n", static_cast<int>(previous_path.Length()),
                                 previous_path.Data());
            return 2;
        }
        have_previous = true;
    }
    else if (git_root.Length() > 0)
    {
        List<Text> args;
        args.Push(vsebuild::MakeText("-C"));
        args.Push(vsebuild::MakeText(git_root));
        args.Push(vsebuild::MakeText("show"));
        args.Push(vsebuild::MakeText("HEAD:abi/engine.exports"));
        RunResult run = Run("git", args, vse::os::ProcessOutput::Pipe, vse::os::ProcessOutput::Null);
        if (run.succeeded)
        {
            previous_text = vse::Move(run.out);
            have_previous = true;
        }
        else
        {
            vse::out::Print("abi_check: no last list in git (not a checkout, or the list is new): the version-bump "
                            "rule was not checked\n");
        }
    }
    if (have_previous && now.unreleased)
    {
        // Before the first release nothing is installed anywhere, so the list may change freely.
        vse::out::Print("abi_check: the list is marked `status unreleased`: the version-bump rule was not checked\n");
        have_previous = false;
    }
    if (have_previous)
    {
        ExportList before;
        ReadExports(previous_text.View(), "the last list", &before, &report);
        List<Text> removed;
        List<Text> added;
        for (const Text& name : before.symbols)
        {
            if (!Contains(now.symbols, name.View()))
            {
                removed.Push(vsebuild::MakeText(name.View()));
            }
        }
        for (const Text& name : now.symbols)
        {
            if (!Contains(before.symbols, name.View()))
            {
                added.Push(vsebuild::MakeText(name.View()));
            }
        }
        const Text still = vsebuild::Concat({now.major.View(), ".", now.minor.View()});
        if (Less(now.major, before.major) || (EqualNumbers(now.major, before.major) && Less(now.minor, before.minor)))
        {
            report.Problem(vsebuild::Concat({"the ABI version went down: ", before.major.View(), ".",
                                             before.minor.View(), " to ", now.major.View(), ".", now.minor.View()})
                               .View());
        }
        if (removed.Size() > 0 && !Greater(now.major, before.major))
        {
            Text names = vsebuild::MakeText("");
            for (usize i = 0; i < removed.Size(); ++i)
            {
                names.Append(i == 0 ? "" : ";");
                names.Append(removed[i].View());
            }
            report.Problem(
                vsebuild::Concat({"exports removed (", names.View(), ") without a major version bump (still ",
                                  still.View(), "): removing breaks hosts"})
                    .View());
        }
        if (added.Size() > 0 && !(Greater(now.major, before.major) || Greater(now.minor, before.minor)))
        {
            Text names = vsebuild::MakeText("");
            for (usize i = 0; i < added.Size(); ++i)
            {
                names.Append(i == 0 ? "" : ";");
                names.Append(added[i].View());
            }
            report.Problem(
                vsebuild::Concat({"exports added (", names.View(), ") without a minor version bump (still ",
                                  still.View(), "): bump the version in abi/engine.exports and engine_abi_version.h"})
                    .View());
        }
    }

    // 4. The C header. It is force-included into an empty file, as a host would include it: compiled as the main file,
    // a `static inline` helper that nothing calls would be a -Wunused-function error, which no includer sees.
    if (c_header.Length() > 0)
    {
        if (c_compiler.Length() > 0)
        {
            const Text cc_name = CompilerName(c_compiler);
            RunResult run;
            if (cc_name.View() == "cl" || cc_name.View() == "clang-cl")
            {
                // The MSVC family: the same check in its spelling (C11, warnings as errors, syntax only, the header
                // forced into an empty C file of its own: there is no /dev/null).
                const usize slash = c_header.LastIndexOf('/');
                const usize back = c_header.LastIndexOf('\\');
                const usize cut = slash == c_header.Length()
                                      ? back
                                      : (back == c_header.Length() || slash > back ? slash : back);
                const StringView header_dir = cut == c_header.Length() ? StringView(".") : c_header.Substring(0, cut);
                char id[32];
                vse::FormatTo(id, sizeof(id), "%llx", static_cast<unsigned long long>(vse::os::MonotonicTimeNanos()));
                vse::io::Path temp_dir;
                if (!vse::io::TempDirectory(&temp_dir).Ok())
                {
                    vse::out::PrintError("abi_check: no temporary directory for the empty C file\n");
                    return 2;
                }
                const Text empty_c = vsebuild::Concat(
                    {temp_dir.View(), "/abi_check_empty_", cc_name.View(), "_", id, ".c"});
                vse::io::Path empty_path;
                bool wrote = false;
                List<Text> args;
                args.Push(vsebuild::MakeText("/nologo"));
                args.Push(vsebuild::MakeText("/std:c11"));
                args.Push(vsebuild::MakeText("/W4"));
                args.Push(vsebuild::MakeText("/WX"));
                args.Push(vsebuild::MakeText("/Zs"));
                args.Push(vsebuild::MakeText("/TC"));
                args.Push(vsebuild::Concat({"/FI", c_header}));
                args.Push(vsebuild::Concat({"/I", header_dir}));
                if (c_system_includes.Length() > 0)
                {
                    List<StringView> dirs;
                    gates::Split(c_system_includes, '|', &dirs);
                    for (const StringView d : dirs)
                    {
                        args.Push(vsebuild::Concat({"/I", d}));
                    }
                }
                args.Push(vsebuild::MakeText(empty_c.View()));
                if (vse::io::Path::Parse(empty_c.View(), vse::io::NativePathStyle(), &empty_path))
                {
                    wrote = vse::io::WriteFile(empty_path, "", 0).Ok();
                }
                if (!wrote)
                {
                    vse::out::PrintError("abi_check: cannot write %s\n", empty_c.CStr());
                    return 2;
                }
                run = Run(c_compiler, args, vse::os::ProcessOutput::Pipe, vse::os::ProcessOutput::Pipe);
                run.err.Append(run.out.View());
                if (wrote)
                {
                    vse::io::Remove(empty_path);
                }
            }
            else
            {
                List<Text> args;
                static const char* const kFlags[] = {"-std=c11",      "-pedantic", "-Wall", "-Wextra",   "-Werror",
                                                     "-fsyntax-only", "-x",        "c",     "/dev/null", "-include"};
                for (const char* a : kFlags)
                {
                    args.Push(vsebuild::MakeText(a));
                }
                args.Push(vsebuild::MakeText(c_header));
                run = Run(c_compiler, args, vse::os::ProcessOutput::Inherit, vse::os::ProcessOutput::Pipe);
            }
            if (!run.succeeded)
            {
                report.Problem(vsebuild::Concat({c_header, " is not valid C11: ", run.err.View()}).View());
            }
        }
        Text text = vsebuild::MakeText("");
        if (!gates::ReadTextAt(c_header, &text))
        {
            vse::out::PrintError("abi_check: cannot read %.*s\n", static_cast<int>(c_header.Length()), c_header.Data());
            return 2;
        }
        List<StringView> lines;
        gates::Lines(text.View(), &lines);
        gates::CodeLines stripper;
        gates::CodeOptions code_options;
        code_options.strip_strings = true;
        code_options.open_on_any_comment_start = true;
        int in_cplusplus = 0;
        for (usize n = 0; n < lines.Size(); ++n)
        {
            const StringView l = lines[n];
            // A `#ifdef __cplusplus` (or `#if defined(__cplusplus)`) block is C++ only: skipped up to its `#else` (then
            // C code again) or its matching `#endif`. `#ifndef __cplusplus` and `#if !defined(__cplusplus)` guard C
            // code and are scanned. Conditionals inside the skipped block are counted.
            if (in_cplusplus == 0 && OpensCplusplusBlock(l))
            {
                in_cplusplus = 1;
                continue;
            }
            if (in_cplusplus != 0)
            {
                StringView after;
                if (AfterDirective(l, "if", &after))
                {
                    ++in_cplusplus;
                }
                else if (AfterDirective(l, "endif", &after))
                {
                    --in_cplusplus;
                }
                else if (in_cplusplus == 1 && (AfterDirective(l, "else", &after) || AfterDirective(l, "elif", &after)))
                {
                    in_cplusplus = 0;
                }
                continue;
            }
            Text code = vsebuild::MakeText("");
            if (!stripper.Next(l, code_options, &code))
            {
                continue;
            }
            if (HasCppToken(code.View()))
            {
                char number[24];
                vse::FormatTo(number, sizeof(number), "%zu", n + 1);
                const Text tagged = gates::TagText(l);
                report.Problem(vsebuild::Concat({c_header, ":", number,
                                                 ": a C++ token in the C header: ", gates::Strip(tagged.View())})
                                   .View());
            }
        }
    }

    if (report.Count() > 0)
    {
        vse::out::PrintError("abi_check: %zu problem(s)\n", report.Count());
        return 1;
    }
    vse::out::Print("abi_check: version %.*s.%.*s, %zu export(s) ok\n", static_cast<int>(now.major.Length()),
                    now.major.CStr(), static_cast<int>(now.minor.Length()), now.minor.CStr(), now.symbols.Size());
    return 0;
}
