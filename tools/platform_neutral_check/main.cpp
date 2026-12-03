// platform_neutral_check: the platform-neutral gate (Phase 7 Day 92). A C++ program since Phase 29 Day 527 (it was
// check.cmake, run with cmake -P; the two gave the same report on the tree and on every fixture before the script was
// deleted).
//
//   platform_neutral_check --root <tree> --boundary <library_boundary.txt>
//
// Rule 1: nothing under engine/foundation/debug/ and nothing under tests/debug/ names a platform type, constant or
// header: ucontext_t, siginfo_t,
//   pid_t, HANDLE, SIGxxx, /proc, fork(, waitpid(, sigaction(, and the headers <unistd.h>, <windows.h>, <signal.h>,
//   <csignal>, <sys/...>, <poll.h>, <spawn.h>, <fcntl.h>, <dirent.h>. Those files speak the neutral API (CrashReason,
//   FaultKind, ChildResult), so the Windows and macOS ports build the same sources. Files whose name contains `_linux`,
//   `_windows`, `_macos` or `_posix` (before a `_` or `.`) hold that platform's details and are exempt. Comments are
//   ignored.
// Rule 2: the third-party library headers (backtrace.h, sentry.h, ft2build.h and the headers of FreeType) are included
// only by the one
//   implementation file named for each library in the boundary table (`header|path|reason` lines).
// Rule 3: ENGINE_VERIFY, ENGINE_CHECK_SLOW and ENGINE_UNREACHABLE are not used in headers (whether they check is
// decided per translation unit). Rule 4: the Windows SDK headers appear only under the Windows directories, and only
// through the engine's wrappers: <windows.h> is included by
//   engine/foundation/os/windows/win32.h alone, the D3D12 and DXGI headers by engine/rhi/dx12/d3d12_api.h alone, and
//   any other SDK header only after win32.h in the same file. tests/windows/discovery/ is exempt.
// Rule 5: a windowed program under game/ (a file including platform/window_host.h or platform/window.h) defines no
// main, wmain, WinMain or
//   wWinMain; it writes ENGINE_WINDOWED_PROGRAM (platform/entry_point.h).
// Rule 6 (build_defs): no file names a compiler's or an operating system's own predefined macro (_WIN32, __linux__,
// __APPLE__, __clang__, ...).
//   Code asks ENGINE_PLATFORM_*, ENGINE_COMPILER_*, ENGINE_ARCH_* and ENGINE_SANITIZER_*
//   (engine/foundation/build_defs.h reads the raw macros).
// Rule 7: Apple's headers and `.m`/`.mm` files appear only in the macOS directories (a `macos/` folder,
// engine/rhi/metal/). Fixtures are excepted from rules 2 to 7. Comments are ignored in every rule.
//
// The lines are read the way the script read them: `;`, `[` and `]` are replaced by `<SEMI>`, `<LB>` and `<RB>` first,
// and a message shows the line with those tags, so that the two agree.
//
// Exit status: 0 clean; 1 problems; 2 a file or directory could not be read; 64 wrong arguments.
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

const char* const kWinSdkNames[] = {
    "windows",     "winternl",     "wtsapi32",     "psapi",      "dbghelp",    "shlobj",
    "shlobj_core", "shellapi",     "knownfolders", "objbase",    "combaseapi", "processthreadsapi",
    "winbase",     "winuser",      "winnt",        "minwindef",  "fileapi",    "handleapi",
    "synchapi",    "libloaderapi", "memoryapi",    "sysinfoapi", "debugapi",   "errhandlingapi",
    "consoleapi",  "wincon",       "winreg",       "winsock2",   "ws2tcpip",   "mstcpip",
    "mswsock",     "iphlpapi",     "netioapi",     "ws2ipdef",   "shtypes",    "propsys",
    "mmdeviceapi", "audioclient",  "avrt",         "xinput",     "d3dcommon",  "d3dcompiler",
    "dxcapi",
};

