#include "graph/include_scan.h"

namespace vsebuild
{
namespace
{

bool IsIncludeBlank(char c)
{
    return c == ' ' || c == '\t';
}

// Skips blanks from `i`; returns the new index.
vse::usize SkipBlanks(vse::StringView line, vse::usize i)
{
    while (i < line.Length() && IsIncludeBlank(line[i]))
    {
        ++i;
    }
    return i;
}

// If `line` has `word` at `i`, returns true and moves `i` past it.
bool Eat(vse::StringView line, vse::usize* i, vse::StringView word)
{
    if (line.Substring(*i).StartsWith(word))
    {
        *i += word.Length();
        return true;
    }
    return false;
}

// Reads `"path"` or `<path>` at `i` (the closing delimiter required, the path at least one character).
bool ReadDelimited(vse::StringView line, vse::usize i, bool* angled, vse::StringView* path)
{
    if (i >= line.Length() || (line[i] != '"' && line[i] != '<'))
    {
        return false;
    }
    const char close = line[i] == '"' ? '"' : '>';
    const vse::usize start = i + 1;
    vse::usize end = start;
    while (end < line.Length() && line[end] != close)
    {
        ++end;
    }
    if (end >= line.Length() || end == start)
    {
        return false;
    }
    *angled = close == '>';
    *path = line.Substring(start, end - start);
    return true;
}

template <typename Visit> void ForEachLine(vse::StringView text, Visit visit)
{
    vse::usize start = 0;
    vse::u32 number = 0;
    while (start < text.Length())
    {
        vse::usize end = start;
        while (end < text.Length() && text[end] != '\n')
        {
            ++end;
        }
        ++number;
        if (!visit(text.Substring(start, end - start), number))
        {
            return;
        }
        start = end + 1;
    }
}

}  // namespace

void ScanIncludes(vse::StringView text, List<IncludeLine>* out)
{
    ForEachLine(text,
                [out](vse::StringView line, vse::u32 number)
                {
                    vse::usize i = SkipBlanks(line, 0);
                    if (i >= line.Length() || line[i] != '#')
                    {
                        return true;
                    }
                    i = SkipBlanks(line, i + 1);
                    if (!Eat(line, &i, "include") && !Eat(line, &i, "import"))
                    {
                        return true;
                    }
                    i = SkipBlanks(line, i);
                    bool angled = false;
                    vse::StringView path;
                    if (ReadDelimited(line, i, &angled, &path))
                    {
                        out->Push(IncludeLine{number, angled, MakeText(path)});
                    }
                    return true;
                });
}

vse::u32 FindIncludeLine(vse::StringView text, vse::StringView path, bool angled)
{
    vse::u32 found = 0;
    ForEachLine(text,
                [&](vse::StringView line, vse::u32 number)
                {
                    for (vse::usize at = 0; at < line.Length(); ++at)
                    {
                        vse::usize i = at;
                        if (!Eat(line, &i, "include") && !Eat(line, &i, "import"))
                        {
                            continue;
                        }
                        i = SkipBlanks(line, i);
                        bool is_angled = false;
                        vse::StringView inner;
                        if (ReadDelimited(line, i, &is_angled, &inner) && is_angled == angled && inner == path)
                        {
                            found = number;
                            return false;
                        }
                    }
                    return true;
                });
    return found;
}

}  // namespace vsebuild
