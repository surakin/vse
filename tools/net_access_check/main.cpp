// net_access_check: the network access gate (Phase 20). A C++ program since Phase 29 Day 527 (it was check.cmake, run
// with cmake -P; the two gave the same report on the tree and on every fixture before the script was deleted).
//
//   net_access_check --root <tree> [--allowlist <file>]
//
// Raw socket calls (socket, bind, connect, send, recv, epoll, poll, getaddrinfo, ...) and the socket headers
// (sys/socket.h, netinet/*.h, winsock2.h, ...) belong to the per-OS backend directories of engine/net (linux, posix,
// windows, macos) and nowhere else: all other code goes through net::Socket. Exempt: those backends, member calls,
// comments and string literals, SIGNAL-SAFE regions, fixtures and generated code, and the files in the allow list
// (`path|reason`). A stale allow-list entry fails the gate, so the list only shrinks.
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

const char* const kNames[] = {
    "socket",
    "socketpair",
    "bind",
    "connect",
    "listen",
    "accept",
    "accept4",
    "send",
    "recv",
    "sendto",
    "recvfrom",
    "sendmsg",
    "recvmsg",
    "sendmmsg",
    "recvmmsg",
    "getsockopt",
    "setsockopt",
    "getsockname",
    "getpeername",
    "shutdown",
    "getaddrinfo",
    "freeaddrinfo",
    "getnameinfo",
    "gethostbyname",
    "gethostbyaddr",
    "epoll_create",
    "epoll_create1",
    "epoll_ctl",
    "epoll_wait",
    "epoll_pwait",
    "kqueue",
    "kevent",
    "closesocket",
    "ioctlsocket",
    "if_nametoindex",
    "if_indextoname",
    "getifaddrs",
    "freeifaddrs",
    "inet_aton",
    "sendfile",
    "sockatmark",
    "inet_pton",
    "inet_ntop",
    "inet_addr",
    "inet_ntoa",
    "htons",
    "ntohs",
    "htonl",
    "ntohl",
    "select",
    "WSAStartup",
    "WSACleanup",
    "WSASocketW",
    "WSASocketA",
    "WSAGetLastError",
    "WSAPoll",
    "WSASend",
    "WSARecv",
    "WSASendTo",
    "WSARecvFrom",
    "WSAIoctl",
    "WSAConnect",
    "WSAAccept",
    "WSAEventSelect",
    "WSAWaitForMultipleEvents",
    "WSACreateEvent",
    "GetAddrInfoW",
    "GetAddrInfoExW",
    "FreeAddrInfoW",
    "FreeAddrInfoExW",
    "WSAAddressToStringW",
    "WSAStringToAddressW",
    "ConvertInterfaceNameToLuidA",
    "ConvertInterfaceNameToLuidW",
};

// `^engine/net/(linux|posix|windows|macos)/`
bool IsBackend(StringView f)
{
    static const char* const kDirs[] = {"engine/net/linux/", "engine/net/posix/", "engine/net/windows/",
                                        "engine/net/macos/"};
    for (const char* d : kDirs)
    {
        if (f.StartsWith(d))
        {
            return true;
        }
    }
    return false;
}

bool IsBlank(char c)
{
    return c == ' ' || c == '\t';
}

const char* const kHeaders[] = {"sys/socket.h", "sys/epoll.h", "sys/event.h", "sys/un.h",   "arpa/inet.h",
                                "netdb.h",      "net/if.h",    "ifaddrs.h",   "winsock2.h", "ws2tcpip.h",
                                "mswsock.h",    "iphlpapi.h",  "afunix.h"};

// `^[ \t]*#[ \t]*include[ \t]*[<"](header)[>"]` with `netinet/[A-Za-z0-9_]+\.h` among the headers.
bool IncludesSocketHeader(StringView l)
{
    usize i = 0;
    while (i < l.Length() && IsBlank(l[i]))
    {
        ++i;
    }
    if (i >= l.Length() || l[i] != '#')
    {
        return false;
    }
    ++i;
    while (i < l.Length() && IsBlank(l[i]))
    {
        ++i;
    }
    if (!l.Substring(i).StartsWith("include"))
    {
        return false;
    }
    i += 7;
    while (i < l.Length() && IsBlank(l[i]))
    {
        ++i;
    }
    if (i >= l.Length() || (l[i] != '<' && l[i] != '"'))
    {
        return false;
    }
    ++i;
    // The closing character is the first `>` or `"` after the name.
    usize end = i;
    while (end < l.Length() && l[end] != '>' && l[end] != '"')
    {
        ++end;
    }
    if (end >= l.Length())
    {
        return false;
    }
    const StringView name = l.Substring(i, end - i);
    if (gates::InList(kHeaders, sizeof(kHeaders) / sizeof(kHeaders[0]), name))
    {
        return true;
    }
    if (name.StartsWith("netinet/") && name.EndsWith(".h") && name.Length() > 10)
    {
        for (usize k = 8; k + 2 < name.Length(); ++k)
        {
            if (!gates::IsIdentifierChar(name[k]))
            {
                return false;
            }
        }
        return true;
    }
    return false;
}

int Usage(StringView detail)
{
    vse::out::PrintError("net_access_check: %.*s\nusage: net_access_check --root <tree> [--allowlist <file>]\n",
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
        default_allowlist = vsebuild::Concat({root_text, "/tools/net_access_check/allowlist.txt"});
        allowlist_path = default_allowlist.View();
    }
    gates::Report report;
    gates::AllowList allow;
    allow.Load(allowlist_path, &report);

    static const StringView kExtensions[] = {".h", ".hpp", ".cpp", ".cc", ".inl", ".mm", ".m", ".c"};
    List<Text> files;
    if (!gates::ListSources(root, "engine;game;tools;tests", kExtensions, 8, &files))
    {
        vse::out::PrintError("net_access_check: cannot read the tree under %s\n", root_text.Data());
        return 2;
    }
    static const char* const kPrefixes[] = {"::", "std::"};
    usize scanned = 0;
    for (const Text& file : files)
    {
        const StringView f = file.View();
        if (IsBackend(f) || f.Find("/fixtures/") != f.Length() || f.Find("/generated/") != f.Length())
        {
            continue;  // data for the tools' own tests, and generated protocol code
        }
        ++scanned;
        const int entry = allow.Find(f);
        Text whole = vsebuild::MakeText("");
        if (!gates::ReadText(root, f, &whole))
        {
            vse::out::PrintError("net_access_check: cannot read %s\n", file.CStr());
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
            // The socket headers are looked for on the unstripped line (the name is inside `<...>` or quotes).
            const bool hit = gates::HasCall(code.View(), kNames, sizeof(kNames) / sizeof(kNames[0]), ".>", kPrefixes,
                                            2) ||
                             IncludesSocketHeader(l);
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
            report.Problem(vsebuild::Concat({f, ":", number,
                                             ": direct socket access; use net::Socket (or add the file to "
                                             "tools/net_access_check/allowlist.txt with a reason): ",
                                             gates::Strip(l)})
                               .View());
        }
    }
    for (const gates::AllowList::Entry& e : allow.entries)
    {
        if (!e.used)
        {
            report.Problem(vsebuild::Concat({allow.Path(), ": stale entry ", e.path.View(),
                                             ": nothing in it makes a direct socket call any more; remove it"})
                               .View());
        }
    }
    if (report.Count() > 0)
    {
        vse::out::PrintError("net_access_check: %zu problem(s)\n", report.Count());
        return 1;
    }
    vse::out::Print("net_access_check: %zu files clean\n", scanned);
    return 0;
}
