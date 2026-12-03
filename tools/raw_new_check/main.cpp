// raw_new_check: the raw new/delete gate (Phase 5 Days 80a-80b). A C++ program since Phase 29 Day 527 (it was
// check.cmake, run with cmake -P; the two gave the same report on the tree and on every fixture before the script was
// deleted).
//
//   raw_new_check --root <tree>
//
// No file under engine/, game/, tools/ or tests/ (the planted fixtures of tools/*/fixtures excepted) may use `new T`,
// `new T[n]`, `new (std::nothrow) T`, `delete p` or `delete[] p`: owning arrays are `Array<T, N>` (compile-time size,
// inline) or `Vector<T>`; single objects are `UniquePtr<T>` or `SharedPtr<T>`. Exempt: the foundation allocators
// (engine/foundation/mem/), placement `new (ptr) T` into storage a container owns, `operator new`/`operator delete`
// definitions, and `= delete`. Comments and strings are ignored.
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

bool IsBlank(char c)
{
    return c == ' ' || c == '\t';
}

bool IsNameStart(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

// `operator[ \t]+(new|delete)(\[\])?` removed from the line (every occurrence).
Text WithoutOperators(StringView code)
{
    Text out = vsebuild::MakeText("");
    usize i = 0;
    while (i < code.Length())
    {
        if (code.Substring(i).StartsWith("operator"))
        {
            usize j = i + 8;
            while (j < code.Length() && IsBlank(code[j]))
            {
                ++j;
            }
            if (j > i + 8)
            {
                usize end = 0;
                if (code.Substring(j).StartsWith("new"))
                {
                    end = j + 3;
                }
                else if (code.Substring(j).StartsWith("delete"))
                {
                    end = j + 6;
                }
                if (end != 0)
                {
                    if (code.Substring(end).StartsWith("[]"))
                    {
                        end += 2;
                    }
                    i = end;
                    continue;
                }
            }
        }
        out.Append(code[i]);
        ++i;
    }
    return out;
}

// A keyword at `t` that no identifier character precedes.
bool KeywordAt(StringView code, usize t, StringView word)
{
    return code.Substring(t).StartsWith(word) && (t == 0 || !gates::IsIdentifierChar(code[t - 1]));
}

// Heap `new` (a type name follows, or the nothrow tag then a type), or a `new` that ends the line (the type is on the
// next line).
bool HasRawNew(StringView code)
{
    for (usize t = 0; t < code.Length(); ++t)
    {
        if (!KeywordAt(code, t, "new"))
        {
            continue;
        }
        usize i = t + 3;
        usize k = i;
        while (k < code.Length() && IsBlank(code[k]))
        {
            ++k;
        }
        if (k == code.Length())
        {
            return true;  // the type is on the next line
        }
        if (k > i && (IsNameStart(code[k]) || code[k] == ':'))
        {
            return true;
        }
        if (code.Substring(k).StartsWith("(std::nothrow)"))
        {
            k += 14;
            while (k < code.Length() && IsBlank(code[k]))
            {
                ++k;
            }
            if (k < code.Length() && (IsNameStart(code[k]) || code[k] == ':'))
            {
                return true;
            }
        }
    }
    return false;
}

// `delete p`, `delete (p)`, `delete(p)`, `delete[] p`; `= delete;` does not match.
bool HasRawDelete(StringView code)
{
    for (usize t = 0; t < code.Length(); ++t)
    {
        if (!KeywordAt(code, t, "delete"))
        {
            continue;
        }
        const usize i = t + 6;
        usize k = i;
        while (k < code.Length() && IsBlank(code[k]))
        {
            ++k;
        }
        if (k < code.Length() && (code[k] == '(' || code.Substring(k).StartsWith("[]")))
        {
            return true;
        }
        if (k > i && k < code.Length() && (IsNameStart(code[k]) || code[k] == '*' || code[k] == ':'))
        {
            return true;
        }
    }
    return false;
}

int Usage(StringView detail)
{
    vse::out::PrintError("raw_new_check: %.*s\nusage: raw_new_check --root <tree>\n", static_cast<int>(detail.Length()),
                         detail.Data());
    return 64;
}

}  // namespace

int main(int argc, char** argv)
{
    static const vse::os::CommandLineOption options[] = {{"root", true}};
    const vse::os::CommandLine<vse::HeapAllocator> line(vse::HeapAllocator::Default(), argc, argv,
                                                        vse::Span<const vse::os::CommandLineOption>(options, 1));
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
    gates::Report report;
    static const StringView kExtensions[] = {".h", ".hpp", ".cpp", ".cc", ".inl", ".mm"};
    List<Text> files;
    if (!gates::ListSources(root, "engine;game;tools;tests", kExtensions, 6, &files))
    {
        vse::out::PrintError("raw_new_check: cannot read the tree under %s\n", root_text.Data());
        return 2;
    }
    for (const Text& file : files)
    {
        const StringView f = file.View();
        // The foundation allocators, and the planted violations the other gates keep as fixtures.
        if (f.StartsWith("engine/foundation/mem/"))
        {
            continue;
        }
        if (f.StartsWith("tools/"))
        {
            const StringView rest = f.Substring(6);
            const usize slash = rest.Find("/");
            if (slash != rest.Length() && slash > 0 && rest.Substring(slash).StartsWith("/fixtures/"))
            {
                continue;
            }
        }
        Text whole = vsebuild::MakeText("");
        if (!gates::ReadText(root, f, &whole))
        {
            vse::out::PrintError("raw_new_check: cannot read %s\n", file.CStr());
            return 2;
        }
        List<StringView> lines;
        gates::Lines(whole.View(), &lines);
        gates::CodeLines stripper;
        gates::CodeOptions code_options;
        code_options.strip_strings = true;
        for (usize n = 0; n < lines.Size(); ++n)
        {
            Text code = vsebuild::MakeText("");
            if (!stripper.Next(lines[n], code_options, &code))
            {
                continue;
            }
            const Text plain = WithoutOperators(code.View());
            if (!HasRawNew(plain.View()) && !HasRawDelete(plain.View()))
            {
                continue;
            }
            char number[24];
            vse::FormatTo(number, sizeof(number), "%zu", n + 1);
            report.Problem(
                vsebuild::Concat({f, ":", number,
                                  ": raw new/delete; use Array<T, N>, Vector<T>, UniquePtr<T> or SharedPtr<T>: ",
                                  gates::Strip(lines[n])})
                    .View());
        }
    }
    if (report.Count() > 0)
    {
        vse::out::PrintError("raw_new_check: %zu violation(s)\n", report.Count());
        return 1;
    }
    vse::out::Print("raw_new_check: %zu files clean\n", files.Size());
    return 0;
}
