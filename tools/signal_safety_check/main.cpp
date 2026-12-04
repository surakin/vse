// signal_safety_check: the signal-safety gate (Phase 7 Day 97). A C++ program since Phase 29 Day 528 (it was
// check.cmake, run with cmake -P; the two gave the same report on the tree and on every fixture before the script was
// deleted).
//
//   signal_safety_check --root <tree>
//
// Code that runs inside a crashing process (the signal recorder, the crash report writer, the log ring reader) may
// call only raw system calls, atomics and a few memory functions: no allocation, no stdio formatting, no locks, no
// engine log. Such code sits between the marker comments `// SIGNAL-SAFE-BEGIN` and `// SIGNAL-SAFE-END`; between them
// these are forbidden: malloc calloc realloc free new delete, the printf family, FILE I/O, strdup, mutex and lock types
// (the standard ones and the sync wrappers), the mem and format wrappers, Log(, and `std::` names other than the
// allowed few (atomic, atomic_thread_fence, memory_order_*, memset, memcpy, strlen, strncmp, strchr).
// On Windows "signal-safe" means code that runs inside a crashed process's exception handler (the vectored or
// unhandled-exception filter): the heap and the loader lock may be held by the thread that crashed, so the same rules
// apply and these Win32 and C runtime names are forbidden too: HeapAlloc HeapReAlloc HeapFree LocalAlloc LocalFree
// GlobalAlloc GlobalFree CoTaskMemAlloc, EnterCriticalSection LeaveCriticalSection AcquireSRWLock* ReleaseSRWLock*
// (and the TryEnter/TryAcquire forms), wsprintf* swprintf _snprintf _snwprintf sprintf_s _vsnprintf, FormatMessage*,
// _wfopen fopen_s, OutputDebugString* (it takes a lock and allocates), LoadLibrary* (the loader lock). WriteFile,
// VirtualAlloc and the interlocked functions stay allowed. An unbalanced marker is also an error.
//
// Exit status: 0 clean; 1 violations; 2 a file or directory could not be read; 64 wrong arguments.
#include "gate_support.h"

#include "cstr/format.h"
#include "log/output.h"

namespace
{

using gates::List;
using gates::StringView;
using gates::Text;
using vse::usize;

const char* const kForbidden[] = {"malloc",
                                  "calloc",
                                  "realloc",
                                  "free",
                                  "strdup",
                                  "printf",
                                  "snprintf",
                                  "sprintf",
                                  "vsnprintf",
                                  "vprintf",
                                  "fprintf",
                                  "fopen",
                                  "fclose",
                                  "fwrite",
                                  "fread",
                                  "fputs",
                                  "puts",
                                  "new",
                                  "delete",
                                  "pthread_mutex_lock",
                                  "pthread_mutex_unlock",
                                  "mutex",
                                  "lock_guard",
                                  "unique_lock",
                                  "scoped_lock",
                                  "condition_variable",
                                  "Mutex",
                                  "RecursiveMutex",
                                  "LockGuard",
                                  "UniqueLock",
                                  "ConditionVariable",
                                  "MemAllocate",
                                  "MemAllocateZeroed",
                                  "MemReallocate",
                                  "MemFree",
                                  "FormatTo",
                                  "VFormatTo",
                                  "WFormatTo"};

const char* const kWinForbidden[] = {"HeapAlloc",
                                     "HeapReAlloc",
                                     "HeapFree",
                                     "LocalAlloc",
                                     "LocalReAlloc",
                                     "LocalFree",
                                     "GlobalAlloc",
                                     "GlobalReAlloc",
                                     "GlobalFree",
                                     "CoTaskMemAlloc",
                                     "EnterCriticalSection",
                                     "TryEnterCriticalSection",
                                     "LeaveCriticalSection",
                                     "AcquireSRWLockExclusive",
                                     "AcquireSRWLockShared",
                                     "TryAcquireSRWLockExclusive",
                                     "TryAcquireSRWLockShared",
                                     "ReleaseSRWLockExclusive",
                                     "ReleaseSRWLockShared",
                                     "wsprintfA",
                                     "wsprintfW",
                                     "wvsprintfA",
                                     "wvsprintfW",
                                     "swprintf",
                                     "_snprintf",
                                     "_snwprintf",
                                     "sprintf_s",
                                     "swprintf_s",
                                     "_vsnprintf",
                                     "_vsnwprintf",
                                     "FormatMessageA",
                                     "FormatMessageW",
                                     "_wfopen",
                                     "fopen_s",
                                     "_wfopen_s",
                                     "OutputDebugStringA",
                                     "OutputDebugStringW",
                                     "LoadLibraryA",
                                     "LoadLibraryW",
                                     "LoadLibraryExA",
                                     "LoadLibraryExW"};

template <usize N> bool InSet(const char* const (&set)[N], StringView token)
{
    return gates::InList(set, N, token);
}

// The first maximal identifier run of `code` that is one of `set`, or an empty view: the script's
// `(^|[^A-Za-z0-9_])(a|b|...)([^A-Za-z0-9_]|$)` and its first match.
template <usize N> StringView FirstToken(StringView code, const char* const (&set)[N])
{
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
        const StringView token = code.Substring(i, end - i);
        if (InSet(set, token))
        {
            return token;
        }
        i = end;
    }
    return StringView();
}