const char* const kWinDirs[] = {
    "engine/foundation/os/windows/",
    "engine/foundation/io/windows/",
    "engine/foundation/settings/windows/",
    "engine/jobs/windows/",
    "engine/platform/windows/",
    "engine/rhi/vulkan/windows/",
    "engine/rhi/dx12/",
    "tests/windows/",
    "tools/crash_extract/windows/",
    "tools/docgen/src/windows/",
    "tools/shader_mint/windows/",
    "engine/net/windows/",
    "tests/net/windows/",
    "tests/engine_library/windows/",
    "engine/audio/windows/",
};

const char* const kAppleFrameworks[] = {
    "AppKit",
    "Foundation",
    "QuartzCore",
    "CoreGraphics",
    "CoreFoundation",
    "CoreVideo",
    "CoreServices",
    "CoreText",
    "CoreImage",
    "ImageIO",
    "ApplicationServices",
    "Cocoa",
    "Carbon",
    "IOKit",
    "IOSurface",
    "Metal",
    "MetalKit",
    "MetalPerformanceShaders",
    "GameController",
    "AudioToolbox",
    "CoreAudio",
    "AVFoundation",
    "Security",
    "UniformTypeIdentifiers",
    "Accelerate",
};

// Written in two pieces each: this file is scanned by the rule it implements.
const char* const kRawDefines[] = {
    "_WI"
    "N32",
    "_WI"
    "N64",
    "__li"
    "nux__",
    "__AP"
    "PLE__",
    "__AND"
    "ROID__",
    "__cl"
    "ang__",
    "__GN"
    "UC__",
    "_MSC"
    "_VER",
    "__x86"
    "_64__",
    "__i3"
    "86__",
    "__aar"
    "ch64__",
    "_M_"
    "X64",
    "_M_"
    "IX86",
    "_M_A"
    "RM64",
    "__SANITIZE"
    "_ADDRESS__",
    "__SANITIZ"
    "E_THREAD__",
    "__has_"
    "feature",
    "__has_"
    "builtin",
};

bool IsBlank(char c)
{
    return c == ' ' || c == '\t';
}

bool IsWordChar(char c)
{
    return gates::IsIdentifierChar(c);
}

usize SkipBlanks(StringView s, usize i)
{
    while (i < s.Length() && IsBlank(s[i]))
    {
        ++i;
    }
    return i;
}

bool InTable(const char* const* table, usize count, StringView name)
{
    return gates::InList(table, count, name);
}

#define TABLE(t) t, sizeof(t) / sizeof(t[0])

// `^[ \t]*#[ \t]*(include|import)[ \t]*` and then the opening of the target. On success `*target` is the text between
// the opening `<` or `"` (the one the caller wants: `open_angle`, `open_quote`) and the first closing `>` or `"`;
// `*opened` is the opening character.
bool IncludeTarget(StringView s, bool angle, bool quote, StringView* target, char* opened, bool stop_at_quote = true)
{
    usize i = SkipBlanks(s, 0);
    if (i >= s.Length() || s[i] != '#')
    {
        return false;
    }
    i = SkipBlanks(s, i + 1);
    if (s.Substring(i).StartsWith("include"))
    {
        i += 7;
    }
    else if (s.Substring(i).StartsWith("import"))
    {
        i += 6;
    }
    else
    {
        return false;
    }
    i = SkipBlanks(s, i);
    if (i >= s.Length() || !((s[i] == '<' && angle) || (s[i] == '"' && quote)))
    {
        return false;
    }
    *opened = s[i];
    ++i;
    usize end = i;
    while (end < s.Length() && s[end] != '>' && !(stop_at_quote && s[end] == '"'))
    {
        ++end;
    }
    if (end >= s.Length())
    {
        return false;
    }
    *target = s.Substring(i, end - i);
    return true;
}

