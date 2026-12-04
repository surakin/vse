#include "gate_support.h"

#include "algorithm.h"
#include "io/directory.h"
#include "io/file.h"
#include "log/output.h"
#include "os/command_line.h"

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

// Where the scripts' `^(([^"/]|"([^"\\]|\.)*"|/[^/])*)//.*$` cuts a line (its length when it does not match): at the
// first `//` that is not inside a string literal; a string literal with a backslash in it, or one that is not closed,
// is not read as a string, and then the pattern does not match at all.
usize LineCommentStart(StringView line)
{
    usize i = 0;
    while (i < line.Length())
    {
        if (line.Substring(i).StartsWith("//"))
        {
            return i;
        }
        if (line[i] == '"')
        {
            usize j = i + 1;
            while (j < line.Length() && line[j] != '"' && line[j] != '\\')
            {
                ++j;
            }
            if (j >= line.Length() || line[j] != '"')
            {
                return line.Length();
            }
            i = j + 1;
        }
        else if (line[i] == '/')
        {
            if (i + 1 >= line.Length())
            {
                return line.Length();
            }
            i += 2;
        }
        else
        {
            ++i;
        }
    }
    return line.Length();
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
        List<Text> in_dir;
        Collect collect{root.View(), extensions, extension_count, &in_dir};
        vse::io::WalkOptions options;
        options.max_depth = 128;
        options.sorted = true;
        if (!vse::io::WalkDirectory(dir, options, &Visit, &collect).Ok())
        {
            return false;
        }
        // CMake's file(GLOB_RECURSE) lists a directory's files sorted by their whole path ("a-b/x.h", "a.h", "a/b.h"),
        // not directory by directory.
        SortPaths(&in_dir);
        for (Text& t : in_dir)
        {
            found.Push(vse::Move(t));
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
    // CMake's file(READ) and file(STRINGS) give no carriage return at the end of a line of a CRLF file.
    for (usize i = 0; i < lines->Size(); ++i)
    {
        StringView& l = (*lines)[i];
        if (l.Length() > 0 && l[l.Length() - 1] == '\r')
        {
            l = l.Substring(0, l.Length() - 1);
        }
    }
}

void StripStringLiterals(StringView text, Text* out)
{
    Text stripped = vsebuild::MakeText("");
    const StringView s = text;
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
    *out = vse::Move(stripped);
}

bool CodeLines::Next(StringView line, const CodeOptions& options, Text* code_out)
{
    Text code = vsebuild::MakeText("");
    // A character literal ('x', '\n') becomes '', the way the scripts' regular expression reads it.
    for (usize i = 0; i < line.Length();)
    {
        if (!options.strip_characters)
        {
            code.Append(line[i]);
            ++i;
        }
        else if (line[i] == '\'' && i + 2 < line.Length() && line[i + 1] != '\'' && line[i + 1] != '\\' &&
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
    if (options.strip_strings)
    {
        StripStringLiterals(code.View(), &code);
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
    const usize slashes = options.line_comment_after_strings ? LineCommentStart(code.View()) : code.View().Find("//");
    if (slashes != code.Length())
    {
        code = vsebuild::MakeText(code.View().Substring(0, slashes));
    }
    const usize open = code.View().Find("/*");
    if (open != code.Length() && (options.open_on_any_comment_start || code.View().Find("*/") == code.Length()))
    {
        code = vsebuild::MakeText(code.View().Substring(0, open));
        in_block_ = true;
    }
    *code_out = vse::Move(code);
    return true;
}

Text StripQuotedPairs(StringView s)
{
    Text out = vsebuild::MakeText("");
    for (usize i = 0; i < s.Length();)
    {
        if (s[i] == '"')
        {
            usize j = i + 1;
            while (j < s.Length() && s[j] != '"')
            {
                ++j;
            }
            if (j < s.Length())
            {
                out.Append("\"\"");
                i = j + 1;
                continue;
            }
        }
        out.Append(s[i]);
        ++i;
    }
    return out;
}

Text TagText(StringView text)
{
    Text tagged(vse::HeapAllocator::Default());
    for (usize i = 0; i < text.Length(); ++i)
    {
        const char c = text[i];
        if (c == ';')
        {
            tagged.Append("<SEMI>");
        }
        else if (c == '[')
        {
            tagged.Append("<LB>");
        }
        else if (c == ']')
        {
            tagged.Append("<RB>");
        }
        else
        {
            tagged.Append(c);
        }
    }
    return tagged;
}

void SortPaths(List<Text>* paths)
{
    vse::Sort(vse::Span<Text>(paths->Data(), paths->Size()),
              [](const Text& a, const Text& b) { return a.View() < b.View(); });
}

Text ReplaceAll(StringView text, StringView from, StringView to)
{
    Text out = vsebuild::MakeText("");
    usize i = 0;
    while (i < text.Length())
    {
        if (from.Length() > 0 && text.Substring(i).StartsWith(from))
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

void AllowList::Load(StringView path, Report* report)
{
    path_ = vsebuild::MakeText(path);
    Text text = vsebuild::MakeText("");
    if (!ReadTextAt(path, &text))
    {
        return;
    }
    List<StringView> lines;
    Lines(text.View(), &lines);
    for (const StringView raw : lines)
    {
        const StringView line = Strip(raw);
        if (line.Length() == 0 || line[0] == '#')
        {
            continue;
        }
        const usize bar = line.IndexOf('|');
        if (bar == line.Length() || bar < 1)
        {
            report->Problem(vsebuild::Concat({path, ": an entry needs `path|reason`: ", line}).View());
            continue;
        }
        Entry entry;
        entry.path = vsebuild::MakeText(line.Substring(0, bar));
        entry.reason = vsebuild::MakeText(Strip(line.Substring(bar + 1)));
        if (entry.reason.Length() == 0)
        {
            report->Problem(vsebuild::Concat({path, ": the entry for ", entry.path.View(), " has no reason"}).View());
        }
        entries.Push(vse::Move(entry));
    }
}

int AllowList::Find(StringView file) const
{
    int found = -1;
    for (usize i = 0; i < entries.Size(); ++i)
    {
        if (Covers(entries[i].path.View(), file))
        {
            found = static_cast<int>(i);
        }
    }
    return found;
}

bool IsIdentifierChar(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

bool InList(const char* const* list, usize count, StringView name)
{
    for (usize i = 0; i < count; ++i)
    {
        if (name == StringView(list[i]))
        {
            return true;
        }
    }
    return false;
}

bool HasCall(StringView code, const char* const* names, usize name_count, const char* not_before,
             const char* const* prefixes, usize prefix_count)
{
    for (usize t = 0; t < code.Length(); ++t)
    {
        if (t > 0)
        {
            const char before = code[t - 1];
            bool excluded = IsIdentifierChar(before);
            for (const char* p = not_before; *p != '\0'; ++p)
            {
                excluded = excluded || before == *p;
            }
            if (excluded)
            {
                continue;
            }
        }
        // The start of the name: after a prefix that is there, or right here.
        usize starts[8];
        usize start_count = 0;
        for (usize p = 0; p < prefix_count && start_count < 7; ++p)
        {
            if (code.Substring(t).StartsWith(StringView(prefixes[p])))
            {
                starts[start_count++] = t + StringView(prefixes[p]).Length();
            }
        }
        starts[start_count++] = t;
        for (usize s = 0; s < start_count; ++s)
        {
            usize end = starts[s];
            while (end < code.Length() && IsIdentifierChar(code[end]))
            {
                ++end;
            }
            if (end == starts[s] || !InList(names, name_count, code.Substring(starts[s], end - starts[s])))
            {
                continue;
            }
            while (end < code.Length() && (code[end] == ' ' || code[end] == '\t'))
            {
                ++end;
            }
            if (end < code.Length() && code[end] == '(')
            {
                return true;
            }
        }
    }
    return false;
}

namespace
{

int Usage(const char* gate, StringView detail)
{
    vse::out::PrintError("%s: %.*s\nusage: %s --root <tree> [--allowlist <file>]\n", gate,
                         static_cast<int>(detail.Length()), detail.Data(), gate);
    return 64;
}

}  // namespace

bool ParseGateArguments(const char* gate, int argc, char** argv, GateArguments* out, int* status)
{
    static const vse::os::CommandLineOption options[] = {{"root", true}, {"allowlist", true}};
    const vse::os::CommandLine<vse::HeapAllocator> line(vse::HeapAllocator::Default(), argc, argv,
                                                        vse::Span<const vse::os::CommandLineOption>(options, 2));
    StringView root_text;
    if (!line.Ok() || line.ArgCount() != 0 || !line.TryGetOption("root", root_text))
    {
        *status = Usage(gate, line.Ok() ? StringView("--root is required, and nothing else") : line.Error());
        return false;
    }
    if (!vse::io::Path::Parse(root_text, vse::io::NativePathStyle(), &out->root))
    {
        *status = Usage(gate, "--root is not a path");
        return false;
    }
    out->root_text = vsebuild::MakeText(root_text);
    StringView allowlist_path;
    if (line.TryGetOption("allowlist", allowlist_path))
    {
        out->allowlist = vsebuild::MakeText(allowlist_path);
    }
    else
    {
        out->allowlist = vsebuild::Concat({root_text, "/tools/", gate, "/allowlist.txt"});
    }
    return true;
}

}  // namespace gates
