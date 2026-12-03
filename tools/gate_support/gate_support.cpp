#include "gate_support.h"

#include "io/directory.h"
#include "io/file.h"
#include "log/output.h"

namespace gates
{

const StringView kSourceExtensions[9] = {".h", ".hpp", ".cpp", ".cc", ".inl", ".inc", ".mm", ".m", ".c"};

void Report::Problem(StringView text)
{
    vse::out::PrintError("error: %.*s\n", static_cast<int>(text.Length()), text.Data());
    ++count_;
}

namespace
{

bool IsBlank(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v';
}

struct Collect
{
    StringView root;
    const StringView* extensions;
    usize extension_count;
    List<Text>* out;
};

vse::io::WalkAction Visit(void* user, const vse::io::WalkEntry& entry)
{
    Collect& c = *static_cast<Collect*>(user);
    if (!entry.error.Ok() || entry.type == vse::io::FileType::Directory)
    {
        return vse::io::WalkAction::Continue;
    }
    bool wanted = false;
    for (usize i = 0; i < c.extension_count; ++i)
    {
        wanted = wanted || entry.name.EndsWith(c.extensions[i]);
    }
    if (!wanted)
    {
        return vse::io::WalkAction::Continue;
    }
    StringView tail = entry.path.View().Substring(c.root.Length());
    while (tail.Length() > 0 && (tail[0] == '/' || tail[0] == '\\'))
    {
        tail = tail.Substring(1);
    }
    Text rel(vse::HeapAllocator::Default());
    for (usize i = 0; i < tail.Length(); ++i)
    {
        rel.Append(tail[i] == '\\' ? '/' : tail[i]);
    }
    c.out->Push(vse::Move(rel));
    return vse::io::WalkAction::Continue;
}

}  // namespace

StringView Strip(StringView text)
{
    usize begin = 0;
    usize end = text.Length();
    while (begin < end && IsBlank(text[begin]))
    {
        ++begin;
    }
    while (end > begin && IsBlank(text[end - 1]))
    {
        --end;
    }
    return text.Substring(begin, end - begin);
}

void Split(StringView text, char separator, List<StringView>* parts)
{
    usize start = 0;
    for (usize i = 0; i <= text.Length(); ++i)
    {
        if (i == text.Length() || text[i] == separator)
        {
            parts->Push(text.Substring(start, i - start));
            start = i + 1;
        }
    }
}

bool Covers(StringView entry, StringView file)
{
    return (entry.EndsWith("/") && file.StartsWith(entry)) || entry == file;
}

bool ReadTextAt(StringView path_text, Text* out)
{
    vse::io::Path path;
    List<vse::u8> bytes;
    if (!vse::io::Path::Parse(path_text, vse::io::NativePathStyle(), &path) ||
        !vse::io::ReadFile(path, &bytes, vse::u64{256} * 1024 * 1024).Ok())
    {
        return false;
    }
    *out = vsebuild::MakeText(StringView(reinterpret_cast<const char*>(bytes.Data()), bytes.Size()));
    return true;
}

bool ReadText(const vse::io::Path& root, StringView rel, Text* out)
{
    List<vse::u8> bytes;
    if (!vse::io::ReadFile(root.Join(rel), &bytes, vse::u64{256} * 1024 * 1024).Ok())
    {
        return false;
    }
    *out = vsebuild::MakeText(StringView(reinterpret_cast<const char*>(bytes.Data()), bytes.Size()));
    return true;
}

bool ListSources(const vse::io::Path& root, StringView dirs, const StringView* extensions, usize extension_count,
                 List<Text>* out)
{
    List<StringView> names;
    Split(dirs, ';', &names);
    List<Text> found;
    for (const StringView name : names)
    {
        const vse::io::Path dir = root.Join(name);
        if (name.Length() == 0 || !vse::io::Exists(dir))
        {
            continue;
        }
        Collect collect{root.View(), extensions, extension_count, &found};
        vse::io::WalkOptions options;
        options.max_depth = 128;
        options.sorted = true;
        if (!vse::io::WalkDirectory(dir, options, &Visit, &collect).Ok())
        {
            return false;
        }
    }
    // In the order of `dirs`, sorted within each, and each file once (a directory named twice lists its files once).
    for (usize i = 0; i < found.Size(); ++i)
    {
        bool seen = false;
        for (usize j = 0; j < out->Size() && !seen; ++j)
        {
            seen = (*out)[j].View() == found[i].View();
        }
        if (!seen)
        {
            out->Push(vse::Move(found[i]));
        }
    }
    return true;
}

void Lines(StringView text, List<StringView>* lines)
{
    Split(text, '\n', lines);
}

bool CodeLines::Next(StringView line, bool keep_strings, Text* code_out)
{
    Text code = vsebuild::MakeText("");
    // A character literal ('x', '\n') becomes '', the way the scripts' regular expression reads it.
    for (usize i = 0; i < line.Length();)
    {
        if (line[i] == '\'' && i + 2 < line.Length() && line[i + 1] != '\'' && line[i + 1] != '\\' &&
            line[i + 2] == '\'')
        {
            code.Append("''");
            i += 3;
        }
        else if (line[i] == '\'' && i + 3 < line.Length() && line[i + 1] == '\\' && line[i + 3] == '\'')
        {
            code.Append("''");
            i += 4;
        }
        else
        {
            code.Append(line[i]);
            ++i;
        }
    }
    if (!keep_strings)
    {
        Text stripped = vsebuild::MakeText("");
        const StringView s = code.View();
        for (usize i = 0; i < s.Length();)
        {
            usize end = s.Length();
            if (s[i] == '"')
            {
                usize j = i + 1;
                while (j < s.Length() && s[j] != '"' && !(s[j] == '\\' && j + 1 >= s.Length()))
                {
                    j += s[j] == '\\' ? 2 : 1;
                }
                if (j < s.Length() && s[j] == '"')
                {
                    end = j;
                }
            }
            if (end != s.Length())
            {
                stripped.Append("\"\"");
                i = end + 1;
            }
            else
            {
                stripped.Append(s[i]);
                ++i;
            }
        }
        code = vse::Move(stripped);
    }
    if (in_block_)
    {
        const usize close = code.View().Find("*/");
        if (close == code.Length())
        {
            return false;
        }
        code = vsebuild::MakeText(code.View().Substring(close + 2));
        in_block_ = false;
    }
    // Whole block comments on the line become a blank.
    Text no_blocks = vsebuild::MakeText("");
    for (usize i = 0; i < code.Length();)
    {
        const StringView rest = code.View().Substring(i);
        if (rest.StartsWith("/*"))
        {
            const usize close = rest.Substring(2).Find("*/");
            if (close != rest.Length() - 2)
            {
                no_blocks.Append(' ');
                i += 2 + close + 2;
                continue;
            }
        }
        no_blocks.Append(code.View()[i]);
        ++i;
    }
    code = vse::Move(no_blocks);
    const usize slashes = code.View().Find("//");
    if (slashes != code.Length())
    {
        code = vsebuild::MakeText(code.View().Substring(0, slashes));
    }
    const usize open = code.View().Find("/*");
    if (open != code.Length() && code.View().Find("*/") == code.Length())
    {
        code = vsebuild::MakeText(code.View().Substring(0, open));
        in_block_ = true;
    }
    *code_out = vse::Move(code);
    return true;
}

}  // namespace gates