// The target of `#include "..."` or `#import "..."` up to the next quote (`[^"]*` allows a `>` inside).
bool QuotedTarget(StringView s, StringView* target)
{
    usize i = SkipBlanks(s, 0);
    if (i >= s.Length() || s[i] != '#')
    {
        return false;
    }
    i = SkipBlanks(s, i + 1);
    if (s.Substring(i).StartsWith("include"))
    {
        i += 7;
    }
    else if (s.Substring(i).StartsWith("import"))
    {
        i += 6;
    }
    else
    {
        return false;
    }
    i = SkipBlanks(s, i);
    if (i >= s.Length() || s[i] != '"')
    {
        return false;
    }
    ++i;
    usize end = i;
    while (end < s.Length() && s[end] != '"')
    {
        ++end;
    }
    if (end >= s.Length())
    {
        return false;
    }
    *target = s.Substring(i, end - i);
    return true;
}

bool OnlyLowerPathChars(StringView s)
{
    for (usize i = 0; i < s.Length(); ++i)
    {
        if (!((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= '0' && s[i] <= '9') || s[i] == '_'))
        {
            return false;
        }
    }
    return true;
}

bool OnlyPathChars(StringView s)
{
    for (usize i = 0; i < s.Length(); ++i)
    {
        if (!IsWordChar(s[i]) && s[i] != '/')
        {
            return false;
        }
    }
    return true;
}

// Rule 1: `(unistd\.h|windows\.h|signal\.h|csignal|sys/[A-Za-z0-9_/]+\.h|poll\.h|spawn\.h|fcntl\.h|dirent\.h)` in an
// include.
bool IncludesPlatformHeader(StringView code)
{
    StringView t;
    char opened = 0;
    if (!IncludeTarget(code, true, true, &t, &opened))
    {
        return false;
    }
    static const char* const kHeaders[] = {"unistd.h", "windows.h", "signal.h", "csignal",
                                           "poll.h",   "spawn.h",   "fcntl.h",  "dirent.h"};
    if (InTable(TABLE(kHeaders), t))
    {
        return true;
    }
    if (t.StartsWith("sys/") && t.EndsWith(".h") && t.Length() > 7 && OnlyPathChars(t.Substring(4, t.Length() - 6)))
    {
        return true;
    }
    return false;
}

// Rule 1: `(^|[^A-Za-z0-9_])(ucontext_t|siginfo_t|pid_t|HANDLE|SIG[A-Z0-9]+|(fork|waitpid|sigaction)[
// \t]*\()([^A-Za-z0-9_]|$)`.
bool HasPlatformName(StringView s)
{
    static const char* const kNames[] = {"ucontext_t", "siginfo_t", "pid_t", "HANDLE"};
    static const char* const kCalls[] = {"fork", "waitpid", "sigaction"};
    for (usize i = 0; i < s.Length(); ++i)
    {
        if (i > 0 && IsWordChar(s[i - 1]))
        {
            continue;
        }
        for (const char* n : kNames)
        {
            const StringView name(n);
            if (s.Substring(i).StartsWith(name) &&
                (i + name.Length() >= s.Length() || !IsWordChar(s[i + name.Length()])))
            {
                return true;
            }
        }
        if (s.Substring(i).StartsWith("SIG"))
        {
            usize e = i + 3;
            while (e < s.Length() && ((s[e] >= 'A' && s[e] <= 'Z') || (s[e] >= '0' && s[e] <= '9')))
            {
                ++e;
            }
            if (e > i + 3 && (e >= s.Length() || !IsWordChar(s[e])))
            {
                return true;
            }
        }
        for (const char* c : kCalls)
        {
            const StringView name(c);
            if (!s.Substring(i).StartsWith(name))
            {
                continue;
            }
            const usize k = SkipBlanks(s, i + name.Length());
            if (k < s.Length() && s[k] == '(' && (k + 1 >= s.Length() || !IsWordChar(s[k + 1])))
            {
                return true;
            }
        }
    }
    return false;
}

