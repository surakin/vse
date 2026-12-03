// file_access_check: the file access gate (Phase 9 Day 124). A C++ program since Phase 29 Day 527 (it was check.cmake,
// run with cmake -P; the two gave the same report on the tree and on every fixture before the script was deleted).
//
//   file_access_check --root <tree> [--allowlist <file>]
//
// No C or C++ file under engine/, game/, tools/ or tests/ may call the operating system's file or directory API
// directly (fopen, open, opendir, readdir, stat, mkdir, rename, unlink, realpath, getcwd, access, ... or
// std::ifstream/ofstream/filesystem): files go through io::File, io::Path and io::Directory (engine/foundation/io), and
// the tools and tests through the same layer. Exempt: lines between `// SIGNAL-SAFE-BEGIN` and `// SIGNAL-SAFE-END`
// (they run inside a crashing process and cannot allocate), member calls (`x.open(...)`, `p->stat(...)`), comments and
// string literals, and the files in the allow list, each with a reason. A stale allow-list entry (it no longer exempts
// anything) fails the gate, so the list only shrinks. Calls on something already open (read, write, close, fstat,
// lseek, fsync, fwrite to stderr) are not path access: opening is what is gated.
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

// POSIX and C library names, then (Phase 13 Day 150) the Win32 and Microsoft C runtime file functions.
const char* const kNames[] = {
    "fopen",
    "fdopen",
    "freopen",
    "tmpfile",
    "open",
    "openat",
    "creat",
    "opendir",
    "fdopendir",
    "readdir",
    "closedir",
    "stat",
    "lstat",
    "statx",
    "fstatat",
    "mkdir",
    "mkdirat",
    "rmdir",
    "rename",
    "renameat",
    "renameat2",
    "unlink",
    "unlinkat",
    "remove",
    "realpath",
    "getcwd",
    "chdir",
    "access",
    "faccessat",
    "readlink",
    "readlinkat",
    "symlink",
    "symlinkat",
    "link",
    "linkat",
    "truncate",
    "mkstemp",
    "mkdtemp",
    "nftw",
    "ftw",
    "chmod",
    "fchmodat",
    "chown",
    "utimes",
    "utimensat",
    "memfd_create",
    "CreateFileW",
    "CreateFileA",
    "CreateFile2",
    "FindFirstFileW",
    "FindFirstFileA",
    "FindFirstFileExW",
    "FindFirstFileExA",
    "FindNextFileW",
    "FindNextFileA",
    "MoveFileW",
    "MoveFileA",
    "MoveFileExW",
    "MoveFileExA",
    "ReplaceFileW",
    "ReplaceFileA",
    "DeleteFileW",
    "DeleteFileA",
    "CopyFileW",
    "CopyFileA",
    "CopyFile2",
    "CreateDirectoryW",
    "CreateDirectoryA",
    "RemoveDirectoryW",
    "RemoveDirectoryA",
    "GetFileAttributesW",
    "GetFileAttributesA",
    "GetFileAttributesExW",
    "SetFileAttributesW",
    "GetFullPathNameW",
    "GetFullPathNameA",
    "GetFinalPathNameByHandleW",
    "GetTempPathW",
    "GetTempPathA",
    "GetTempPath2W",
    "GetCurrentDirectoryW",
    "SetCurrentDirectoryW",
    "_wfopen",
    "_wfopen_s",
    "fopen_s",
    "_open",
    "_wopen",
    "_sopen_s",
    "_wsopen_s",
    "_unlink",
    "_wunlink",
    "_mkdir",
    "_wmkdir",
    "_rmdir",
    "_wrmdir",
    "_stat",
    "_wstat",
    "_stat64",
    "_wstat64",
    "_access",
    "_waccess",
    "_findfirst",
    "_wfindfirst",
    "_chdir",
    "_wchdir",
    "_getcwd",
    "_wgetcwd",
};

bool IsBlank(char c)
{
    return c == ' ' || c == '\t';
}

// `std::(ifstream|ofstream|fstream|filesystem)|<fstream>|<filesystem>`
bool HasStream(StringView l)
{
    static const char* const kStreams[] = {"std::ifstream",   "std::ofstream", "std::fstream",
                                           "std::filesystem", "<fstream>",     "<filesystem>"};
    for (const char* s : kStreams)
    {
        if (l.Find(StringView(s)) != l.Length())
        {
            return true;
        }
    }
    return false;
}