// `(^|[^A-Za-z0-9_])Log[ \t]*\(`
bool CallsLog(StringView code)
{
    usize at = 0;
    while (at < code.Length())
    {
        const usize found = code.Substring(at).Find("Log");
        if (found == code.Length() - at)
        {
            return false;
        }
        const usize start = at + found;
        usize k = start + 3;
        while (k < code.Length() && (code[k] == ' ' || code[k] == '\t'))
        {
            ++k;
        }
        if ((start == 0 || !gates::IsIdentifierChar(code[start - 1])) && k < code.Length() && code[k] == '(')
        {
            return true;
        }
        at = start + 1;
    }
    return false;
}

bool IsLowerOrUnderscore(char c)
{
    return (c >= 'a' && c <= 'z') || c == '_';
}

// `^std::(atomic|atomic_thread_fence|memory_order_[a-z_]+|memset|memcpy|strlen|strncmp|strchr)$`, given the name after
// `std::`.
bool IsAllowedStd(StringView name)
{
    if (name == "atomic" || name == "atomic_thread_fence" || name == "memset" || name == "memcpy" || name == "strlen" ||
        name == "strncmp" || name == "strchr")
    {
        return true;
    }
    if (!name.StartsWith("memory_order_") || name.Length() == 13)
    {
        return false;
    }
    for (usize i = 13; i < name.Length(); ++i)
    {
        if (!IsLowerOrUnderscore(name[i]))
        {
            return false;
        }
    }
    return true;
}

// The last `std::name` of `code` whose name is not allowed (the script's MATCHALL of `std::([A-Za-z_0-9]+)`), as the
// text `std::name`; empty when none.
Text LastForbiddenStd(StringView code)
{
    Text last = vsebuild::MakeText("");
    usize i = 0;
    while (i < code.Length())
    {
        const usize found = code.Substring(i).Find("std::");
        if (found == code.Length() - i)
        {
            break;
        }
        const usize name_start = i + found + 5;
        usize end = name_start;
        while (end < code.Length() && gates::IsIdentifierChar(code[end]))
        {
            ++end;
        }
        if (end == name_start)
        {
            i = i + found + 1;
            continue;
        }
        const StringView name = code.Substring(name_start, end - name_start);
        if (!IsAllowedStd(name))
        {
            last = vsebuild::Concat({"std::", name});
        }
        i = end;
    }
    return last;
}

// `=[ \t]*delete` removed (a deleted function is not the delete operator).
Text RemoveDeleted(StringView code)
{
    Text out = vsebuild::MakeText("");
    usize i = 0;
    while (i < code.Length())
    {
        if (code[i] == '=')
        {
            usize k = i + 1;
            while (k < code.Length() && (code[k] == ' ' || code[k] == '\t'))
            {
                ++k;
            }
            if (code.Substring(k).StartsWith("delete"))
            {
                i = k + 6;
                continue;
            }
        }
        out.Append(code[i]);
        ++i;
    }
    return out;
}

}  // namespace