// Rule 2: which library a line includes (`backtrace`, `sentry`, `ft2build`; a <freetype/...> include counts as
// ft2build), or an empty view.
StringView LibraryIncluded(StringView code)
{
    StringView t;
    char opened = 0;
    if (!IncludeTarget(code, true, true, &t, &opened))
    {
        return StringView();
    }
    static const char* const kLibraries[] = {"backtrace", "sentry", "ft2build"};
    for (const char* lib : kLibraries)
    {
        const Text tail = vsebuild::Concat({lib, ".h"});
        if (t.EndsWith(tail.View()))
        {
            const StringView prefix = t.Substring(0, t.Length() - tail.Length());
            if (prefix.Length() == 0 || (prefix.EndsWith("/") && OnlyPathChars(prefix)))
            {
                return StringView(lib);
            }
        }
    }
    if (t.StartsWith("freetype/") && t.EndsWith(".h") && t.Length() > 12 &&
        OnlyPathChars(t.Substring(9, t.Length() - 11)))
    {
        return "ft2build";
    }
    return StringView();
}

// Rule 3: the first `(^|[^A-Za-z0-9_])(ENGINE_VERIFY|ENGINE_CHECK_SLOW|ENGINE_UNREACHABLE)[ \t]*\(` in a line.
StringView ConfigMacroUsed(StringView s)
{
    static const char* const kMacros[] = {"ENGINE_VERIFY", "ENGINE_CHECK_SLOW", "ENGINE_UNREACHABLE"};
    for (usize i = 0; i < s.Length(); ++i)
    {
        if (i > 0 && IsWordChar(s[i - 1]))
        {
            continue;
        }
        for (const char* m : kMacros)
        {
            const StringView name(m);
            if (s.Substring(i).StartsWith(name))
            {
                const usize k = SkipBlanks(s, i + name.Length());
                if (k < s.Length() && s[k] == '(')
                {
                    return name;
                }
            }
        }
    }
    return StringView();
}

// Rule 4: an include of the Windows SDK header named `name` (lowercased, without folders and `.h`).
bool IsWindowsSdkName(StringView h)
{
    return InTable(TABLE(kWinSdkNames), h) || (h.StartsWith("d3d12") && OnlyLowerPathChars(h.Substring(5))) ||
           (h.StartsWith("dxgi") && OnlyLowerPathChars(h.Substring(4)));
}