bool StartsWithLineComment(StringView l)
{
    usize i = 0;
    while (i < l.Length() && IsBlank(l[i]))
    {
        ++i;
    }
    return l.Substring(i).StartsWith("//");
}

int Usage(StringView detail)
{
    vse::out::PrintError("file_access_check: %.*s\nusage: file_access_check --root <tree> [--allowlist <file>]\n",
                         static_cast<int>(detail.Length()), detail.Data());
    return 64;
}

}  // namespace

int main(int argc, char** argv)
{
    static const vse::os::CommandLineOption options[] = {{"root", true}, {"allowlist", true}};
    const vse::os::CommandLine<vse::HeapAllocator> line(vse::HeapAllocator::Default(), argc, argv,
                                                        vse::Span<const vse::os::CommandLineOption>(options, 2));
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
        default_allowlist = vsebuild::Concat({root_text, "/tools/file_access_check/allowlist.txt"});
        allowlist_path = default_allowlist.View();
    }
    gates::Report report;
    gates::AllowList allow;
    allow.Load(allowlist_path, &report);

    static const StringView kExtensions[] = {".h", ".hpp", ".cpp", ".cc", ".inl", ".mm", ".m", ".c"};
    List<Text> files;
    if (!gates::ListSources(root, "engine;game;tools;tests", kExtensions, 8, &files))
    {
        vse::out::PrintError("file_access_check: cannot read the tree under %s\n", root_text.Data());
        return 2;
    }
    static const char* const kPrefixes[] = {"::", "std::"};
    usize scanned = 0;
    for (const Text& file : files)
    {
        const StringView f = file.View();
        if (f.Find("/fixtures/") != f.Length() || f.Find("/generated/") != f.Length())
        {
            continue;  // data for the tools' own tests, and generated protocol code
        }
        ++scanned;
        const int entry = allow.Find(f);
        Text whole = vsebuild::MakeText("");
        if (!gates::ReadText(root, f, &whole))
        {
            vse::out::PrintError("file_access_check: cannot read %s\n", file.CStr());
            return 2;
        }
        List<StringView> lines;
        gates::Lines(whole.View(), &lines);
        gates::CodeLines stripper;
        bool in_safe = false;
        for (usize n = 0; n < lines.Size(); ++n)
        {
            const StringView l = lines[n];
            if (l.Find("SIGNAL-SAFE-BEGIN") != l.Length())
            {
                in_safe = true;
                continue;
            }
            if (l.Find("SIGNAL-SAFE-END") != l.Length())
            {
                in_safe = false;
                continue;
            }
            gates::CodeOptions code_options;
            code_options.strip_strings = true;
            Text code = vsebuild::MakeText("");
            if (!stripper.Next(l, code_options, &code))
            {
                continue;
            }
            // #include <fstream> is a violation too, but the stream pattern must see the <...>: it looks at the
            // unstripped line.
            const bool hit = gates::HasCall(code.View(), kNames, sizeof(kNames) / sizeof(kNames[0]), ".>", kPrefixes,
                                            2) ||
                             (HasStream(l) && !StartsWithLineComment(l));
            if (!hit || in_safe)
            {
                continue;
            }
            if (entry >= 0)
            {
                allow.entries[static_cast<usize>(entry)].used = true;
                continue;
            }
            char number[24];
            vse::FormatTo(number, sizeof(number), "%zu", n + 1);
            report.Problem(
                vsebuild::Concat({f, ":", number,
                                  ": direct file access; use io::File, io::Path or io::Directory (or add the file to "
                                  "tools/file_access_check/allowlist.txt with a reason): ",
                                  gates::Strip(l)})
                    .View());
        }
    }
    for (const gates::AllowList::Entry& e : allow.entries)
    {
        if (!e.used)
        {
            report.Problem(vsebuild::Concat({allow.Path(), ": stale entry ", e.path.View(),
                                             ": nothing in it makes a direct file access any more; remove it"})
                               .View());
        }
    }
    if (report.Count() > 0)
    {
        vse::out::PrintError("file_access_check: %zu problem(s)\n", report.Count());
        return 1;
    }
    vse::out::Print("file_access_check: %zu files clean\n", scanned);
    return 0;
}
