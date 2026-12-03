// shared_unit_check: the shared-representation gate (Phase 22, the user's rule of 2026-11-14). A C++ program since
// Phase 29 Day 527 (it was check.cmake, run with cmake -P; the two gave the same report on the tree and on every
// fixture before the script was deleted).
//
//   shared_unit_check --root <tree> [--units <units.txt>] [--allowlist <allowlist.txt>]
//
// Classes that need the same data share a `SharedPtr` to a small class that holds it; they never keep a raw pointer or
// reference into one another's storage. The shared units are listed in units.txt (`Type|Alias|ConstAlias|Header`).
// Rules, over every .h/.hpp/.cpp/.mm under engine/, game/, tools/ and tests/ (the planted fixtures of tools/*/fixtures
// excepted):
//   1. A data member of a class or struct is not a raw pointer or reference to a shared unit (`const GpuMesh* mesh;`,
//   `GpuMesh& mesh;`,
//      `Vector<const GpuMesh*> meshes;`), and, in the blob and renderer code (engine/asset, engine/renderer,
//      tools/asset_mint, their tests), is not a `ByteSpan` (a view into bytes another class owns: hold a
//      `SharedBytesPtr` and offsets).
//   2. A `SharedPtr` to a shared unit is spelled with its alias (`GpuMeshPtr`, `GpuMeshConstPtr`), not
//   `SharedPtr<GpuMesh>`.
//   3. The header named for a unit defines its aliases.
// The files that break rule 1 today are in the allow list (`path|reason`; each is a debt the shared-ownership refactor
// removes); an entry that no longer exempts anything fails the gate. Comments and strings are ignored.
//
// The lines are read the way the script read them (`;`, `[` and `]` replaced by `<SEMI>`, `<LB>` and `<RB>` first), so
// that the two agree.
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

struct Unit
{
    Text name = vsebuild::MakeText("");
    Text alias = vsebuild::MakeText("");
    Text const_alias = vsebuild::MakeText("");
    Text header = vsebuild::MakeText("");
};

bool IsBlank(char c)
{
    return c == ' ' || c == '\t';
}

bool IsWordChar(char c)
{
    return gates::IsIdentifierChar(c);
}

