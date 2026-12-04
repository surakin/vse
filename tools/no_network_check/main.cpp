// no_network_check: fails if a built binary links a network or TLS library or imports their functions (Phase 29 Day
// 529; the crash handler must not be able to upload anything, PLAN.md assumption #20). It was
// tests/debug/check_no_network.cmake and its macOS and Windows forms, run with cmake -P.
//
//   no_network_check --kind elf|macho|coff --binary <file> [--dump-tool <program>]
//   no_network_check --kind elf|macho|coff --text <file>     (the text of the tools' output: to test the check itself)
//
// elf reads `readelf -d` and `readelf --dyn-syms --wide`; macho reads `otool -L` and `nm -u`; coff reads the import
// table
// (`link /dump /imports` or `llvm-readobj --coff-imports`, the tool given by --dump-tool) and the binary's own strings,
// ASCII and UTF-16, so a library loaded by name at run time is found too. A missing tool is not a failure: the check
// says so and passes (the tests skip on that text).
//
// Exit status: 0 clean (or no tool); 1 a network library or function; 2 a file could not be read; 64 wrong arguments.
#include "gate_support.h"
#include "tool_test.h"

#include "log/output.h"
#include "os/command_line.h"

namespace
{

using gates::List;
using gates::StringView;
using gates::Text;
using vse::usize;

bool IsLowerOrUnderscore(char c)
{
    return (c >= 'a' && c <= 'z') || c == '_';
}

bool IsLetter(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

char Lower(char c)
{
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

// A literal followed by a greedy run of the letters a class allows (`curl_easy_[a-z_]+`: at least one; `ngtcp2[a-z_]*`:
// any).
enum class Tail
{
    None,
    LowerOneOrMore,  // [a-z_]+
    LowerAny,        // [a-z_]*
    LettersAny,      // [A-Za-z]*
    DigitsAny,       // [0-9]*
    OptionalAW       // [aw]?
};

struct Piece
{
    const char* literal;
    Tail tail;
};

// The length of `piece` at the start of `text`, or -1.
long MatchPiece(StringView text, const Piece& piece)
{
    if (!text.StartsWith(piece.literal))
    {
        return -1;
    }
    usize n = StringView(piece.literal).Length();
    switch (piece.tail)
    {
    case Tail::None: break;
    case Tail::LowerOneOrMore:
    case Tail::LowerAny:
    {
        const usize start = n;
        while (n < text.Length() && IsLowerOrUnderscore(text[n]))
        {
            ++n;
        }
        if (piece.tail == Tail::LowerOneOrMore && n == start)
        {
            return -1;
        }
        break;
    }
    case Tail::LettersAny:
        while (n < text.Length() && IsLetter(text[n]))
        {
            ++n;
        }
        break;
    case Tail::DigitsAny:
        while (n < text.Length() && text[n] >= '0' && text[n] <= '9')
        {
            ++n;
        }
        break;
    case Tail::OptionalAW:
        if (n < text.Length() && (text[n] == 'a' || text[n] == 'w'))
        {
            ++n;
        }
        break;
    }
    return static_cast<long>(n);
}

// The leftmost place in `text` where one of `pieces` matches (the first of them at that place); the matched text in
// `found`.
bool FindFirst(StringView text, const Piece* pieces, usize count, StringView* found)
{
    for (usize at = 0; at < text.Length(); ++at)
    {
        for (usize k = 0; k < count; ++k)
        {
            const long n = MatchPiece(text.Substring(at), pieces[k]);
            if (n >= 0)
            {
                *found = text.Substring(at, static_cast<usize>(n));
                return true;
            }
        }
    }
    return false;
}

bool ContainsCaseless(StringView text, StringView word)
{
    for (usize at = 0; at + word.Length() <= text.Length(); ++at)
    {
        usize k = 0;
        while (k < word.Length() && Lower(text[at + k]) == word[k])
        {
            ++k;
        }
        if (k == word.Length())
        {
            return true;
        }
    }
    return false;
}

// The lines of a text that contain `marker`.
void LinesWith(StringView text, StringView marker, List<StringView>* out)
{
    List<StringView> lines;
    gates::Lines(text, &lines);
    for (const StringView l : lines)
    {
        if (l.Find(marker) != l.Length())
        {
            out->Push(l);
        }
    }
}

int Fail(StringView binary, StringView what, StringView detail)
{
    vse::out::PrintError("error: %.*s %.*s: %.*s\n", static_cast<int>(binary.Length()), binary.Data(),
                         static_cast<int>(what.Length()), what.Data(), static_cast<int>(detail.Length()),
                         detail.Data());
    return 1;
}

int Clean(StringView binary, StringView what)
{
    vse::out::Print("%.*s: %.*s\n", static_cast<int>(binary.Length()), binary.Data(), static_cast<int>(what.Length()),
                    what.Data());
    return 0;
}

int NotFound(StringView tools, StringView binary)
{
    vse::out::Print("%.*s not found: cannot check %.*s\n", static_cast<int>(tools.Length()), tools.Data(),
                    static_cast<int>(binary.Length()), binary.Data());
    return 0;
}

// --- ELF
// ---------------------------------------------------------------------------------------------------------------

int CheckElf(StringView binary, StringView text_file)
{
    Text dynamic = vsebuild::MakeText("");
    Text symbols = vsebuild::MakeText("");
    if (text_file.Length() > 0)
    {
        if (!gates::ReadTextAt(text_file, &dynamic))
        {
            return 2;
        }
        symbols = vsebuild::MakeText(dynamic.View());  // the canned text holds both parts
    }
    else
    {
        List<Text> a;
        a.Push(vsebuild::MakeText("-d"));
        a.Push(vsebuild::MakeText(binary));
        gates::ToolRun first = gates::RunTool("readelf", a, true);
        if (first.code == -1)
        {
            return NotFound("readelf", binary);
        }
        List<Text> b;
        b.Push(vsebuild::MakeText("--dyn-syms"));
        b.Push(vsebuild::MakeText("--wide"));
        b.Push(vsebuild::MakeText(binary));
        gates::ToolRun second = gates::RunTool("readelf", b, true);
        if (first.code != 0 || second.code != 0)
        {
            vse::out::PrintError("error: readelf failed on %.*s\n", static_cast<int>(binary.Length()), binary.Data());
            return 1;
        }
        dynamic = vsebuild::MakeText(first.output.View());
        symbols = vsebuild::MakeText(second.output.View());
    }
    static const char* const kLibraries[] = {"libcurl",    "libssl",        "libcrypto",  "libgnutls",    "libnghttp",
                                             "libngtcp2",  "libmbedtls",    "libwolfssl", "libboringssl", "libwinhttp",
                                             "libwininet", "libwebsockets", "libssh2"};
    // Entries `Shared library: [<name>]`.
    StringView rest = dynamic.View();
    const StringView marker("Shared library: [");
    for (usize at = rest.Find(marker); at != rest.Length(); at = rest.Find(marker))
    {
        const usize close = rest.Substring(at).IndexOf(']');
        if (close == rest.Length() - at)
        {
            break;
        }
        const StringView entry = rest.Substring(at, close + 1);
        for (const char* library : kLibraries)
        {
            if (entry.Find(library) != entry.Length())
            {
                return Fail(binary, "links a network library", entry);
            }
        }
        rest = rest.Substring(at + close + 1);
    }
    // Only undefined symbols count: a sanitizer runtime defines interceptors with the names of libc's resolver calls.
    static const Piece kFunctions[] = {{"curl_easy_", Tail::LowerOneOrMore},
                                       {"SSL_connect", Tail::None},
                                       {"SSL_read", Tail::None},
                                       {"SSL_write", Tail::None},
                                       {"SSL_new", Tail::None},
                                       {"gnutls_handshake", Tail::None},
                                       {"getaddrinfo", Tail::None},
                                       {"gethostbyname", Tail::None}};
    List<StringView> undefined;
    LinesWith(symbols.View(), " UND ", &undefined);
    Text joined = vsebuild::MakeText("");
    for (const StringView l : undefined)
    {
        joined.Append(l);
        joined.Append('\n');
    }
    StringView found;
    if (FindFirst(joined.View(), kFunctions, sizeof(kFunctions) / sizeof(kFunctions[0]), &found))
    {
        return Fail(binary, "imports a network function", found);
    }
    return Clean(binary, "no network library, no network imports");
}

// --- Mach-O
// ------------------------------------------------------------------------------------------------------------

// `lib(curl|ssl|...)[.0-9]*\.dylib` at the start of `text`: the length, or -1.
long MatchDylib(StringView text)
{
    static const Piece kNames[] = {
        {"libcurl", Tail::None},       {"libssl", Tail::None},         {"libcrypto", Tail::None},
        {"libgnutls", Tail::None},     {"libnghttp", Tail::DigitsAny}, {"libngtcp2", Tail::LowerAny},
        {"libmbedtls", Tail::None},    {"libwolfssl", Tail::None},     {"libboringssl", Tail::None},
        {"libwebsockets", Tail::None}, {"libssh2", Tail::None}};
    for (const Piece& name : kNames)
    {
        const long n = MatchPiece(text, name);
        if (n < 0)
        {
            continue;
        }
        usize end = static_cast<usize>(n);
        while (end < text.Length() && (text[end] == '.' || (text[end] >= '0' && text[end] <= '9')))
        {
            ++end;
        }
        for (usize k = end + 1; k-- > static_cast<usize>(n);)  // `[.0-9]*` gives back what `\.dylib` needs
        {
            if (text.Substring(k).StartsWith(".dylib"))
            {
                return static_cast<long>(k + 6);
            }
        }
    }
    return -1;
}

int CheckMacho(StringView binary, StringView text_file)
{
    Text libraries = vsebuild::MakeText("");
    Text symbols = vsebuild::MakeText("");
    if (text_file.Length() > 0)
    {
        if (!gates::ReadTextAt(text_file, &libraries))
        {
            return 2;
        }
        symbols = vsebuild::MakeText(libraries.View());
    }
    else
    {
        List<Text> a;
        a.Push(vsebuild::MakeText("--find"));
        a.Push(vsebuild::MakeText("otool"));
        gates::ToolRun otool = gates::RunTool("xcrun", a, true);
        List<Text> b;
        b.Push(vsebuild::MakeText("--find"));
        b.Push(vsebuild::MakeText("nm"));
        gates::ToolRun nm = gates::RunTool("xcrun", b, true);
        if (otool.code != 0 || nm.code != 0)
        {
            return NotFound("otool or nm", binary);
        }
        List<Text> c;
        c.Push(vsebuild::MakeText("-L"));
        c.Push(vsebuild::MakeText(binary));
        gates::ToolRun first = gates::RunTool(gates::Strip(otool.output.View()), c);
        List<Text> d;
        d.Push(vsebuild::MakeText("-u"));
        d.Push(vsebuild::MakeText(binary));
        gates::ToolRun second = gates::RunTool(gates::Strip(nm.output.View()), d);
        if (first.code != 0 || second.code != 0)
        {
            vse::out::PrintError("error: otool or nm failed on %.*s\n", static_cast<int>(binary.Length()),
                                 binary.Data());
            return 1;
        }
        libraries = vsebuild::MakeText(first.output.View());
        symbols = vsebuild::MakeText(second.output.View());
    }
    // The linked libraries and frameworks (otool -L): a network or TLS library, or the system's networking frameworks.
    List<StringView> linked;
    LinesWith(libraries.View(), "(compatibility version", &linked);
    for (const StringView entry : linked)
    {
        for (usize at = 0; at < entry.Length(); ++at)
        {
            const StringView tail = entry.Substring(at);
            long n = MatchDylib(tail);
            if (n < 0 && tail.StartsWith("CFNetwork.framework"))
            {
                n = 19;
            }
            if (n < 0 && tail.StartsWith("Network.framework"))
            {
                n = 17;
            }
            if (n >= 0)
            {
                return Fail(binary, "links a network library", tail.Substring(0, static_cast<usize>(n)));
            }
        }
    }
    // Functions and classes a transport would use (nm -u lists only what the binary imports).
    static const Piece kFunctions[] = {{"_curl_easy_", Tail::LowerOneOrMore},
                                       {"_SSL_connect", Tail::None},
                                       {"_SSL_read", Tail::None},
                                       {"_SSL_write", Tail::None},
                                       {"_SSL_new", Tail::None},
                                       {"_gnutls_handshake", Tail::None},
                                       {"_getaddrinfo", Tail::None},
                                       {"_gethostbyname", Tail::None},
                                       {"_nw_connection_", Tail::LowerAny},
                                       {"_CFSocketCreate", Tail::LettersAny},
                                       {"_OBJC_CLASS_$_NSURLSession", Tail::None},
                                       {"_OBJC_CLASS_$_NSURLConnection", Tail::None}};
    StringView found;
    if (FindFirst(symbols.View(), kFunctions, sizeof(kFunctions) / sizeof(kFunctions[0]), &found))
    {
        return Fail(binary, "imports a network function", found);
    }
    return Clean(binary, "no network library, no network imports");
}

// --- COFF
// --------------------------------------------------------------------------------------------------------------

bool IsNotNameChar(char c)
{
    return !IsLowerOrUnderscore(c);
}

// The printable strings of a file (ASCII, or UTF-16 little endian when `wide`), as CMake's file(STRINGS) reads them.
void StringsOf(StringView bytes, bool wide, List<Text>* out)
{
    Text current = vsebuild::MakeText("");
    const usize step = wide ? 2 : 1;
    for (usize i = 0; i + step <= bytes.Length(); i += step)
    {
        const vse::u8 c = static_cast<vse::u8>(bytes[i]);
        const bool printable = (c >= 0x20 && c < 0x7f) || c == '\t';
        const bool high_zero = !wide || bytes[i + 1] == '\0';
        if (printable && high_zero)
        {
            current.Append(static_cast<char>(c));
        }
        else
        {
            if (current.Length() >= 6)  // the shortest name searched for is wsock32
            {
                out->Push(vsebuild::MakeText(current.View()));
            }
            current = vsebuild::MakeText("");
        }
    }
    if (current.Length() >= 6)
    {
        out->Push(vsebuild::MakeText(current.View()));
    }
}

int CheckCoff(StringView binary, StringView text_file, StringView dump_tool)
{
    Text imports = vsebuild::MakeText("");
    if (text_file.Length() > 0)
    {
        if (!gates::ReadTextAt(text_file, &imports))
        {
            return 2;
        }
        binary = text_file;
    }
    else
    {
        // Without --dump-tool: llvm-readobj, else dumpbin, from the PATH.
        Text found_tool = vsebuild::MakeText(dump_tool);
        bool on_path = false;
        if (dump_tool.Length() == 0)
        {
            for (const char* candidate : {"llvm-readobj", "dumpbin"})
            {
                List<Text> probe;
                probe.Push(vsebuild::MakeText("--version"));
                if (found_tool.Length() == 0 && gates::RunTool(candidate, probe, true).code != -1)
                {
                    found_tool = vsebuild::MakeText(candidate);
                    on_path = true;
                }
            }
            dump_tool = found_tool.View();
        }
        if (dump_tool.Length() == 0 || (!on_path && !gates::PathExists(dump_tool)))
        {
            vse::out::Print("no import dump tool found: cannot check %.*s\n", static_cast<int>(binary.Length()),
                            binary.Data());
            return 0;
        }
        usize base = dump_tool.Length();
        while (base > 0 && dump_tool[base - 1] != '/' && dump_tool[base - 1] != '\\')
        {
            --base;
        }
        List<Text> args;
        if (ContainsCaseless(dump_tool.Substring(base), "readobj"))
        {
            args.Push(vsebuild::MakeText("--coff-imports"));
        }
        else
        {
            if (!ContainsCaseless(dump_tool.Substring(base), "dumpbin"))
            {
                args.Push(vsebuild::MakeText("/dump"));
            }
            args.Push(vsebuild::MakeText("/nologo"));
            args.Push(vsebuild::MakeText("/imports"));
        }
        args.Push(vsebuild::MakeText(binary));
        gates::ToolRun run = gates::RunTool(dump_tool, args, on_path);
        if (run.code != 0)
        {
            vse::out::PrintError("error: %.*s failed on %.*s\n", static_cast<int>(dump_tool.Length()), dump_tool.Data(),
                                 static_cast<int>(binary.Length()), binary.Data());
            return 1;
        }
        imports = vsebuild::MakeText(run.output.View());
    }
    Text lower = vsebuild::MakeText("");
    for (usize i = 0; i < imports.Length(); ++i)
    {
        lower.Append(Lower(imports.View()[i]));
    }
    // Every Windows program imports kernel32: if it is missing, the dump said nothing and the check would pass for the
    // wrong reason.
    if (lower.View().Find("kernel32.dll") == lower.Length())
    {
        return Fail(binary, "names no kernel32.dll", "the dump did not work");
    }
    static const char* const kLibraries[] = {"winhttp", "wininet", "ws2_32",     "wsock32", "mswsock", "webio",
                                             "urlmon",  "dnsapi",  "winhttpcom", "libcurl", "libssl",  "libcrypto"};
    for (usize at = 0; at < lower.Length(); ++at)
    {
        for (const char* library : kLibraries)
        {
            const StringView tail = lower.View().Substring(at);
            if (tail.StartsWith(library) && tail.Substring(StringView(library).Length()).StartsWith(".dll"))
            {
                return Fail(binary, "imports a network library",
                            vsebuild::Concat({StringView(library), ".dll"}).View());
            }
        }
    }
    static const Piece kFunctions[] = {{"winhttpopen", Tail::None},         {"winhttpconnect", Tail::None},
                                       {"internetopen", Tail::OptionalAW},  {"internetconnect", Tail::OptionalAW},
                                       {"wsastartup", Tail::None},          {"getaddrinfo", Tail::OptionalAW},
                                       {"gethostbyname", Tail::None},       {"urldownloadtofile", Tail::OptionalAW},
                                       {"curl_easy_", Tail::LowerOneOrMore}};
    for (usize at = 1; at < lower.Length(); ++at)
    {
        if (!IsNotNameChar(lower.View()[at - 1]))
        {
            continue;
        }
        for (const Piece& piece : kFunctions)
        {
            const long n = MatchPiece(lower.View().Substring(at), piece);
            if (n < 0)
            {
                continue;
            }
            // The name ends at a character that is not a letter or `_`; `[aw]?` gives its letter back when that helps.
            const usize literal = StringView(piece.literal).Length();
            for (usize length = static_cast<usize>(n) + 1; length-- > literal;)
            {
                const usize end = at + length;
                if (end < lower.Length() && IsNotNameChar(lower.View()[end]))
                {
                    return Fail(binary, "imports a network function", lower.View().Substring(at, length));
                }
                if (piece.tail != Tail::OptionalAW)
                {
                    break;
                }
            }
        }
    }
    if (text_file.Length() == 0)
    {
        Text bytes = vsebuild::MakeText("");
        if (!gates::ReadTextAt(binary, &bytes))
        {
            return 2;
        }
        for (const bool wide : {false, true})
        {
            List<Text> strings;
            StringsOf(bytes.View(), wide, &strings);
            for (const Text& s : strings)
            {
                static const char* const kNames[] = {"winhttp", "wininet", "ws2_32", "wsock32"};
                for (const char* n : kNames)
                {
                    if (ContainsCaseless(s.View(), n))
                    {
                        return Fail(binary, "names a network library in its data", s.View());
                    }
                }
            }
        }
        return Clean(binary, "no network library imported or named");
    }
    return Clean(binary, "no network library imported or named");
}

int Usage(StringView detail)
{
    vse::out::PrintError("no_network_check: %.*s\nusage: no_network_check --kind elf|macho|coff (--binary <file> "
                         "[--dump-tool <program>] | --text <file>)\n",
                         static_cast<int>(detail.Length()), detail.Data());
    return 64;
}

}  // namespace

int main(int argc, char** argv)
{
    static const vse::os::CommandLineOption options[] = {
        {"kind", true}, {"binary", true}, {"text", true}, {"dump-tool", true}};
    const vse::os::CommandLine<vse::HeapAllocator> line(vse::HeapAllocator::Default(), argc, argv,
                                                        vse::Span<const vse::os::CommandLineOption>(options, 4));
    StringView kind;
    StringView binary;
    StringView text;
    StringView dump_tool;
    if (!line.Ok() || line.ArgCount() != 0 || !line.TryGetOption("kind", kind))
    {
        return Usage(line.Ok() ? StringView("--kind is required, and nothing else") : line.Error());
    }
    line.TryGetOption("binary", binary);
    line.TryGetOption("text", text);
    line.TryGetOption("dump-tool", dump_tool);
    if (binary.Length() == 0 && text.Length() == 0)
    {
        return Usage("--binary or --text is required");
    }
    if (binary.Length() == 0)
    {
        binary = text;
    }
    int status = 64;
    if (kind == "elf")
    {
        status = CheckElf(binary, text);
    }
    else if (kind == "macho")
    {
        status = CheckMacho(binary, text);
    }
    else if (kind == "coff")
    {
        status = CheckCoff(binary, text, dump_tool);
    }
    else
    {
        return Usage("--kind is elf, macho or coff");
    }
    if (status == 2)
    {
        vse::out::PrintError("no_network_check: cannot read the input\n");
    }
    return status;
}
