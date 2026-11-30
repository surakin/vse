#include "deps/depfile.h"

#include "containers/array.h"
#include "containers/hash_map.h"
#include "cstr/format.h"

namespace vsebuild
{
namespace
{

using vse::StringView;
using vse::usize;

using Seen = vse::HashMap<Text, bool, vse::HeapAllocator>;

// Appends `item` unless `seen` already has it (a hash set beside the ordered list, so a long list stays linear).
void AddOnce(List<Text>* list, Seen* seen, StringView item)
{
    const Text key = MakeText(item);
    if (seen->Contains(key))
    {
        return;
    }
    seen->Insert(MakeText(item), true);
    list->Push(MakeText(item));
}

}  // namespace

bool ParseDepfile(StringView text, List<Text>* targets, List<Text>* dependencies, Text* error)
{
    // Collected here and handed over only when the whole file parses.
    List<Text> all_targets;
    List<Text> all_deps;
    Seen seen_targets(vse::HeapAllocator::Default());
    Seen seen_deps(vse::HeapAllocator::Default());
    // One pass over the text, logical line by logical line (continuations joined), splitting words.
    Text word(vse::HeapAllocator::Default());
    bool seen_colon = false;
    List<Text> rule_targets;
    List<Text> rule_deps;
    vse::u32 line = 1;
    auto end_word = [&]()
    {
        if (word.Length() == 0)
        {
            return;
        }
        (seen_colon ? rule_deps : rule_targets).Push(MakeText(word.View()));
        word = MakeText("");
    };
    auto end_rule = [&]() -> bool
    {
        end_word();
        if (!seen_colon && rule_targets.Size() > 0)
        {
            *error = MakeText("line ");
            vse::Array<char, 16> n;
            vse::FormatTo(n.Data(), n.Size(), "%u", line);
            error->Append(n.Data());
            error->Append(": no ':' between the targets and the dependencies");
            return false;
        }
        if (rule_deps.Size() > 0)
        {
            for (const Text& t : rule_targets)
            {
                AddOnce(&all_targets, &seen_targets, t.View());
            }
            for (const Text& d : rule_deps)
            {
                AddOnce(&all_deps, &seen_deps, d.View());
            }
        }
        rule_targets.Clear();
        rule_deps.Clear();
        seen_colon = false;
        return true;
    };
    for (usize i = 0; i < text.Length(); ++i)
    {
        const char c = text[i];
        if (c == '\\' && i + 1 < text.Length())
        {
            const char next = text[i + 1];
            if (next == '\n' || (next == '\r' && i + 2 < text.Length() && text[i + 2] == '\n'))
            {
                end_word();  // a continuation separates words like a blank
                i += next == '\n' ? 1 : 2;
                ++line;
                continue;
            }
            if (next == ' ' || next == '#')
            {
                word.Append(next);
                ++i;
                continue;
            }
            word.Append(c);  // a literal backslash (C:\dir\file.h)
            continue;
        }
        if (c == '$' && i + 1 < text.Length() && text[i + 1] == '$')
        {
            word.Append('$');
            ++i;
            continue;
        }
        if (c == '\n' || c == '\r')
        {
            if (c == '\n')
            {
                if (!end_rule())
                {
                    return false;
                }
                ++line;
            }
            continue;
        }
        if (c == ' ' || c == '\t')
        {
            end_word();
            continue;
        }
        // The rule's colon: followed by a blank or the end, and not a drive letter's (`C:\`, `C:/`).
        if (c == ':' && !seen_colon &&
            (i + 1 == text.Length() || text[i + 1] == ' ' || text[i + 1] == '\t' || text[i + 1] == '\n' ||
             text[i + 1] == '\r'))
        {
            end_word();
            seen_colon = true;
            continue;
        }
        word.Append(c);
    }
    if (!end_rule())
    {
        return false;
    }
    for (Text& t : all_targets)
    {
        targets->Push(vse::Move(t));
    }
    for (Text& d : all_deps)
    {
        if (!seen_targets.Contains(d))  // a target of another rule (a generated header) is not a dependency
        {
            dependencies->Push(vse::Move(d));
        }
    }
    return true;
}

bool DetectShowIncludesPrefix(StringView output, StringView header, Text* prefix)
{
    usize start = 0;
    while (start < output.Length())
    {
        usize end = start;
        while (end < output.Length() && output[end] != '\n')
        {
            ++end;
        }
        StringView line = output.Substring(start, end - start);
        start = end + 1;
        while (line.Length() > 0 && line[line.Length() - 1] == '\r')
        {
            line = line.Substring(0, line.Length() - 1);
        }
        if (!line.EndsWith(header) || line.Length() == header.Length())
        {
            continue;
        }
        StringView before = line.Substring(0, line.Length() - header.Length());
        while (before.Length() > 0 && (before[before.Length() - 1] == ' ' || before[before.Length() - 1] == '\t'))
        {
            before = before.Substring(0, before.Length() - 1);
        }
        if (before.Length() == 0)
        {
            continue;
        }
        *prefix = MakeText(before);
        return true;
    }
    return false;
}

void ParseShowIncludes(StringView output, StringView prefix, List<Text>* headers, Text* rest)
{
    Seen seen(vse::HeapAllocator::Default());
    for (const Text& h : *headers)
    {
        seen.Insert(MakeText(h.View()), true);
    }
    usize start = 0;
    while (start < output.Length())
    {
        usize end = start;
        while (end < output.Length() && output[end] != '\n')
        {
            ++end;
        }
        const StringView with_end = output.Substring(start, (end < output.Length() ? end + 1 : end) - start);
        StringView line = output.Substring(start, end - start);
        start = end + 1;
        while (line.Length() > 0 && line[line.Length() - 1] == '\r')
        {
            line = line.Substring(0, line.Length() - 1);
        }
        if (prefix.Length() > 0 && line.StartsWith(prefix))
        {
            StringView path = line.Substring(prefix.Length());
            while (path.Length() > 0 && (path[0] == ' ' || path[0] == '\t'))
            {
                path = path.Substring(1);
            }
            if (path.Length() > 0)
            {
                AddOnce(headers, &seen, path);
                continue;
            }
        }
        rest->Append(with_end);
    }
}

}  // namespace vsebuild
