// container_use_check: the container use gate (container audit series, Day 13). A C++ program since Phase 29 Day 527
// (it was check.cmake, run with cmake -P; the two gave the same report on the tree and on every fixture before the
// script was deleted).
//
//   container_use_check --root <tree> [--allowlist <file>]
//
// Fails on two patterns the audit removed, in engine/, game/ and tools/:
// - `.Remove(0)`: a queue drained from the front of a Vector is O(n) per pop; use a Deque.
// - the FNV-1a constants (the prime 1099511628211 / 0x100000001b3, the basis 14695981039346656037 / 0xcbf29ce484222325,
// any case): hash with
//   Fnv1a64 / Fnv1a64Builder (engine/foundation/containers/hash.h, the one place they are written).
// Exempt: comments, string literals, fixtures and the files in the allow list (`path|reason`; a stale entry fails, so
// the list only shrinks). tests/ is not scanned: its golden hashes and C programs write FNV out by design.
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

// Whether `code` holds `needle`, the letters of which may be either case where `any_case` is set.
bool HasIgnoringCase(StringView code, StringView needle)
{
    for (usize i = 0; i + needle.Length() <= code.Length(); ++i)
    {
        bool same = true;
        for (usize k = 0; k < needle.Length() && same; ++k)
        {
            char a = code[i + k];
            char b = needle[k];
            a = (a >= 'A' && a <= 'Z') ? static_cast<char>(a - 'A' + 'a') : a;
            b = (b >= 'A' && b <= 'Z') ? static_cast<char>(b - 'A' + 'a') : b;
            same = a == b;
        }
        if (same)
        {
            return true;
        }
    }
    return false;
}

// The FNV-1a constants: `1099511628211|100000001[bB]3|14695981039346656037|[cC][bB][fF]29[cC][eE]484222325`.
bool HasFnvConstant(StringView code)
{
    return code.Find("1099511628211") != code.Length() || code.Find("14695981039346656037") != code.Length() ||
           HasIgnoringCase(code, "100000001b3") || HasIgnoringCase(code, "cbf29ce484222325");
}

// The script's reading of a line: strings blanked, the rest of an open block comment skipped, then `/* ... */` from the
// first `/*` to the last
// `*/` removed, a `/*` left over cut off (it opens a block), and a `//` cut off.
bool CodeOf(StringView line, bool* in_block, Text* out)
{
    Text code = vsebuild::MakeText("");
    gates::StripStringLiterals(line, &code);
    if (*in_block)
    {
        const usize close = code.View().Find("*/");
        if (close == code.Length())
        {
            return false;
        }
        code = vsebuild::MakeText(code.View().Substring(close + 2));
        *in_block = false;
    }
    const usize first = code.View().Find("/*");
    if (first != code.Length())
    {
        usize last = code.Length();
        for (usize i = first + 2; i + 2 <= code.Length(); ++i)
        {
            if (code.View().Substring(i).StartsWith("*/"))
            {
                last = i;
            }
        }
        if (last != code.Length())
        {
            code = vsebuild::Concat({code.View().Substring(0, first), code.View().Substring(last + 2)});
        }
    }
    const usize open = code.View().Find("/*");
    if (open != code.Length())
    {
        code = vsebuild::MakeText(code.View().Substring(0, open));
        *in_block = true;
    }
    const usize slash = code.View().Find("//");
    if (slash != code.Length())
    {
        code = vsebuild::MakeText(code.View().Substring(0, slash));
    }
    *out = vse::Move(code);
    return true;
}

int Usage(StringView detail)
{
    vse::out::PrintError("container_use_check: %.*s\nusage: container_use_check --root <tree> [--allowlist <file>]\n",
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
        default_allowlist = vsebuild::Concat({root_text, "/tools/container_use_check/allowlist.txt"});
        allowlist_path = default_allowlist.View();
    }
    gates::Report report;
    gates::AllowList allow;
    allow.Load(allowlist_path, &report);

    static const StringView kExtensions[] = {".h", ".hpp", ".cpp", ".cc", ".inl", ".mm"};
    List<Text> files;
    if (!gates::ListSources(root, "engine;game;tools", kExtensions, 6, &files))
    {
        vse::out::PrintError("container_use_check: cannot read the tree under %s\n", root_text.Data());
        return 2;
    }
    for (const Text& file : files)
    {
        const StringView f = file.View();
        if (f.Find("/fixtures/") != f.Length() || f.Find("/generated/") != f.Length() ||
            f == "engine/foundation/containers/hash.h")  // the one place the FNV constants are written
        {
            continue;
        }
        const int entry = allow.Find(f);
        Text whole = vsebuild::MakeText("");
        if (!gates::ReadText(root, f, &whole))
        {
            vse::out::PrintError("container_use_check: cannot read %s\n", file.CStr());
            return 2;
        }
        List<StringView> lines;
        gates::Lines(whole.View(), &lines);
        bool in_block = false;
        for (usize n = 0; n < lines.Size(); ++n)
        {
            Text code = vsebuild::MakeText("");
            if (!CodeOf(lines[n], &in_block, &code))
            {
                continue;
            }
            StringView what;
            if (code.View().Find(".Remove(0)") != code.Length())
            {
                what = "Remove(0): a queue drained from the front of a Vector; use a Deque";
            }
            else if (HasFnvConstant(code.View()))
            {
                what = "an FNV-1a constant: hash with Fnv1a64 / Fnv1a64Builder (containers/hash.h)";
            }
            else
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
            report.Problem(vsebuild::Concat({f, ":", number, ": ", what}).View());
        }
    }
    for (const gates::AllowList::Entry& e : allow.entries)
    {
        if (!e.used)
        {
            report.Problem(
                vsebuild::Concat({allow.Path(), ": stale entry ", e.path.View(), " (it exempts nothing; remove it)"})
                    .View());
        }
    }
    if (report.Count() > 0)
    {
        vse::out::PrintError("container_use_check: %zu problem(s)\n", report.Count());
        return 1;
    }
    vse::out::Print("container_use_check: clean\n");
    return 0;
}
