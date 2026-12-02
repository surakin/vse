#include "rules/build_paths.h"

#include "text_fields.h"

namespace vsebuild
{

namespace
{

using vse::StringView;
using vse::usize;

bool IsIdentifier(StringView s)
{
    if (s.Length() == 0 || (s[0] >= '0' && s[0] <= '9'))
    {
        return false;
    }
    for (usize i = 0; i < s.Length(); ++i)
    {
        const char c = s[i];
        const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
        if (!ok)
        {
            return false;
        }
    }
    return true;
}

// The words of a line, up to a `#`.
void LineWords(StringView line, List<Text>* words)
{
    usize i = 0;
    while (i < line.Length())
    {
        while (i < line.Length() && (line[i] == ' ' || line[i] == '\t' || line[i] == '\r'))
        {
            ++i;
        }
        if (i >= line.Length() || line[i] == '#')
        {
            return;
        }
        usize end = i;
        while (end < line.Length() && line[end] != ' ' && line[end] != '\t' && line[end] != '\r')
        {
            ++end;
        }
        words->Push(MakeText(line.Substring(i, end - i)));
        i = end;
    }
}

Text LineNumberText(usize n)
{
    char digits[24];
    usize len = 0;
    do
    {
        digits[len++] = static_cast<char>('0' + n % 10);
        n /= 10;
    } while (n > 0);
    Text out = MakeText("");
    while (len > 0)
    {
        out.Append(digits[--len]);
    }
    return out;
}

// A path with `/` separators, as the table's values and the header both write them.
Text Slashed(StringView path)
{
    Text out = MakeText("");
    for (usize i = 0; i < path.Length(); ++i)
    {
        out.Append(path[i] == '\\' ? '/' : path[i]);
    }
    return out;
}

Text Under(StringView base, StringView rest)
{
    Text out = Slashed(base);
    if (rest == StringView("."))
    {
        return out;
    }
    if (out.Length() > 0 && out.View()[out.Length() - 1] != '/')
    {
        out.Append('/');
    }
    out.Append(rest);
    return out;
}

Text Replaced(StringView text, StringView from, StringView to)
{
    Text out = MakeText("");
    usize i = 0;
    while (i < text.Length())
    {
        if (text.Substring(i).StartsWith(from))
        {
            out.Append(to);
            i += from.Length();
        }
        else
        {
            out.Append(text[i]);
            ++i;
        }
    }
    return out;
}

// The text of a C string literal's body: backslash and quote escaped.
void AppendEscaped(Text* out, StringView s)
{
    for (usize i = 0; i < s.Length(); ++i)
    {
        if (s[i] == '\\' || s[i] == '"')
        {
            out->Append('\\');
        }
        out->Append(s[i]);
    }
}

}  // namespace

bool ParsePathTable(StringView text, List<PathEntry>* out, Text* error)
{
    usize line_no = 0;
    usize at = 0;
    while (at <= text.Length())
    {
        usize end = at;
        while (end < text.Length() && text[end] != '\n')
        {
            ++end;
        }
        ++line_no;
        List<Text> words;
        LineWords(text.Substring(at, end - at), &words);
        at = end + 1;
        if (words.Size() == 0)
        {
            continue;
        }
        PathEntry e;
        e.name = MakeText(words[0]);
        const Text where = Concat({"line ", LineNumberText(line_no).View(), ": "});
        if (!IsIdentifier(e.name.View()))
        {
            *error = Concat({where.View(), "'", e.name.View(), "' is not a name"});
            return false;
        }
        for (const PathEntry& other : *out)
        {
            if (other.name == e.name)
            {
                *error = Concat({where.View(), e.name.View(), " is listed twice"});
                return false;
            }
        }
        if (words.Size() < 2)
        {
            *error = Concat({where.View(), e.name.View(), " has no kind"});
            return false;
        }
        e.kind = MakeText(words[1]);
        const bool valued = e.kind == StringView("source") || e.kind == StringView("build") ||
                            e.kind == StringView("program");
        const bool bare = e.kind == StringView("compiler") || e.kind == StringView("sdk");
        if (!valued && !bare)
        {
            *error = Concat({where.View(), "unknown kind '", e.kind.View(), "'"});
            return false;
        }
        usize next = 2;
        if (valued)
        {
            if (words.Size() < 3)
            {
                *error = Concat({where.View(), e.name.View(), " has no value"});
                return false;
            }
            e.value = MakeText(words[2]);
            next = 3;
        }
        for (usize w = next; w < words.Size(); ++w)
        {
            if (words[w].View() == StringView("wide"))
            {
                e.wide = true;
            }
            else if (words[w].View().StartsWith("prefix="))
            {
                e.prefix = MakeText(words[w].View().Substring(7));
            }
            else
            {
                *error = Concat(
                    {where.View(), "unexpected '", words[w].View(), "' (only `wide` and `prefix=` may follow)"});
                return false;
            }
        }
        out->Push(vse::Move(e));
    }
    return true;
}

void PathTablePrograms(const List<PathEntry>& table, List<Text>* out)
{
    for (const PathEntry& e : table)
    {
        if (e.kind == StringView("program"))
        {
            out->Push(MakeText(e.value));
        }
    }
}

Text RenderBuildPaths(const List<PathEntry>& table, const PathValues& v)
{
    Text out = MakeText(
        "// Generated by the build (tools/vsebuild/build_paths.txt): do not edit. The paths of the source tree and the build\n"
        "// tree that programs and tests read; one header per flavor.\n"
        "#pragma once\n\nnamespace vse::build_paths\n{\n\n");
    for (const PathEntry& e : table)
    {
        Text path = MakeText("");
        if (e.kind == StringView("source"))
        {
            path = Under(v.root.View(), e.value.View());
        }
        else if (e.kind == StringView("build"))
        {
            const Text a = Replaced(e.value.View(), "{flavor}", v.flavor.View());
            path = Under(v.build.View(), Replaced(a.View(), "{suffix}", v.suffix.View()).View());
        }
        else if (e.kind == StringView("compiler"))
        {
            path = Slashed(v.compiler.View());
        }
        else if (e.kind == StringView("sdk"))
        {
            path = Slashed(v.sdk.View());
        }
        else
        {
            bool found = false;
            for (const Text& p : v.programs)
            {
                const usize bar = p.View().Find("|");
                if (bar != p.Length() && p.View().Substring(0, bar) == e.value.View())
                {
                    path = Slashed(p.View().Substring(bar + 1));
                    found = true;
                    break;
                }
            }
            if (!found)
            {
                continue;
            }
        }
        out.Append("inline constexpr char ");
        out.Append(e.name.View());
        out.Append("[] = \"");
        AppendEscaped(&out, e.prefix.View());
        AppendEscaped(&out, path.View());
        out.Append("\";\n");
        if (e.wide)
        {
            out.Append("inline constexpr wchar_t ");
            out.Append(e.name.View());
            out.Append("_W[] = L\"");
            AppendEscaped(&out, e.prefix.View());
            AppendEscaped(&out, path.View());
            out.Append("\";\n");
        }
    }
    out.Append("\n}  // namespace vse::build_paths\n");
    return out;
}

}  // namespace vsebuild