int main(int argc, char** argv)
{
    gates::GateArguments args;
    int status = 0;
    if (!gates::ParseGateArguments("signal_safety_check", argc, argv, &args, &status))
    {
        return status;
    }
    gates::Report report;

    static const StringView kExtensions[] = {".h", ".cpp", ".cc", ".inl", ".mm"};
    List<Text> files;
    if (!gates::ListSources(args.root, "engine;game", kExtensions, 5, &files))
    {
        vse::out::PrintError("signal_safety_check: cannot read the tree under %s\n", args.root_text.CStr());
        return 2;
    }
    usize regions = 0;
    for (const Text& file : files)
    {
        const StringView f = file.View();
        Text whole = vsebuild::MakeText("");
        if (!gates::ReadText(args.root, f, &whole))
        {
            vse::out::PrintError("signal_safety_check: cannot read %s\n", file.CStr());
            return 2;
        }
        List<StringView> lines;
        gates::Lines(whole.View(), &lines);
        bool inside = false;
        usize begin_line = 0;
        char number[24];
        for (usize n = 0; n < lines.Size(); ++n)
        {
            // The script read the line with `;`, `[` and `]` tagged, and showed it with the tags put back.
            const Text l = gates::TagText(lines[n]);
            vse::FormatTo(number, sizeof(number), "%zu", n + 1);
            if (l.View().Find("// SIGNAL-SAFE-BEGIN") != l.Length())
            {
                if (inside)
                {
                    char begun[24];
                    vse::FormatTo(begun, sizeof(begun), "%zu", begin_line);
                    report.Problem(
                        vsebuild::Concat({f, ":", number, ": SIGNAL-SAFE-BEGIN inside a region begun at line ", begun})
                            .View());
                }
                inside = true;
                begin_line = n + 1;
                ++regions;
                continue;
            }
            if (l.View().Find("// SIGNAL-SAFE-END") != l.Length())
            {
                if (!inside)
                {
                    report.Problem(vsebuild::Concat({f, ":", number, ": SIGNAL-SAFE-END without a begin"}).View());
                }
                inside = false;
                continue;
            }
            if (!inside)
            {
                continue;
            }
            Text code = vsebuild::MakeText("");
            gates::StripStringLiterals(l.View(), &code);
            const usize slashes = code.View().Find("//");
            if (slashes != code.Length())
            {
                code = vsebuild::MakeText(code.View().Substring(0, slashes));
            }
            code = RemoveDeleted(code.View());
            Text why = vsebuild::MakeText(FirstToken(code.View(), kForbidden));
            if (why.Length() == 0)
            {
                why = vsebuild::MakeText(FirstToken(code.View(), kWinForbidden));
            }
            if (why.Length() == 0 && CallsLog(code.View()))
            {
                why = vsebuild::MakeText("Log");
            }
            if (why.Length() == 0)
            {
                why = LastForbiddenStd(code.View());
            }
            if (why.Length() != 0)
            {
                const Text shown = gates::ReplaceAll(
                    gates::ReplaceAll(gates::ReplaceAll(l.View(), "<LB>", "[").View(), "<RB>", "]").View(), "<SEMI>",
                    ";");
                report.Problem(vsebuild::Concat({f, ":", number, ": '", why.View(),
                                                 "' in signal-safe code: ", gates::Strip(shown.View())})
                                   .View());
            }
        }
        if (inside)
        {
            char begun[24];
            vse::FormatTo(begun, sizeof(begun), "%zu", begin_line);
            report.Problem(vsebuild::Concat({f, ": SIGNAL-SAFE-BEGIN at line ", begun, " is never closed"}).View());
        }
    }
    if (regions == 0)
    {
        report.Problem(vsebuild::Concat({"signal_safety_check: no SIGNAL-SAFE region found under ",
                                         args.root_text.View(), "; the markers have been lost"})
                           .View());
    }
    if (report.Count() > 0)
    {
        vse::out::PrintError("signal_safety_check: %zu violation(s)\n", report.Count());
        return 1;
    }
    vse::out::Print("signal_safety_check: %zu region(s) clean\n", regions);
    return 0;
}
