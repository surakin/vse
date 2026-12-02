#include "test/phase_map.h"

namespace vsebuild
{

namespace
{

vse::StringView TrimBlanks(vse::StringView s)
{
    while (s.Length() > 0 && (s[0] == ' ' || s[0] == '\t' || s[0] == '\r'))
    {
        s = s.Substring(1);
    }
    while (s.Length() > 0 && (s[s.Length() - 1] == ' ' || s[s.Length() - 1] == '\t' || s[s.Length() - 1] == '\r'))
    {
        s = s.Substring(0, s.Length() - 1);
    }
    return s;
}

bool ParseNumber(vse::StringView s, vse::u32* out)
{
    if (s.Length() == 0 || s.Length() > 9)
    {
        return false;
    }
    vse::u32 value = 0;
    for (const char c : s)
    {
        if (c < '0' || c > '9')
        {
            return false;
        }
        value = value * 10 + static_cast<vse::u32>(c - '0');
    }
    *out = value;
    return true;
}

Text LineText(vse::usize line, vse::StringView what)
{
    Text out = MakeText("tests/phases.txt:");
    vse::usize digits = 1;
    for (vse::usize v = line; v >= 10; v /= 10)
    {
        ++digits;
    }
    char buffer[24];
    for (vse::usize i = 0, v = line; i < digits; ++i, v /= 10)
    {
        buffer[digits - 1 - i] = static_cast<char>('0' + v % 10);
    }
    out.Append(vse::StringView(buffer, digits));
    out.Append(": ");
    out.Append(what);
    return out;
}

}  // namespace

bool GlobMatches(vse::StringView pattern, vse::StringView text, bool stop_at_slash)
{
    vse::usize p = 0;
    vse::usize t = 0;
    bool has_star = false;
    vse::usize star = 0;  // the pattern position after the last `*`
    vse::usize star_text = 0;
    while (t < text.Length())
    {
        if (p < pattern.Length() && pattern[p] == '*')
        {
            star = ++p;
            has_star = true;
            star_text = t;
        }
        else if (p < pattern.Length() && pattern[p] == text[t])
        {
            ++p;
            ++t;
        }
        else if (has_star && !(stop_at_slash && text[star_text] == '/'))
        {
            p = star;
            t = ++star_text;
        }
        else
        {
            return false;
        }
    }
    while (p < pattern.Length() && pattern[p] == '*')
    {
        ++p;
    }
    return p == pattern.Length();
}

bool PhaseMap::Parse(vse::StringView text, Text* error)
{
    entries_ = List<Entry>();
    vse::usize start = 0;
    vse::usize number = 0;
    while (start < text.Length())
    {
        vse::usize end = start;
        while (end < text.Length() && text[end] != '\n')
        {
            ++end;
        }
        ++number;
        vse::StringView line = text.Substring(start, end - start);
        start = end + 1;
        const vse::usize hash = line.IndexOf('#');
        line = TrimBlanks(line.Substring(0, hash));
        if (line.Length() == 0 || line.StartsWith("flavors ") || line.StartsWith("flavors\t"))
        {
            continue;
        }
        vse::usize split = 0;
        while (split < line.Length() && line[split] != ' ' && line[split] != '\t')
        {
            ++split;
        }
        const vse::StringView pattern = line.Substring(0, split);
        const vse::StringView number_text = TrimBlanks(line.Substring(split));
        vse::u32 phase = 0;
        if (split == line.Length() || !ParseNumber(number_text, &phase))
        {
            *error = LineText(number, "cannot read the line (want '<pattern>  <phase>')");
            return false;
        }
        Entry entry;
        vse::StringView body = pattern;
        if (pattern.StartsWith("test:"))
        {
            entry.test = true;
            body = pattern.Substring(5);
        }
        else if (pattern.StartsWith("testopt:"))
        {
            entry.test = true;
            body = pattern.Substring(8);
        }
        entry.pattern = MakeText(body);
        entry.phase = phase;
        entries_.Push(vse::Move(entry));
    }
    return true;
}

PhaseLookup PhaseMap::Lookup(bool test, vse::StringView subject, vse::u32* phase) const
{
    bool found = false;
    vse::u32 result = 0;
    for (const Entry& e : entries_)
    {
        if (e.test != test)
        {
            continue;
        }
        bool matches = false;
        if (!test && e.pattern.Length() > 0 && e.pattern.View()[e.pattern.Length() - 1] == '/')
        {
            // A directory: the subject's directory prefixes (each ending at a slash) are matched against it.
            for (vse::usize i = 0; i < subject.Length() && !matches; ++i)
            {
                matches = subject[i] == '/' && GlobMatches(e.pattern.View(), subject.Substring(0, i + 1), true);
            }
        }
        else
        {
            matches = GlobMatches(e.pattern.View(), subject, !test);
        }
        if (!matches)
        {
            continue;
        }
        if (found && result != e.phase)
        {
            return PhaseLookup::Conflict;
        }
        found = true;
        result = e.phase;
    }
    if (!found)
    {
        return PhaseLookup::Missing;
    }
    *phase = result;
    return PhaseLookup::Found;
}

PhaseLookup PhaseMap::LookupFile(vse::StringView path, vse::u32* phase) const
{
    return Lookup(false, path, phase);
}

PhaseLookup PhaseMap::LookupTest(vse::StringView name, vse::u32* phase) const
{
    return Lookup(true, name, phase);
}

}  // namespace vsebuild
