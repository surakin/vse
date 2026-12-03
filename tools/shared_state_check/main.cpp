// shared_state_check: the shared-state gate (Phase 23 Day 345). A C++ program since Phase 29 Day 527 (it was
// check.cmake, run with cmake -P; the two gave the same report on the tree and on every fixture before the script was
// deleted).
//
//   shared_state_check --root <tree> [--allowlist <file>]
//
// The engine library is one binary with one copy of every singleton. A header is compiled into every library that
// includes it, and under hidden visibility each gets its own copy of any non-const object the header defines: a second
// log, allocator or counter that nothing else sees. So a public header under engine/ defines no mutable static state.
// Rules, over every .h under engine/ (comments and strings are ignored):
//   1. `static` (function scope or class member, `static inline` included) whose declaration is a non-const,
//   non-constexpr object (`const` as the
//      first specifier, `constexpr`, or a pointer's own `* const` make it constant; `static Vector<const char*> names;`
//      is still mutable).
//   2. `thread_local` anywhere (a header's thread-local is one per library and registers a destructor on the host's
//   threads).
//   3. `inline` non-const, non-constexpr variable at namespace scope.
// Move the object into the `.cpp` of its module (one definition, inside the library), or list the header in the allow
// list with the reason it is safe (`path|reason`); an entry that exempts nothing is stale and fails.
//
// The lines are read the way the script read them (the text of `;`, `[` and `]` is replaced by `<SEMI>`, `<LB>` and
// `<RB>` first), so that the two agree on every file.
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

// The word `word` at `i`, with no word character before it or after it.
bool WordAt(StringView s, usize i, StringView word)
{
    return s.Substring(i).StartsWith(word) && (i == 0 || !IsWordChar(s[i - 1])) &&
           (i + word.Length() >= s.Length() || !IsWordChar(s[i + word.Length()]));
}

bool HasWord(StringView s, StringView word)
{
    for (usize i = 0; i + word.Length() <= s.Length(); ++i)
    {
        if (WordAt(s, i, word))
        {
            return true;
        }
    }
    return false;
}

bool HasAnyWord(StringView s, const char* const* words, usize count)
{
    for (usize k = 0; k < count; ++k)
    {
        if (HasWord(s, words[k]))
        {
            return true;
        }
    }
    return false;
}

// `[ \t]*` then the keywords `inline`, `static` or `thread_local`, each followed by at least one blank, as many as
// there are; returns the index after them and the count.
usize SkipKeywords(StringView s, usize* count)
{
    static const char* const kKeywords[] = {"inline", "static", "thread_local"};
    usize i = SkipBlanks(s, 0);
    *count = 0;
    for (;;)
    {
        bool found = false;
        for (const char* k : kKeywords)
        {
            const StringView word(k);
            if (s.Substring(i).StartsWith(word) && i + word.Length() < s.Length() && IsBlank(s[i + word.Length()]))
            {
                i = SkipBlanks(s, i + word.Length());
                ++*count;
                found = true;
                break;
            }
        }
        if (!found)
        {
            return i;
        }
    }
}

// `^[ \t]*((inline|static|thread_local)[ \t]+)*(constexpr|const|constinit)[ \t]`
bool StartsConstant(StringView s)
{
    usize count = 0;
    const usize i = SkipKeywords(s, &count);
    static const char* const kConst[] = {"constexpr", "const", "constinit"};
    for (const char* k : kConst)
    {
        const StringView word(k);
        if (s.Substring(i).StartsWith(word) && i + word.Length() < s.Length() && IsBlank(s[i + word.Length()]))
        {
            return true;
        }
    }
    return false;
}

// `\*[ \t]*const[ \t]+[A-Za-z_][A-Za-z0-9_]*[ \t]*(=|\{|<SEMI>)`: a pointer's own `* const name` followed by an
// initializer or the end.
bool HasConstPointer(StringView s)
{
    for (usize i = 0; i < s.Length(); ++i)
    {
        if (s[i] != '*')
        {
            continue;
        }
        usize k = SkipBlanks(s, i + 1);
        if (!s.Substring(k).StartsWith("const"))
        {
            continue;
        }
        k += 5;
        const usize blanks = k;
        k = SkipBlanks(s, k);
        if (k == blanks || k >= s.Length() || !(IsWordChar(s[k]) && !(s[k] >= '0' && s[k] <= '9')))
        {
            continue;
        }
        while (k < s.Length() && IsWordChar(s[k]))
        {
            ++k;
        }
        k = SkipBlanks(s, k);
        if (k < s.Length() && (s[k] == '=' || s[k] == '{' || s.Substring(k).StartsWith("<SEMI>")))
        {
            return true;
        }
    }
    return false;
}

