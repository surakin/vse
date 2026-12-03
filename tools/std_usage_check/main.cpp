// std_usage_check: the standard-library gate (Phase 16 Day 220; replaces std_container_check). A C++ program since
// Phase 29 Day 527 (it was check.cmake, run with cmake -P; the two gave the same report on the tree and on every
// fixture before the script was deleted).
//
//   std_usage_check --root <tree> [--allowlist <file>] [--dirs "engine;game;include;tools;tests"]
//
// Nothing in engine/, game/, tools/ or tests/ may use the C++ or C standard library directly: no `#include` of a
// standard header
// (<vector>, <cstring>, <stdio.h>, ...), no `std::` name, no unqualified C library call (strlen(, memcpy(, printf(,
// ...), and no raw `unsigned char`, `signed char` or `(std::)u?int(8|16|32|64)_t` spelling. The engine's own types and
// wrapper modules replace them (docs/guide/foundation-cstr.md, foundation-sync.md, foundation-types.md; PLAN.md
// assumption #23). Comments and string literals are ignored. The allow list has one line per exception:
// `path|headers|reason`.
//   path     a file, or a directory with a trailing `/` (the wrapper modules, the documented boundaries, the
//   Windows-only files) headers  the standard headers the covered files may include, `<a>,<b>`, or `-` for none reason
//   why; an entry without one fails the gate
// A covered file may spell `std::`, call C library names and use the raw integer spellings freely (that is what a
// wrapper is), but may include only the headers listed for it. An entry that covers no file that uses the standard
// library, or that lists a header no covered file includes, is stale and fails the gate, so the list only shrinks.
//
// Exit status: 0 clean; 1 problems; 2 a file or directory could not be read; 64 wrong arguments.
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

const char* const kStdHeaders[] = {
    "algorithm",
    "any",
    "array",
    "atomic",
    "bit",
    "bitset",
    "charconv",
    "chrono",
    "codecvt",
    "compare",
    "complex",
    "concepts",
    "condition_variable",
    "coroutine",
    "deque",
    "exception",
    "execution",
    "filesystem",
    "format",
    "forward_list",
    "fstream",
    "functional",
    "future",
    "initializer_list",
    "iomanip",
    "ios",
    "iosfwd",
    "iostream",
    "istream",
    "iterator",
    "latch",
    "limits",
    "list",
    "locale",
    "map",
    "memory",
    "memory_resource",
    "mutex",
    "new",
    "numbers",
    "numeric",
    "optional",
    "ostream",
    "queue",
    "random",
    "ranges",
    "ratio",
    "regex",
    "scoped_allocator",
    "semaphore",
    "set",
    "shared_mutex",
    "source_location",
    "span",
    "sstream",
    "stack",
    "stdexcept",
    "stop_token",
    "streambuf",
    "string",
    "string_view",
    "strstream",
    "syncstream",
    "system_error",
    "thread",
    "tuple",
    "type_traits",
    "typeindex",
    "typeinfo",
    "unordered_map",
    "unordered_set",
    "utility",
    "valarray",
    "variant",
    "vector",
    "version",
    "cassert",
    "cctype",
    "cerrno",
    "cfenv",
    "cfloat",
    "cinttypes",
    "climits",
    "clocale",
    "cmath",
    "csetjmp",
    "csignal",
    "cstdarg",
    "cstddef",
    "cstdint",
    "cstdio",
    "cstdlib",
    "cstring",
    "ctime",
    "cuchar",
    "cwchar",
    "cwctype",
    "assert.h",
    "ctype.h",
    "errno.h",
    "float.h",
    "inttypes.h",
    "limits.h",
    "math.h",
    "stdarg.h",
    "stddef.h",
    "stdint.h",
    "stdio.h",
    "stdlib.h",
    "string.h",
    "wchar.h",
};