// The header `name` of `#include <um/windows.h>`: its folders dropped, `.h` dropped, lowercased; false when the line is
// not a plain include.
bool WindowsSdkInclude(StringView code, Text* name)
{
    StringView t;
    char opened = 0;
    if (!IncludeTarget(code, true, true, &t, &opened) || !t.EndsWith(".h"))
    {
        return false;
    }
    const StringView path = t.Substring(0, t.Length() - 2);
    usize start = 0;
    for (usize i = 0; i <= path.Length(); ++i)
    {
        if (i == path.Length() || path[i] == '/')
        {
            if (i == start)
            {
                return false;  // an empty component
            }
            for (usize k = start; k < i; ++k)
            {
                if (!IsWordChar(path[k]))
                {
                    return false;
                }
            }
            if (i == path.Length())
            {
                Text lower = vsebuild::MakeText(path.Substring(start));
                Text out = vsebuild::MakeText("");
                for (usize k = 0; k < lower.Length(); ++k)
                {
                    const char c = lower.View()[k];
                    out.Append((c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c);
                }
                *name = vse::Move(out);
                return true;
            }
            start = i + 1;
        }
    }
    return false;
}

bool InWindowsDirectory(StringView f)
{
    for (const char* d : kWinDirs)
    {
        if (f.StartsWith(d))
        {
            return true;
        }
    }
    return false;
}

// Rule 5: `^[ \t]*(extern[ \t]+"C"[ \t]+)?int[ \t]+(__stdcall[ \t]+|WINAPI[ \t]+)?(main|wmain|WinMain|wWinMain)[
// \t]*\(`.
bool DefinesEntryPoint(StringView s)
{
    usize i = SkipBlanks(s, 0);
    if (s.Substring(i).StartsWith("extern"))
    {
        usize k = SkipBlanks(s, i + 6);
        if (k > i + 6 && s.Substring(k).StartsWith("\"C\""))
        {
            const usize after = SkipBlanks(s, k + 3);
            if (after > k + 3)
            {
                i = after;
            }
        }
    }
    if (!s.Substring(i).StartsWith("int"))
    {
        return false;
    }
    usize k = SkipBlanks(s, i + 3);
    if (k == i + 3)
    {
        return false;
    }
    for (const char* conv : {"__stdcall", "WINAPI"})
    {
        const StringView c(conv);
        if (s.Substring(k).StartsWith(c))
        {
            const usize after = SkipBlanks(s, k + c.Length());
            if (after > k + c.Length())
            {
                k = after;
                break;
            }
        }
    }
    for (const char* n : {"main", "wmain", "WinMain", "wWinMain"})
    {
        const StringView name(n);
        if (s.Substring(k).StartsWith(name))
        {
            const usize p = SkipBlanks(s, k + name.Length());
            if (p < s.Length() && s[p] == '(')
            {
                return true;
            }
        }
    }
    return false;
}

// Rule 6: the first raw macro `(^|[^A-Za-z0-9_])(NAME)([^A-Za-z0-9_]|$)`.
StringView RawDefineUsed(StringView s)
{
    for (usize i = 0; i < s.Length(); ++i)
    {
        if (i > 0 && IsWordChar(s[i - 1]))
        {
            continue;
        }
        for (const char* d : kRawDefines)
        {
            const StringView name(d);
            if (s.Substring(i).StartsWith(name) &&
                (i + name.Length() >= s.Length() || !IsWordChar(s[i + name.Length()])))
            {
                return name;
            }
        }
    }
    return StringView();
}

// Rule 7: an include of an Apple header.
bool IncludesAppleHeader(StringView code)
{
    StringView t;
    char opened = 0;
    if (!IncludeTarget(code, true, false, &t, &opened, false))
    {
        return false;
    }
    static const char* const kDirs[] = {"mach", "mach-o", "dispatch", "objc", "os", "libkern", "malloc", "simd"};
    static const char* const kFiles[] = {"copyfile.h", "sys/sysctl.h",  "sys/event.h",
                                         "libproc.h",  "crt_externs.h", "TargetConditionals.h"};
    const usize slash = t.Find("/");
    if (slash != t.Length())
    {
        const StringView first = t.Substring(0, slash);
        if (InTable(TABLE(kAppleFrameworks), first) || InTable(TABLE(kDirs), first))
        {
            return true;
        }
    }
    if (InTable(TABLE(kFiles), t))
    {
        return true;
    }
    if (t.StartsWith("Availability") && t.EndsWith(".h") && t.Length() >= 14)
    {
        const StringView mid = t.Substring(12, t.Length() - 14);
        for (usize i = 0; i < mid.Length(); ++i)
        {
            if (!((mid[i] >= 'a' && mid[i] <= 'z') || (mid[i] >= 'A' && mid[i] <= 'Z')))
            {
                return false;
            }
        }
        return true;
    }
    return false;
}

// `_(linux|windows|macos|posix)[_.]` anywhere in a file's name.
bool PlatformSpecificName(StringView f)
{
    const usize slash = f.Length() - 1;
    usize base = 0;
    for (usize i = 0; i <= slash && i < f.Length(); ++i)
    {
        if (f[i] == '/')
        {
            base = i + 1;
        }
    }
    const StringView name = f.Substring(base);
    for (usize i = 0; i < name.Length(); ++i)
    {
        if (name[i] != '_')
        {
            continue;
        }
        for (const char* p : {"linux", "windows", "macos", "posix"})
        {
            const StringView word(p);
            if (name.Substring(i + 1).StartsWith(word) && i + 1 + word.Length() < name.Length() &&
                (name[i + 1 + word.Length()] == '_' || name[i + 1 + word.Length()] == '.'))
            {
                return true;
            }
        }
    }
    return false;
}

bool IsFixture(StringView f)
{
    return f.StartsWith("fixtures/") || f.Find("/fixtures/") != f.Length();
}

Text Tagged(StringView text)
{
    Text t = gates::ReplaceAll(text, ";", "<SEMI>");
    t = gates::ReplaceAll(t.View(), "[", "<LB>");
    return gates::ReplaceAll(t.View(), "]", "<RB>");
}

void Add(List<Text>* bucket, StringView f, usize n, StringView text, StringView line)
{
    char number[24];
    vse::FormatTo(number, sizeof(number), "%zu", n + 1);
    bucket->Push(line.Length() == 0 && text.Length() == 0 ? vsebuild::Concat({f, ":", number})
                                                          : vsebuild::Concat({f, ":", number, ": ", text, line}));
}

int Usage(StringView detail)
{
    vse::out::PrintError(
        "platform_neutral_check: %.*s\nusage: platform_neutral_check --root <tree> --boundary <file>\n",
        static_cast<int>(detail.Length()), detail.Data());
    return 64;
}

}  // namespace