bool IsNameStart(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

usize SkipBlanks(StringView s, usize i)
{
    while (i < s.Length() && IsBlank(s[i]))
    {
        ++i;
    }
    return i;
}

// The end of the identifier `[A-Za-z_][A-Za-z0-9_]*` at `i`, or `i` when there is none.
usize IdentifierEnd(StringView s, usize i)
{
    if (i >= s.Length() || !IsNameStart(s[i]))
    {
        return i;
    }
    while (i < s.Length() && IsWordChar(s[i]))
    {
        ++i;
    }
    return i;
}

// The keyword `word` at `i` followed by at least one blank; returns the index after the blanks, or `i`.
usize Keyword(StringView s, usize i, StringView word)
{
    if (s.Substring(i).StartsWith(word) && i + word.Length() < s.Length() && IsBlank(s[i + word.Length()]))
    {
        return SkipBlanks(s, i + word.Length());
    }
    return i;
}

// `((kw1|kw2|...)[ \t]+)*` from `i`.
usize SkipKeywords(StringView s, usize i, const char* const* words, usize count)
{
    for (;;)
    {
        bool found = false;
        for (usize k = 0; k < count && !found; ++k)
        {
            const usize next = Keyword(s, i, words[k]);
            if (next != i)
            {
                i = next;
                found = true;
            }
        }
        if (!found)
        {
            return i;
        }
    }
}

// `([A-Za-z_][A-Za-z0-9_]*::)*` from `i`.
usize SkipQualifier(StringView s, usize i)
{
    for (;;)
    {
        const usize end = IdentifierEnd(s, i);
        if (end != i && s.Substring(end).StartsWith("::"))
        {
            i = end + 2;
        }
        else
        {
            return i;
        }
    }
}

// `[ \t]*` then, optionally, `<LB>.*<RB>`, `[ \t]*`, then, optionally, `=.*`, then `<SEMI>[ \t]*$`, from `pos`.
bool TailOk(StringView s, usize pos, bool allow_brackets)
{
    usize end = s.Length();
    while (end > pos && IsBlank(s[end - 1]))
    {
        --end;
    }
    if (end < pos + 6 || !s.Substring(0, end).EndsWith("<SEMI>"))
    {
        return false;
    }
    const StringView mid = s.Substring(pos, end - 6 - pos);
    const StringView m = mid.Substring(SkipBlanks(mid, 0));
    if (m.Length() == 0 || m[0] == '=')
    {
        return true;
    }
    if (allow_brackets && m.StartsWith("<LB>"))
    {
        for (usize q = 4; q + 4 <= m.Length(); ++q)
        {
            if (m.Substring(q).StartsWith("<RB>"))
            {
                const StringView after = m.Substring(SkipBlanks(m, q + 4));
                if (after.Length() == 0 || after[0] == '=')
                {
                    return true;
                }
            }
        }
    }
    return false;
}

class Matcher
{
public:
    explicit Matcher(const List<Unit>& units) : units_(units) {}

    // `^[ \t]*((mutable|static|const|constexpr)[ \t]+)*QUAL(UNITS)[ \t]*(\*|&)[ \t]*(const[ \t]+)?IDENT[
    // \t]*(<LB>.*<RB>)?[ \t]*(=.*)?<SEMI>[ \t]*$`
    bool IsPointerMember(StringView s) const
    {
        static const char* const kWords[] = {"mutable", "static", "const", "constexpr"};
        usize i = SkipBlanks(s, 0);
        i = SkipKeywords(s, i, kWords, 4);
        i = SkipQualifier(s, i);
        for (const Unit& u : units_)
        {
            const StringView name = u.name.View();
            if (!s.Substring(i).StartsWith(name))
            {
                continue;
            }
            usize k = SkipBlanks(s, i + name.Length());
            if (k >= s.Length() || (s[k] != '*' && s[k] != '&'))
            {
                continue;
            }
            k = SkipBlanks(s, k + 1);
            const usize with_const = Keyword(s, k, "const");
            for (int attempt = 0; attempt < 2; ++attempt)
            {
                const usize from = attempt == 0 ? with_const : k;
                if (attempt == 0 && with_const == k)
                {
                    continue;
                }
                const usize id = IdentifierEnd(s, from);
                if (id != from && TailOk(s, id, true))
                {
                    return true;
                }
            }
        }
        return false;
    }

    // `^[ \t]*((mutable|static)[ \t]+)?(Vector|Array|Span|HashMap)<.*QUAL(UNITS)[ \t]*\*.*>[ \t]*IDENT[
    // \t]*(=.*)?<SEMI>[ \t]*$`
    bool IsPointerContainer(StringView s) const
    {
        static const char* const kWords[] = {"mutable", "static"};
        static const char* const kContainers[] = {"Vector<", "Array<", "Span<", "HashMap<"};
        usize i = SkipBlanks(s, 0);
        for (int attempt = 0; attempt < 2; ++attempt)
        {
            usize from = i;
            if (attempt == 0)
            {
                from = SkipKeywords(s, i, kWords, 1);
                from = from == i ? SkipKeywords(s, i, kWords + 1, 1) : from;
                if (from == i)
                {
                    continue;
                }
            }
            for (const char* c : kContainers)
            {
                const StringView head(c);
                if (!s.Substring(from).StartsWith(head))
                {
                    continue;
                }
                if (ContainerRest(s, from + head.Length()))
                {
                    return true;
                }
            }
        }
        return false;
    }

    // Whether a unit name stands at `i` followed by blanks and `*`: returns the index after the `*`, or 0.
    usize UnitStarAt(StringView s, usize i) const
    {
        for (const Unit& u : units_)
        {
            const StringView name = u.name.View();
            if (s.Substring(i).StartsWith(name))
            {
                const usize k = SkipBlanks(s, i + name.Length());
                if (k < s.Length() && s[k] == '*')
                {
                    return k + 1;
                }
            }
        }
        return 0;
    }

    // A `SharedPtr<` `[ \t]*(const[ \t]+)?QUAL(UNITS)[ \t]*>` anywhere in the line.
    bool SpellsSharedPtr(StringView s) const
    {
        for (usize t = 0; t + 10 <= s.Length(); ++t)
        {
            if (!s.Substring(t).StartsWith("SharedPtr<"))
            {
                continue;
            }
            const usize start = SkipBlanks(s, t + 10);
            const usize with_const = Keyword(s, start, "const");
            for (int attempt = 0; attempt < 2; ++attempt)
            {
                if (attempt == 0 && with_const == start)
                {
                    continue;
                }
                const usize from = SkipQualifier(s, attempt == 0 ? with_const : start);
                for (const Unit& u : units_)
                {
                    const StringView name = u.name.View();
                    if (s.Substring(from).StartsWith(name))
                    {
                        const usize k = SkipBlanks(s, from + name.Length());
                        if (k < s.Length() && s[k] == '>')
                        {
                            return true;
                        }
                    }
                }
            }
        }
        return false;
    }

private:
    bool ContainerRest(StringView s, usize after_lt) const
    {
        for (usize p = after_lt; p < s.Length(); ++p)
        {
            const usize star = UnitStarAt(s, p);
            if (star == 0)
            {
                continue;
            }
            for (usize g = star; g < s.Length(); ++g)
            {
                if (s[g] != '>')
                {
                    continue;
                }
                const usize id_start = SkipBlanks(s, g + 1);
                const usize id = IdentifierEnd(s, id_start);
                if (id != id_start && TailOk(s, id, false))
                {
                    return true;
                }
            }
        }
        return false;
    }

    const List<Unit>& units_;
};

// `^[ \t]*((mutable|static|const)[ \t]+)*ByteSpan[ \t]+IDENT[ \t]*(=.*)?<SEMI>[ \t]*$`
bool IsByteSpanMember(StringView s)
{
    static const char* const kWords[] = {"mutable", "static", "const"};
    usize i = SkipKeywords(s, SkipBlanks(s, 0), kWords, 3);
    const usize after = Keyword(s, i, "ByteSpan");
    if (after == i)
    {
        return false;
    }
    const usize id = IdentifierEnd(s, after);
    return id != after && TailOk(s, id, false);
}

bool BlobCode(StringView f)
{
    return f.StartsWith("engine/asset/") || f.StartsWith("engine/renderer/") || f.StartsWith("tools/asset_mint/") ||
           f.StartsWith("tests/asset/") || f.StartsWith("tests/renderer/");
}

// `using[ \t]+ALIAS[ \t]*=[ \t]*TARGET` anywhere in `text`.
bool DefinesAlias(StringView text, StringView alias, StringView target)
{
    for (usize i = 0; i + 5 <= text.Length(); ++i)
    {
        if (!text.Substring(i).StartsWith("using"))
        {
            continue;
        }
        const usize a = SkipBlanks(text, i + 5);
        if (a == i + 5 || !text.Substring(a).StartsWith(alias))
        {
            continue;
        }
        usize k = SkipBlanks(text, a + alias.Length());
        if (k >= text.Length() || text[k] != '=')
        {
            continue;
        }
        k = SkipBlanks(text, k + 1);
        if (text.Substring(k).StartsWith(target))
        {
            return true;
        }
    }
    return false;
}

// `using[ \t]+[A-Za-z0-9_]+[ \t]*=` anywhere in `s`.
bool HasUsingAlias(StringView s)
{
    for (usize i = 0; i + 5 <= s.Length(); ++i)
    {
        if (!s.Substring(i).StartsWith("using"))
        {
            continue;
        }
        const usize a = SkipBlanks(s, i + 5);
        usize e = a;
        while (e < s.Length() && IsWordChar(s[e]))
        {
            ++e;
        }
        if (a > i + 5 && e > a)
        {
            const usize k = SkipBlanks(s, e);
            if (k < s.Length() && s[k] == '=')
            {
                return true;
            }
        }
    }
    return false;
}

// The text of a line as shown: the tags turned back, and stripped.
Text Shown(StringView tagged)
{
    Text t = gates::ReplaceAll(tagged, "<LB>", "[");
    t = gates::ReplaceAll(t.View(), "<RB>", "]");
    t = gates::ReplaceAll(t.View(), "<SEMI>", ";");
    return vsebuild::MakeText(gates::Strip(t.View()));
}

usize CountBraceKind(StringView s)
{
    usize n = 0;
    for (usize i = 0; i < s.Length(); ++i)
    {
        n += (s[i] == '{' || s[i] == '}') ? 1 : 0;
    }
    return n;
}

// `template[ \t]*<[^>]*>` replaced by a blank, everywhere.
Text WithoutTemplateHeads(StringView s)
{
    Text out = vsebuild::MakeText("");
    for (usize i = 0; i < s.Length();)
    {
        if (s.Substring(i).StartsWith("template"))
        {
            const usize lt = SkipBlanks(s, i + 8);
            if (lt < s.Length() && s[lt] == '<')
            {
                usize gt = lt + 1;
                while (gt < s.Length() && s[gt] != '>')
                {
                    ++gt;
                }
                if (gt < s.Length())
                {
                    out.Append(' ');
                    i = gt + 1;
                    continue;
                }
            }
        }
        out.Append(s[i]);
        ++i;
    }
    return out;
}

// `(^|[^A-Za-z0-9_])(class|struct)[ \t]+[A-Za-z_]`
bool HasClassHead(StringView s)
{
    for (usize i = 0; i < s.Length(); ++i)
    {
        if (i > 0 && IsWordChar(s[i - 1]))
        {
            continue;
        }
        usize k = 0;
        if (s.Substring(i).StartsWith("class"))
        {
            k = i + 5;
        }
        else if (s.Substring(i).StartsWith("struct"))
        {
            k = i + 6;
        }
        else
        {
            continue;
        }
        const usize a = SkipBlanks(s, k);
        if (a > k && a < s.Length() && IsNameStart(s[a]))
        {
            return true;
        }
    }
    return false;
}

// `enum[ \t]+(class|struct)` anywhere.
bool HasScopedEnum(StringView s)
{
    for (usize i = 0; i + 4 <= s.Length(); ++i)
    {
        if (s.Substring(i).StartsWith("enum"))
        {
            const usize a = SkipBlanks(s, i + 4);
            if (a > i + 4 && (s.Substring(a).StartsWith("class") || s.Substring(a).StartsWith("struct")))
            {
                return true;
            }
        }
    }
    return false;
}

// `friend[ \t]` anywhere.
bool HasFriend(StringView s)
{
    for (usize i = 0; i + 7 <= s.Length(); ++i)
    {
        if (s.Substring(i).StartsWith("friend") && IsBlank(s[i + 6]))
        {
            return true;
        }
    }
    return false;
}

// `<SEMI>[ \t]*$`
bool EndsWithSemicolon(StringView s)
{
    usize end = s.Length();
    while (end > 0 && IsBlank(s[end - 1]))
    {
        --end;
    }
    return s.Substring(0, end).EndsWith("<SEMI>");
}

int Usage(StringView detail)
{
    vse::out::PrintError(
        "shared_unit_check: %.*s\nusage: shared_unit_check --root <tree> [--units <file>] [--allowlist <file>]\n",
        static_cast<int>(detail.Length()), detail.Data());
    return 64;
}

}  // namespace