const char* const kCNames[] = {
    "strlen",   "strnlen", "strcmp",  "strncmp", "strcpy",        "strncpy",  "strcat",    "strncat",    "strchr",
    "strrchr",  "strstr",  "strpbrk", "strtok",  "memcpy",        "memmove",  "memset",    "memcmp",     "memchr",
    "malloc",   "calloc",  "realloc", "free",    "aligned_alloc", "printf",   "fprintf",   "snprintf",   "vsnprintf",
    "vfprintf", "sprintf", "sscanf",  "puts",    "fputs",         "fputc",    "putchar",   "fwrite",     "fread",
    "fopen",    "fclose",  "fflush",  "fgets",   "getenv",        "abort",    "exit",      "_Exit",      "atoi",
    "atol",     "atof",    "strtol",  "strtoll", "strtoul",       "strtoull", "strtod",    "strtof",     "qsort",
    "wcslen",   "wcscmp",  "wcsncmp", "wcsstr",  "wcsrchr",       "wcscat",   "wmemcpy",   "wmemmove",   "swprintf",
    "sqrt",     "sqrtf",   "sin",     "cos",     "tan",           "asin",     "acos",      "atan",       "atan2",
    "pow",      "powf",    "exp",     "log",     "floor",         "ceil",     "lround",    "fabs",       "fabsf",
    "fmod",     "ldexp",   "isnan",   "isinf",   "isfinite",      "signbit",  "strdup",    "rand",       "srand",
    "toupper",  "tolower", "isalpha", "isdigit", "isalnum",       "isspace",  "setlocale", "localeconv", "atexit",
    "system",   "perror",  "fseek",   "ftell",   "fgetc",         "getline",  "setvbuf",   "assert",
};

bool InList(const char* const* list, usize count, StringView name)
{
    for (usize i = 0; i < count; ++i)
    {
        if (name == StringView(list[i]))
        {
            return true;
        }
    }
    return false;
}

bool IsIdentifierChar(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

bool IsBlank(char c)
{
    return c == ' ' || c == '\t';
}

// `^[ \t]*#[ \t]*(include|import)[ \t]*<header>` with a standard header: sets `header` (without the brackets).
bool MatchInclude(StringView code, StringView* header)
{
    usize i = 0;
    while (i < code.Length() && IsBlank(code[i]))
    {
        ++i;
    }
    if (i >= code.Length() || code[i] != '#')
    {
        return false;
    }
    ++i;
    while (i < code.Length() && IsBlank(code[i]))
    {
        ++i;
    }
    const StringView rest = code.Substring(i);
    usize skip = 0;
    if (rest.StartsWith("include"))
    {
        skip = 7;
    }
    else if (rest.StartsWith("import"))
    {
        skip = 6;
    }
    else
    {
        return false;
    }
    i += skip;
    while (i < code.Length() && IsBlank(code[i]))
    {
        ++i;
    }
    if (i >= code.Length() || code[i] != '<')
    {
        return false;
    }
    const StringView after = code.Substring(i + 1);
    const usize close = after.IndexOf('>');
    if (close == after.Length() ||
        !InList(kStdHeaders, sizeof(kStdHeaders) / sizeof(kStdHeaders[0]), after.Substring(0, close)))
    {
        return false;
    }
    *header = after.Substring(0, close);
    return true;
}

// An unqualified call of a C library name: `name[ \t]*(` or `::name[ \t]*(`, not after an identifier character, `.`,
// `>` or `:`.
bool HasCLibraryCall(StringView code)
{
    for (usize t = 0; t < code.Length(); ++t)
    {
        if (t > 0)
        {
            const char before = code[t - 1];
            if (IsIdentifierChar(before) || before == '.' || before == '>' || before == ':')
            {
                continue;
            }
        }
        usize u = t;
        if (code.Substring(u).StartsWith("::"))
        {
            u += 2;
        }
        usize end = u;
        while (end < code.Length() && IsIdentifierChar(code[end]))
        {
            ++end;
        }
        if (end == u || !InList(kCNames, sizeof(kCNames) / sizeof(kCNames[0]), code.Substring(u, end - u)))
        {
            continue;
        }
        while (end < code.Length() && IsBlank(code[end]))
        {
            ++end;
        }
        if (end < code.Length() && code[end] == '(')
        {
            return true;
        }
    }
    return false;
}

// `unsigned char`, `signed char`, `int8_t` ... `uint64_t` (optionally `std::`-qualified) as whole words.
bool HasRawInteger(StringView code)
{
    static const char* const kSpellings[] = {"unsigned char", "signed char", "int8_t",   "int16_t",  "int32_t",
                                             "int64_t",       "uint8_t",     "uint16_t", "uint32_t", "uint64_t"};
    for (const char* spelling : kSpellings)
    {
        const StringView word(spelling);
        for (usize i = 0; i + word.Length() <= code.Length(); ++i)
        {
            if (code.Substring(i, word.Length()) != word)
            {
                continue;
            }
            const bool before = i == 0 || !IsIdentifierChar(code[i - 1]);
            const bool after = i + word.Length() == code.Length() || !IsIdentifierChar(code[i + word.Length()]);
            if (before && after)
            {
                return true;
            }
        }
    }
    return false;
}

bool Excluded(StringView f)
{
    // data for the tools' own tests, and generated protocol code
    if (f.StartsWith("tools/"))
    {
        const StringView rest = f.Substring(6);
        const usize slash = rest.IndexOf('/');
        if (slash != rest.Length() && rest.Substring(slash).StartsWith("/fixtures/"))
        {
            return true;
        }
    }
    return f.StartsWith("tests/docgen/fixtures/") || f.StartsWith("engine/platform/linux/wayland/generated/") ||
           f.StartsWith("fixtures/");
}

struct Entry
{
    Text path = vsebuild::MakeText("");
    List<Text> headers;
    bool used = false;
    List<Text> headers_used;
};

int Usage(StringView detail)
{
    vse::out::PrintError(
        "std_usage_check: %.*s\nusage: std_usage_check --root <tree> [--allowlist <file>] [--dirs <list>]\n",
        static_cast<int>(detail.Length()), detail.Data());
    return 64;
}

}  // namespace