// `(=|\{).*$` removed: the text before the first `=` or `{`.
StringView Head(StringView code)
{
    for (usize i = 0; i < code.Length(); ++i)
    {
        if (code[i] == '=' || code[i] == '{')
        {
            return code.Substring(0, i);
        }
    }
    return code;
}

// `(=[^=]|\{[^}]*\}|<SEMI>)`
bool ObjectEnd(StringView code)
{
    for (usize i = 0; i < code.Length(); ++i)
    {
        if (code[i] == '=' && i + 1 < code.Length() && code[i + 1] != '=')
        {
            return true;
        }
        if (code[i] == '{' && code.Substring(i + 1).Find("}") != code.Length() - i - 1)
        {
            return true;
        }
        if (code.Substring(i).StartsWith("<SEMI>"))
        {
            return true;
        }
    }
    return false;
}

// `^[ \t]*(inline|static)[ \t]+(inline[ \t]+)?[A-Za-z_:<>0-9, ]+[ \t]*\(`: a function declaration after the keyword.
bool StartsFunctionDeclaration(StringView s)
{
    usize i = SkipBlanks(s, 0);
    if (s.Substring(i).StartsWith("inline"))
    {
        i += 6;
    }
    else if (s.Substring(i).StartsWith("static"))
    {
        i += 6;
    }
    else
    {
        return false;
    }
    const usize blanks_end = SkipBlanks(s, i);
    if (blanks_end == i)
    {
        return false;
    }
    // The blanks may give back all but one of their characters to the run of class characters that follows.
    for (usize start = i + 1; start <= blanks_end; ++start)
    {
        usize e = start;
        while (e < s.Length() &&
               (IsWordChar(s[e]) || s[e] == ':' || s[e] == '<' || s[e] == '>' || s[e] == ',' || s[e] == ' '))
        {
            ++e;
        }
        if (e == start)
        {
            continue;
        }
        e = SkipBlanks(s, e);
        if (e < s.Length() && s[e] == '(')
        {
            return true;
        }
    }
    return false;
}

// The script's cut of a line: a `//` that comes before any `/*` ends it; else the complete `/*...*/` that hold no `*`
// become a blank and an unclosed `/*` starts a block comment.
void Decomment(StringView in, bool* in_block, Text* out, bool* skip)
{
    Text code = vsebuild::MakeText("");
    gates::StripStringLiterals(in, &code);
    *skip = false;
    if (*in_block)
    {
        const usize close = code.View().Find("*/");
        if (close == code.Length())
        {
            *skip = true;
            return;
        }
        code = vsebuild::MakeText(code.View().Substring(close + 2));
        *in_block = false;
    }
    const usize line_at = code.View().Find("//");
    const usize open = code.View().Find("/*");
    if (line_at != code.Length() && (open == code.Length() || line_at < open))
    {
        code = vsebuild::MakeText(code.View().Substring(0, line_at));
    }
    else
    {
        // `/\*[^*]*\*/` -> " "
        Text replaced = vsebuild::MakeText("");
        const StringView s = code.View();
        for (usize i = 0; i < s.Length();)
        {
            if (s.Substring(i).StartsWith("/*"))
            {
                usize j = i + 2;
                while (j < s.Length() && s[j] != '*')
                {
                    ++j;
                }
                if (j + 1 < s.Length() && s[j] == '*' && s[j + 1] == '/')
                {
                    replaced.Append(' ');
                    i = j + 2;
                    continue;
                }
            }
            replaced.Append(s[i]);
            ++i;
        }
        code = vse::Move(replaced);
        const usize left = code.View().Find("/*");
        if (left != code.Length())
        {
            code = vsebuild::MakeText(code.View().Substring(0, left));
            *in_block = true;
        }
    }
    // `[ \t\\]+$` removed
    usize end = code.Length();
    while (end > 0 && (IsBlank(code.View()[end - 1]) || code.View()[end - 1] == '\\'))
    {
        --end;
    }
    *out = vsebuild::MakeText(code.View().Substring(0, end));
}