int main(int argc, char** argv)
{
    static const vse::os::CommandLineOption options[] = {{"root", true}, {"boundary", true}};
    const vse::os::CommandLine<vse::HeapAllocator> line(vse::HeapAllocator::Default(), argc, argv,
                                                        vse::Span<const vse::os::CommandLineOption>(options, 2));
    StringView root_text;
    StringView boundary_path;
    if (!line.Ok() || line.ArgCount() != 0 || !line.TryGetOption("root", root_text) ||
        !line.TryGetOption("boundary", boundary_path))
    {
        return Usage(line.Ok() ? StringView("--root and --boundary are required, and nothing else") : line.Error());
    }
    vse::io::Path root;
    if (!vse::io::Path::Parse(root_text, vse::io::NativePathStyle(), &root))
    {
        return Usage("--root is not a path");
    }
    gates::Report report;
    const bool fixture_root = root_text.Find("fixtures") != root_text.Length();

    // The library boundary table: the files that may include each header.
    List<Text> allowed_backtrace;
    List<Text> allowed_sentry;
    List<Text> allowed_ft2build;
    Text boundary_text = vsebuild::MakeText("");
    if (!gates::ReadTextAt(boundary_path, &boundary_text))
    {
        vse::out::PrintError("platform_neutral_check: cannot read %s\n", boundary_path.Data());
        return 2;
    }
    {
        const Text tagged = Tagged(boundary_text.View());
        List<StringView> boundary_lines;
        gates::Lines(tagged.View(), &boundary_lines);
        for (const StringView raw : boundary_lines)
        {
            const StringView entry = gates::Strip(raw);
            if (entry.Length() == 0 || entry[0] == '#')
            {
                continue;
            }
            List<StringView> parts;
            gates::Split(entry, '|', &parts);
            if (parts.Size() < 3)
            {
                report.Problem(vsebuild::Concat({"boundary entry needs header|path|reason: ", entry}).View());
                continue;
            }
            const StringView header = parts[0];
            const StringView path = parts[1];
            if (!vse::io::Exists(root.Join(path)) && !fixture_root)
            {
                report.Problem(vsebuild::Concat({"stale boundary entry (file missing): ", path}).View());
            }
            if (header == "backtrace.h")
            {
                allowed_backtrace.Push(vsebuild::MakeText(path));
            }
            else if (header == "sentry.h")
            {
                allowed_sentry.Push(vsebuild::MakeText(path));
            }
            else if (header == "ft2build.h")
            {
                allowed_ft2build.Push(vsebuild::MakeText(path));
            }
            else
            {
                report.Problem(vsebuild::Concat({"boundary entry names an unknown header: ", header}).View());
            }
        }
    }

    List<Text> bucket[8];  // the problems of each rule, reported in the order of the rules
    gates::CodeOptions code_options;

    // Rule 1.
    {
        static const StringView kExtensions[] = {".h", ".hpp", ".cpp", ".cc", ".mm"};
        List<Text> neutral_files;
        if (!gates::ListSources(root, "engine/foundation/debug;tests/debug", kExtensions, 5, &neutral_files))
        {
            vse::out::PrintError("platform_neutral_check: cannot read the tree under %s\n", root_text.Data());
            return 2;
        }
        for (const Text& file : neutral_files)
        {
            const StringView f = file.View();
            if (PlatformSpecificName(f))
            {
                continue;
            }
            Text whole = vsebuild::MakeText("");
            if (!gates::ReadText(root, f, &whole))
            {
                vse::out::PrintError("platform_neutral_check: cannot read %s\n", file.CStr());
                return 2;
            }
            const Text tagged = Tagged(whole.View());
            List<StringView> lines;
            gates::Lines(tagged.View(), &lines);
            gates::CodeLines stripper;
            for (usize n = 0; n < lines.Size(); ++n)
            {
                Text code = vsebuild::MakeText("");
                if (!stripper.Next(lines[n], code_options, &code))
                {
                    continue;
                }
                if (IncludesPlatformHeader(code.View()))
                {
                    Add(&bucket[1], f, n, "platform header in a neutral file: ", lines[n]);
                }
                if (code.View().Find("/proc") != code.Length())
                {
                    Add(&bucket[1], f, n, "/proc path in a neutral file: ", lines[n]);
                }
                Text blanked = vsebuild::MakeText("");
                gates::StripStringLiterals(code.View(), &blanked);
                if (HasPlatformName(blanked.View()))
                {
                    Add(&bucket[1], f, n, "platform type or constant in a neutral file: ", lines[n]);
                }
            }
        }
    }

    // Rules 2 to 7 read every file once.
    static const StringView kAllExtensions[] = {".h", ".hpp", ".cpp", ".cc", ".inl", ".mm", ".m"};
    List<Text> all_files;
    if (!gates::ListSources(root, "engine;game;tools;tests", kAllExtensions, 7, &all_files))
    {
        vse::out::PrintError("platform_neutral_check: cannot read the tree under %s\n", root_text.Data());
        return 2;
    }
    for (const Text& file : all_files)
    {
        const StringView f = file.View();
        if (IsFixture(f))
        {
            continue;
        }
        const bool header = f.EndsWith(".h") || f.EndsWith(".hpp") || f.EndsWith(".inl");
        const bool rule3 = header && f != "engine/foundation/log/assert.h";
        const bool rule4 = !f.StartsWith("tests/windows/discovery/");
        const bool rule5 = f.StartsWith("game/");
        const bool rule6 = f.Find("/generated/") == f.Length() && !f.StartsWith("tests/windows/discovery/") &&
                           f != "engine/foundation/build_defs.h";
        const bool mac_dir = f.StartsWith("macos/") || f.Find("/macos/") != f.Length() ||
                             f.StartsWith("engine/rhi/metal/");
        const bool rule7 = !mac_dir;
        if (rule7 && (f.EndsWith(".m") || f.EndsWith(".mm")))
        {
            bucket[7].Push(vsebuild::Concat(
                {f, ": an Objective-C or Objective-C++ file outside the macOS directories (a macos/ folder, "
                    "engine/rhi/metal/)"}));
        }
        Text whole = vsebuild::MakeText("");
        if (!gates::ReadText(root, f, &whole))
        {
            vse::out::PrintError("platform_neutral_check: cannot read %s\n", file.CStr());
            return 2;
        }
        const Text tagged = Tagged(whole.View());
        List<StringView> lines;
        gates::Lines(tagged.View(), &lines);
        gates::CodeLines stripper;
        bool seen_wrapper = false;
        bool windowed = false;
        List<usize> entry_lines;
        for (usize n = 0; n < lines.Size(); ++n)
        {
            Text code_text = vsebuild::MakeText("");
            if (!stripper.Next(lines[n], code_options, &code_text))
            {
                continue;
            }
            const StringView code = code_text.View();
            // Rule 2.
            {
                const StringView which = LibraryIncluded(code);
                if (which.Length() > 0)
                {
                    const List<Text>& list = which == "backtrace" ? allowed_backtrace
                                             : which == "sentry"  ? allowed_sentry
                                                                  : allowed_ft2build;
                    bool listed = false;
                    for (const Text& p : list)
                    {
                        listed = listed || p.View() == f;
                    }
                    if (!listed)
                    {
                        Add(&bucket[2], f, n,
                            vsebuild::Concat(
                                {"includes ", which, ".h, which only its one implementation file may include: "})
                                .View(),
                            lines[n]);
                    }
                }
            }
            // Rule 3.
            if (rule3)
            {
                const StringView macro = ConfigMacroUsed(code);
                if (macro.Length() > 0)
                {
                    Add(&bucket[3], f, n,
                        vsebuild::Concat(
                            {macro, " depends on a per-translation-unit setting and is not allowed in a header: "})
                            .View(),
                        lines[n]);
                }
            }
            // Rule 4.
            if (rule4)
            {
                StringView quoted;
                if (QuotedTarget(code, &quoted) &&
                    (quoted == "win32.h" || quoted.EndsWith("/win32.h") || quoted == "rhi/dx12/d3d12_api.h"))
                {
                    seen_wrapper = true;
                }
                else
                {
                    Text h = vsebuild::MakeText("");
                    if (WindowsSdkInclude(code, &h) && IsWindowsSdkName(h.View()))
                    {
                        StringView why;
                        if (!InWindowsDirectory(f))
                        {
                            why = "a Windows SDK header outside the Windows directories";
                        }
                        else if (h.View() == "windows")
                        {
                            if (f != "engine/foundation/os/windows/win32.h")
                            {
                                why =
                                    "<windows.h> outside engine/foundation/os/windows/win32.h; include that wrapper instead";
                            }
                        }
                        else if (h.View().StartsWith("d3d12") || h.View().StartsWith("dxgi") ||
                                 h.View().StartsWith("d3dcommon") || h.View().StartsWith("d3dcompiler") ||
                                 h.View().StartsWith("dxcapi"))
                        {
                            if (f != "engine/rhi/dx12/d3d12_api.h")
                            {
                                why =
                                    "a D3D12 or DXGI header outside engine/rhi/dx12/d3d12_api.h; include that wrapper instead";
                            }
                        }
                        else if (!seen_wrapper)
                        {
                            why =
                                "a Windows SDK header before engine/foundation/os/windows/win32.h; include the wrapper first";
                        }
                        if (why.Length() > 0)
                        {
                            Add(&bucket[4], f, n, vsebuild::Concat({why, ": "}).View(), lines[n]);
                        }
                    }
                }
            }
            // Rule 5.
            if (rule5)
            {
                StringView quoted;
                if (QuotedTarget(code, &quoted) &&
                    (quoted == "platform/window_host.h" || quoted == "platform/window.h"))
                {
                    windowed = true;
                }
                if (DefinesEntryPoint(code))
                {
                    entry_lines.Push(n);
                }
            }
            // Rule 6.
            if (rule6)
            {
                const StringView raw = RawDefineUsed(code);
                if (raw.Length() > 0)
                {
                    Add(&bucket[6], f, n,
                        vsebuild::Concat(
                            {"a raw compiler or system macro (", raw,
                             "); use ENGINE_PLATFORM_*, ENGINE_COMPILER_*, ENGINE_ARCH_* or ENGINE_SANITIZER_* from "
                             "build_defs.h: "})
                            .View(),
                        gates::Strip(lines[n]));
                }
            }
            // Rule 7.
            if (rule7 && IncludesAppleHeader(code))
            {
                Add(&bucket[7], f, n, "an Apple header outside the macOS directories: ", lines[n]);
            }
        }
        if (windowed)
        {
            for (const usize n : entry_lines)
            {
                Add(&bucket[5], f, n,
                    "a windowed program defines its own entry point; write ENGINE_WINDOWED_PROGRAM(EngineMain) (platform/entry_point.h)",
                    "");
            }
        }
    }

    for (const List<Text>& rule : bucket)
    {
        for (const Text& problem : rule)
        {
            report.Problem(problem.View());
        }
    }
    if (report.Count() > 0)
    {
        vse::out::PrintError("platform_neutral_check: %zu violation(s)\n", report.Count());
        return 1;
    }
    vse::out::Print("platform_neutral_check: ok\n");
    return 0;
}
