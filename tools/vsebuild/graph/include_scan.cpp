#include "graph/include_scan.h"

#include "io/file_system.h"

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

vse::StringView DirectoryOf(vse::StringView path)
{
    for (vse::usize i = path.Length(); i > 0; --i)
    {
        if (path[i - 1] == '/')
        {
            return path.Substring(0, i - 1);
        }
    }
    return vse::StringView("");
}

// Joins and folds `.` and `..`, `/`-separated; a `..` that climbs above the start stays (the path is then outside the
// root, as CMake's file(RELATIVE_PATH) would give it).
Text JoinNormalized(vse::StringView base, vse::StringView rel)
{
    List<vse::StringView> parts;
    auto push_all = [&parts](vse::StringView text)
    {
        vse::usize start = 0;
        for (vse::usize i = 0; i <= text.Length(); ++i)
        {
            if (i == text.Length() || text[i] == '/')
            {
                const vse::StringView part = text.Substring(start, i - start);
                start = i + 1;
                if (part.Length() == 0 || part == ".")
                {
                    continue;
                }
                if (part == ".." && parts.Size() > 0 && !(parts[parts.Size() - 1] == ".."))
                {
                    parts.Pop();
                    continue;
                }
                parts.Push(part);
            }
        }
    };
    push_all(base);
    push_all(rel);
    Text out(vse::HeapAllocator::Default());
    for (vse::usize i = 0; i < parts.Size(); ++i)
    {
        if (i > 0)
        {
            out.Append('/');
        }
        out.Append(parts[i]);
    }
    return out;
}

namespace
{

Text IncludeLowerCase(vse::StringView text)
{
    Text out = MakeText("");
    for (vse::usize i = 0; i < text.Length(); ++i)
    {
        const char c = text[i];
        out.Append(c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c);
    }
    return out;
}

}  // namespace

void ListedTrees::AddRoot(vse::StringView dir)
{
    roots_.Push(MakeText(dir));
}

void ListedTrees::AddFile(vse::StringView path)
{
    files_.Insert(MakeText(path), true);
    if (fold_case_)
    {
        folded_.Insert(IncludeLowerCase(path), true);
    }
}

bool ListedTrees::CertainlyAbsent(vse::StringView path) const
{
    bool under = false;
    for (const Text& r : roots_)
    {
        if (path.Length() > r.Length() && path.StartsWith(r.View()) && path[r.Length()] == '/')
        {
            under = true;
            break;
        }
    }
    if (!under)
    {
        return false;
    }
    vse::usize start = 0;
    for (vse::usize i = 0; i <= path.Length(); ++i)
    {
        if (i != path.Length() && path[i] != '/')
        {
            continue;
        }
        const vse::StringView part = path.Substring(start, i - start);
        start = i + 1;
        // A listed entry that is a prefix of the path is not a directory the listing entered (a link to one).
        if (i != path.Length() && files_.Find(MakeText(path.Substring(0, i))) != nullptr)
        {
            return false;
        }
        if (part == "." || part == ".." || part == "fixtures" || part.Length() == 0 || part.Contains("\\"))
        {
            return false;
        }
    }
    return !fold_case_ || folded_.Find(IncludeLowerCase(path)) == nullptr;
}

bool ResolveInclude(const vse::io::Path& root, vse::StringView including_file, vse::StringView include,
                    const List<Text>& include_dirs, Text* out, IncludeAnswers* answers, const ListedTrees* listed)
{
    const vse::StringView dir = DirectoryOf(including_file);
    for (vse::usize b = 0; b <= include_dirs.Size(); ++b)
    {
        const vse::StringView base = b == 0 ? dir : include_dirs[b - 1].View();
        // The file system answers for the path as written (as the compiler opens it: `ghost/..` needs `ghost`, and a
        // link is followed); the folded form only names the file.
        Text written = MakeText(base);
        if (written.Length() > 0)
        {
            written.Append('/');
        }
        written.Append(include);
        const bool* known = answers != nullptr ? answers->Find(written) : nullptr;
        if (known == nullptr && listed != nullptr && listed->CertainlyAbsent(written.View()))
        {
            continue;  // under a directory the scan listed whole, and not in the listing
        }
        const bool exists = known != nullptr ? *known : vse::io::Exists(root.Join(written.View()));
        if (known == nullptr && answers != nullptr)
        {
            answers->Insert(MakeText(written.View()), exists);
        }
        if (exists)
        {
            *out = JoinNormalized(base, include);
            return true;
        }
    }
    return false;
}

}  // namespace vsebuild