usize Count(StringView s, char c)
{
    usize n = 0;
    for (usize i = 0; i < s.Length(); ++i)
    {
        n += s[i] == c ? 1 : 0;
    }
    return n;
}

bool StartsWithBrace(StringView s, char brace)
{
    const usize i = SkipBlanks(s, 0);
    return i < s.Length() && s[i] == brace;
}

int Usage(StringView detail)
{
    vse::out::PrintError("shared_state_check: %.*s\nusage: shared_state_check --root <tree> [--allowlist <file>]\n",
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
        default_allowlist = vsebuild::Concat({root_text, "/tools/shared_state_check/allowlist.txt"});
        allowlist_path = default_allowlist.View();
    }
    gates::Report report;

    // The allow list: `path|reason` (the path is up to the first `|`, kept as written; the reason is at least one
    // character).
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
                continue;  // a comment or a blank line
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

    static const StringView kExtensions[] = {".h"};
    List<Text> files;
    if (!gates::ListSources(root, "engine", kExtensions, 1, &files))
    {
        vse::out::PrintError("shared_state_check: cannot read the tree under %s\n", root_text.Data());
        return 2;
    }
    gates::SortPaths(&files);
    static const char* const kNotVariable[] = {"class",   "struct",   "enum",      "union",  "using",
                                               "typedef", "template", "namespace", "friend", "operator"};
    static const char* const kNotInlineVariable[] = {"class", "struct",    "enum",     "union",
                                                     "using", "namespace", "template", "operator"};
    static const char* const kConstWords[] = {"constexpr", "const", "constinit"};
    for (const Text& file : files)
    {
        const StringView f = file.View();
        if (f.StartsWith("engine/third_party/"))
        {
            continue;
        }
        Text whole = vsebuild::MakeText("");
        if (!gates::ReadText(root, f, &whole))
        {
            vse::out::PrintError("shared_state_check: cannot read %s\n", file.CStr());
            return 2;
        }
        // The script's reading: `;`, `[` and `]` become tags, and a macro's continuation line ends the line.
        Text text = gates::ReplaceAll(whole.View(), ";", "<SEMI>");
        text = gates::ReplaceAll(text.View(), "[", "<LB>");
        text = gates::ReplaceAll(text.View(), "]", "<RB>");
        {
            // `\\[ \t]*\n` -> " \n"
            Text joined = vsebuild::MakeText("");
            const StringView s = text.View();
            for (usize i = 0; i < s.Length();)
            {
                if (s[i] == '\\')
                {
                    const usize k = SkipBlanks(s, i + 1);
                    if (k < s.Length() && s[k] == '\n')
                    {
                        joined.Append(" \n");
                        i = k + 1;
                        continue;
                    }
                }
                joined.Append(s[i]);
                ++i;
            }
            text = vse::Move(joined);
        }
        List<StringView> lines;
        gates::Lines(text.View(), &lines);
        bool in_block = false;
        Text stack = vsebuild::MakeText(
            "");  // one of `T` (a class, struct or union body) or `O` per open brace; the last is the innermost
        Text prev_code = vsebuild::MakeText("");
        for (usize n = 0; n < lines.Size(); ++n)
        {
            Text code_text = vsebuild::MakeText("");
            bool skip = false;
            Decomment(lines[n], &in_block, &code_text, &skip);
            if (skip || code_text.Length() == 0)
            {
                continue;
            }
            const StringView code = code_text.View();
            StringView why;
            usize keyword_count = 0;
            const bool has_static_prefix = (SkipKeywords(code, &keyword_count), keyword_count > 0);
            if (HasWord(code, "thread_local"))
            {
                why = "a thread_local";
            }
            else if (has_static_prefix && !StartsConstant(code) && !HasConstPointer(code) &&
                     !(code.Substring(SkipBlanks(code, 0)).StartsWith("static_assert")))
            {
                const StringView head = Head(code);
                if (head.Find("(") == head.Length() && !HasAnyWord(head, kNotVariable, 10) && ObjectEnd(code) &&
                    !StartsFunctionDeclaration(code))
                {
                    // Inside a class body a `static T name;` without `inline` only declares the member (defined in a
                    // .cpp).
                    const bool in_class = stack.Length() > 0 && stack.View()[stack.Length() - 1] == 'T';
                    if (!in_class || HasWord(code, "inline"))
                    {
                        why = "a non-const static object";
                    }
                }
            }
            else if (code.Substring(SkipBlanks(code, 0)).StartsWith("inline") &&
                     SkipBlanks(code, SkipBlanks(code, 0) + 6) > SkipBlanks(code, 0) + 6 &&
                     !HasAnyWord(code, kConstWords, 3))
            {
                const StringView head = Head(code);
                if (head.Find("(") == head.Length() && !HasAnyWord(head, kNotInlineVariable, 8) && ObjectEnd(code))
                {
                    why = "a non-const inline variable";
                }
            }
            if (why.Length() > 0)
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
                    char number[24];
                    vse::FormatTo(number, sizeof(number), "%zu", n + 1);
                    report.Problem(vsebuild::Concat(
                                       {f, ":", number, ": ", why,
                                        ": a header must not define mutable state (move it into the module's .cpp, or "
                                        "allow-list the header with a reason)"})
                                       .View());
                }
            }

            // Track the braces: the line's own text decides the kind of a `{` on it, a lone `{` takes the kind from the
            // line before (Allman).
            const usize opens = Count(code, '{');
            usize closes = Count(code, '}');
            if (StartsWithBrace(code, '}'))
            {
                for (usize i = 0; i < closes && stack.Length() > 0; ++i)
                {
                    stack = vsebuild::MakeText(stack.View().Substring(0, stack.Length() - 1));
                }
                closes = 0;
            }
            if (opens > closes)
            {
                const StringView kind_text = StartsWithBrace(code, '{') ? prev_code.View() : code;
                bool is_type = false;
                for (usize i = 0; i < kind_text.Length() && !is_type; ++i)
                {
                    if ((i == 0 || !IsWordChar(kind_text[i - 1])) &&
                        ((kind_text.Substring(i).StartsWith("class") && i + 5 < kind_text.Length() &&
                          IsBlank(kind_text[i + 5])) ||
                         (kind_text.Substring(i).StartsWith("struct") && i + 6 < kind_text.Length() &&
                          IsBlank(kind_text[i + 6])) ||
                         (kind_text.Substring(i).StartsWith("union") && i + 5 < kind_text.Length() &&
                          IsBlank(kind_text[i + 5]))))
                    {
                        is_type = true;
                    }
                }
                bool is_enum = false;
                for (usize i = 0; i < kind_text.Length() && !is_enum; ++i)
                {
                    is_enum = (i == 0 || !IsWordChar(kind_text[i - 1])) && kind_text.Substring(i).StartsWith("enum") &&
                              i + 4 < kind_text.Length() && IsBlank(kind_text[i + 4]);
                }
                const bool kind_is_type = is_type && !is_enum && kind_text.Find("(") == kind_text.Length();
                for (usize i = 0; i < opens - closes; ++i)
                {
                    stack.Append(kind_is_type ? 'T' : 'O');
                }
            }
            else if (closes > opens)
            {
                for (usize i = 0; i < closes - opens && stack.Length() > 0; ++i)
                {
                    stack = vsebuild::MakeText(stack.View().Substring(0, stack.Length() - 1));
                }
            }
            prev_code = vsebuild::MakeText(code);
        }
    }
    for (usize a = 0; a < allowed.Size(); ++a)
    {
        if (!allowed_used[a])
        {
            report.Problem(
                vsebuild::Concat({allowlist_path, ": stale entry ", allowed[a].View(), ": it exempts nothing"}).View());
        }
    }
    if (report.Count() > 0)
    {
        vse::out::PrintError("shared_state_check: %zu violation(s)\n", report.Count());
        return 1;
    }
    vse::out::Print("shared_state_check: ok\n");
    return 0;
}