int main(int argc, char** argv)
{
    static const vse::os::CommandLineOption options[] = {{"root", true}, {"allowlist", true}, {"dirs", true}};
    const vse::os::CommandLine<vse::HeapAllocator> line(vse::HeapAllocator::Default(), argc, argv,
                                                        vse::Span<const vse::os::CommandLineOption>(options, 3));
    StringView root_text;
    if (!line.Ok() || line.ArgCount() != 0 || !line.TryGetOption("root", root_text))
    {
        return Usage(line.Ok() ? StringView("--root is required, and nothing else") : line.Error());
    }
    vse::io::Path root;
    if (!vse::io::Path::Parse(root_text, vse::io::NativePathStyle(), &root))
    {
        return Usage("--root is not a path");
    }
    StringView allowlist_path;
    Text default_allowlist = vsebuild::MakeText("");
    if (!line.TryGetOption("allowlist", allowlist_path))
    {
        default_allowlist = vsebuild::Concat({root_text, "/tools/std_usage_check/allowlist.txt"});
        allowlist_path = default_allowlist.View();
    }
    StringView dirs;
    if (!line.TryGetOption("dirs", dirs))
    {
        dirs = "engine;game;include;tools;tests";
    }

    gates::Report report;
    // --- the allow list
    // ----------------------------------------------------------------------------------------------------------
    List<Entry> allow;
    Text allow_text = vsebuild::MakeText("");
    if (gates::ReadTextAt(allowlist_path, &allow_text))
    {
        List<StringView> allow_lines;
        gates::Lines(allow_text.View(), &allow_lines);
        for (const StringView raw : allow_lines)
        {
            const StringView entry_line = gates::Strip(raw);
            if (entry_line.Length() == 0 || entry_line[0] == '#')
            {
                continue;
            }
            List<StringView> parts;
            gates::Split(entry_line, '|', &parts);
            if (parts.Size() < 3)
            {
                if (parts.Size() == 2)
                {
                    report.Problem(
                        vsebuild::Concat({allowlist_path, ": the entry for ", parts[0], " has no reason"}).View());
                }
                else
                {
                    report.Problem(
                        vsebuild::Concat({allowlist_path, ": an entry needs `path|headers|reason`: ", entry_line})
                            .View());
                }
                continue;
            }
            if (gates::Strip(parts[2]).Length() == 0)
            {
                report.Problem(
                    vsebuild::Concat({allowlist_path, ": the entry for ", parts[0], " has no reason"}).View());
            }
            Entry entry;
            entry.path = vsebuild::MakeText(parts[0]);
            StringView h = gates::Strip(parts[1]);
            if (!(h == StringView("-")))
            {
                List<StringView> names;
                gates::Split(h, ',', &names);
                for (const StringView n : names)
                {
                    if (n.Length() > 0)
                    {
                        entry.headers.Push(vsebuild::MakeText(n));
                    }
                }
            }
            allow.Push(vse::Move(entry));
        }
    }

    // --- the files
    // ---------------------------------------------------------------------------------------------------------------
    List<Text> files;
    if (!gates::ListSources(root, dirs, gates::kSourceExtensions, 9, &files))
    {
        vse::out::PrintError("std_usage_check: cannot read the tree under %s\n", root_text.Data());
        return 2;
    }
    usize scanned = 0;
    for (const Text& file : files)
    {
        const StringView f = file.View();
        if (Excluded(f))
        {
            continue;
        }
        ++scanned;
        Text whole = vsebuild::MakeText("");
        if (!gates::ReadText(root, f, &whole))
        {
            vse::out::PrintError("std_usage_check: cannot read %s\n", file.CStr());
            return 2;
        }
        List<usize> covering;
        for (usize i = 0; i < allow.Size(); ++i)
        {
            if (gates::Covers(allow[i].path.View(), f))
            {
                covering.Push(i);
            }
        }
        List<StringView> lines;
        gates::Lines(whole.View(), &lines);
        gates::CodeLines stripper;
        for (usize n = 0; n < lines.Size(); ++n)
        {
            const StringView l = lines[n];
            StringView header;
            const bool include_line = MatchInclude(l, &header);
            Text code = vsebuild::MakeText("");
            if (!stripper.Next(l, include_line, &code))
            {
                continue;
            }
            const char* kind = nullptr;
            bool is_include = false;
            Text kind_text = vsebuild::MakeText("");
            if (MatchInclude(code.View(), &header))
            {
                is_include = true;
                kind_text = vsebuild::Concat({"standard header <", header, ">"});
                kind = kind_text.CStr();
            }
            else if (code.View().Find("std::") != code.Length())
            {
                kind = "std:: name";
            }
            else if (HasCLibraryCall(code.View()))
            {
                kind = "unqualified C library call";
            }
            else if (HasRawInteger(code.View()))
            {
                kind = "raw integer spelling";
            }
            if (kind == nullptr)
            {
                continue;
            }
            Text where = vsebuild::Concat({f, ":"});
            char number[24];
            vse::FormatTo(number, sizeof(number), "%zu", n + 1);
            where.Append(number);
            if (covering.Size() > 0)
            {
                for (const usize c : covering)
                {
                    allow[c].used = true;
                }
                if (is_include)
                {
                    bool listed = false;
                    for (const usize c : covering)
                    {
                        for (const Text& h : allow[c].headers)
                        {
                            if (h.View() == vsebuild::Concat({"<", header, ">"}).View())
                            {
                                listed = true;
                                allow[c].headers_used.Push(vsebuild::MakeText(h.View()));
                            }
                        }
                    }
                    if (!listed)
                    {
                        report.Problem(
                            vsebuild::Concat(
                                {where.View(), ": ", kind,
                                 " is not in the header list of its allow-list entry; use the wrapper module or extend the "
                                 "entry in tools/std_usage_check/allowlist.txt with a reason: ",
                                 l})
                                .View());
                    }
                }
                continue;
            }
            report.Problem(
                vsebuild::Concat(
                    {where.View(), ": ", kind,
                     "; use the engine's wrapper types (docs/guide/foundation-cstr.md, foundation-sync.md, "
                     "foundation-types.md) or add the file to tools/std_usage_check/allowlist.txt with a reason: ",
                     gates::Strip(l)})
                    .View());
        }
    }

    // --- stale entries
    // -----------------------------------------------------------------------------------------------------------
    for (const Entry& entry : allow)
    {
        if (!entry.used)
        {
            report.Problem(vsebuild::Concat({allowlist_path, ": stale entry ", entry.path.View(),
                                             ": nothing in it uses the standard library any more; remove it"})
                               .View());
            continue;
        }
        for (const Text& h : entry.headers)
        {
            bool seen = false;
            for (const Text& u : entry.headers_used)
            {
                seen = seen || u.View() == h.View();
            }
            if (!seen)
            {
                report.Problem(
                    vsebuild::Concat({allowlist_path, ": stale header ", h.View(), " in the entry for ",
                                      entry.path.View(), ": no covered file includes it; remove it from the entry"})
                        .View());
            }
        }
    }
    if (report.Count() > 0)
    {
        vse::out::PrintError("std_usage_check: %zu problem(s)\n", report.Count());
        return 1;
    }
    vse::out::Print("std_usage_check: %zu files clean\n", scanned);
    return 0;
}