int main(int argc, char** argv)
{
    static const vse::os::CommandLineOption options[] = {{"root", true}, {"units", true}, {"allowlist", true}};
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
    StringView units_path;
    Text default_units = vsebuild::MakeText("");
    if (!line.TryGetOption("units", units_path))
    {
        default_units = vsebuild::Concat({root_text, "/tools/shared_unit_check/units.txt"});
        units_path = default_units.View();
    }
    StringView allowlist_path;
    Text default_allowlist = vsebuild::MakeText("");
    if (!line.TryGetOption("allowlist", allowlist_path))
    {
        default_allowlist = vsebuild::Concat({root_text, "/tools/shared_unit_check/allowlist.txt"});
        allowlist_path = default_allowlist.View();
    }
    gates::Report report;

    // The units: `Type|Alias|ConstAlias|Header`.
    List<Unit> units;
    Text units_text = vsebuild::MakeText("");
    if (!gates::ReadTextAt(units_path, &units_text))
    {
        vse::out::PrintError("shared_unit_check: cannot read %s\n", units_path.Data());
        return 2;
    }
    List<StringView> unit_lines;
    gates::Lines(units_text.View(), &unit_lines);
    for (const StringView raw : unit_lines)
    {
        if (SkipBlanks(raw, 0) >= raw.Length() || raw[SkipBlanks(raw, 0)] == '#')
        {
            continue;
        }
        List<StringView> fields;
        usize start = 0;
        for (usize i = 0; i < raw.Length() && fields.Size() < 3; ++i)
        {
            if (raw[i] == '|')
            {
                fields.Push(raw.Substring(start, i - start));
                start = i + 1;
            }
        }
        if (fields.Size() < 3)
        {
            report.Problem(
                vsebuild::Concat({units_path, ": a line needs `Type|Alias|ConstAlias|Header`: ", raw}).View());
            continue;
        }
        Unit u;
        u.name = vsebuild::MakeText(fields[0]);
        u.alias = vsebuild::MakeText(fields[1].Length() == 0 ? StringView("-") : fields[1]);
        u.const_alias = vsebuild::MakeText(fields[2].Length() == 0 ? StringView("-") : fields[2]);
        u.header = vsebuild::MakeText(raw.Substring(start));
        units.Push(vse::Move(u));
    }

    // The allow list: `path|reason`.
    List<Text> allowed;
    List<bool> allowed_used;
    Text allow_text = vsebuild::MakeText("");
    if (gates::ReadTextAt(allowlist_path, &allow_text))
    {
        List<StringView> allow_lines;
        gates::Lines(allow_text.View(), &allow_lines);
        for (const StringView raw : allow_lines)
        {
            const usize first = SkipBlanks(raw, 0);
            if (first >= raw.Length() || raw[first] == '#')
            {
                continue;
            }
            const usize bar = raw.Find("|");
            if (bar == 0 || bar >= raw.Length() || bar + 1 >= raw.Length())
            {
                report.Problem(vsebuild::Concat({allowlist_path, ": an entry needs `path|reason`: ", raw}).View());
                continue;
            }
            allowed.Push(vsebuild::MakeText(raw.Substring(0, bar)));
            allowed_used.Push(false);
        }
    }

    // Rule 3: the aliases exist.
    for (const Unit& u : units)
    {
        Text header_text = vsebuild::MakeText("");
        if (!vse::io::Exists(root.Join(u.header.View())))
        {
            report.Problem(vsebuild::Concat(
                               {units_path, ": the header ", u.header.View(), " of ", u.name.View(), " does not exist"})
                               .View());
            continue;
        }
        if (!gates::ReadText(root, u.header.View(), &header_text))
        {
            vse::out::PrintError("shared_unit_check: cannot read %s\n", u.header.CStr());
            return 2;
        }
        if (u.alias.View() != "-" && !DefinesAlias(header_text.View(), u.alias.View(),
                                                   vsebuild::Concat({"SharedPtr<", u.name.View(), ">;"}).View()))
        {
            report.Problem(vsebuild::Concat({u.header.View(), ": defines no `using ", u.alias.View(), " = SharedPtr<",
                                             u.name.View(), ">;`"})
                               .View());
        }
        if (u.const_alias.View() != "-" &&
            !DefinesAlias(header_text.View(), u.const_alias.View(),
                          vsebuild::Concat({"SharedPtr<const ", u.name.View(), ">;"}).View()))
        {
            report.Problem(vsebuild::Concat({u.header.View(), ": defines no `using ", u.const_alias.View(),
                                             " = SharedPtr<const ", u.name.View(), ">;`"})
                               .View());
        }
    }

    static const StringView kExtensions[] = {".h", ".hpp", ".cpp", ".mm"};
    List<Text> files;
    if (!gates::ListSources(root, "engine;game;tools;tests", kExtensions, 4, &files))
    {
        vse::out::PrintError("shared_unit_check: cannot read the tree under %s\n", root_text.Data());
        return 2;
    }
    const bool fixture_root = root_text.Find("/fixtures/") != root_text.Length() || root_text.StartsWith("fixtures/");
    const Matcher matcher(units);
    for (const Text& file : files)
    {
        const StringView f = file.View();
        if (!fixture_root && f.StartsWith("tools/"))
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
            vse::out::PrintError("shared_unit_check: cannot read %s\n", file.CStr());
            return 2;
        }
        Text text = gates::ReplaceAll(whole.View(), ";", "<SEMI>");
        text = gates::ReplaceAll(text.View(), "[", "<LB>");
        text = gates::ReplaceAll(text.View(), "]", "<RB>");
        List<StringView> lines;
        gates::Lines(text.View(), &lines);
        gates::CodeLines stripper;
        gates::CodeOptions code_options;
        code_options.strip_strings = true;
        bool pending_type = false;
        Text stack = vsebuild::MakeText(
            "");  // `T` (a class or struct body) or `O` per open brace; the last is the innermost
        for (usize n = 0; n < lines.Size(); ++n)
        {
            Text code_text = vsebuild::MakeText("");
            if (!stripper.Next(lines[n], code_options, &code_text))
            {
                continue;
            }
            const StringView code = code_text.View();
            const bool in_type = stack.Length() > 0 && stack.View()[stack.Length() - 1] == 'T';
            char number[24];
            vse::FormatTo(number, sizeof(number), "%zu", n + 1);

            // Rule 2.
            if (matcher.SpellsSharedPtr(code) && !HasUsingAlias(code))
            {
                report.Problem(
                    vsebuild::Concat(
                        {f, ":", number,
                         ": spell a SharedPtr to a shared unit with its alias (GpuMeshPtr, SharedBytesPtr, ...; "
                         "units.txt): ",
                         Shown(lines[n]).View()})
                        .View());
            }

            // Rule 1.
            bool is_member = false;
            if (in_type && code.Find("operator") == code.Length())
            {
                if (matcher.IsPointerMember(code) || matcher.IsPointerContainer(code))
                {
                    is_member = true;
                }
                else if (IsByteSpanMember(code) && BlobCode(f))
                {
                    is_member = true;
                }
            }
            if (is_member)
            {
                bool listed = false;
                for (usize a = 0; a < allowed.Size(); ++a)
                {
                    if (allowed[a].View() == f)
                    {
                        listed = true;
                        allowed_used[a] = true;
                    }
                }
                if (!listed)
                {
                    report.Problem(
                        vsebuild::Concat(
                            {f, ":", number,
                             ": a member must not point into another class's storage; hold a SharedPtr alias "
                             "to the shared unit (or SharedBytesPtr and offsets): ",
                             Shown(lines[n]).View()})
                            .View());
                }
            }

            // Brace bookkeeping: a class or struct head (not an enum, a forward declaration, a friend or a template
            // parameter) marks the next `{`.
            const Text head = WithoutTemplateHeads(code);
            if (HasClassHead(head.View()) && !HasScopedEnum(head.View()) && !HasFriend(head.View()) &&
                !EndsWithSemicolon(head.View()))
            {
                pending_type = true;
            }
            if (CountBraceKind(code) > 0)
            {
                for (usize i = 0; i < code.Length(); ++i)
                {
                    if (code[i] == '{')
                    {
                        stack.Append(pending_type ? 'T' : 'O');
                        pending_type = false;
                    }
                    else if (code[i] == '}' && stack.Length() > 0)
                    {
                        stack = vsebuild::MakeText(stack.View().Substring(0, stack.Length() - 1));
                    }
                }
            }
            if (EndsWithSemicolon(code))
            {
                pending_type = false;
            }
        }
    }
    for (usize a = 0; a < allowed.Size(); ++a)
    {
        if (!allowed_used[a])
        {
            report.Problem(vsebuild::Concat({allowlist_path, ": stale entry ", allowed[a].View(),
                                             " (it exempts nothing; remove it)"})
                               .View());
        }
    }
    if (report.Count() > 0)
    {
        vse::out::PrintError("shared_unit_check: %zu violation(s)\n", report.Count());
        return 1;
    }
    vse::out::Print("shared_unit_check: %zu files clean\n", files.Size());
    return 0;
}
