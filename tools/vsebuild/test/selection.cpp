#include "test/selection.h"

#include "test/catalog.h"
#include "test/phase_map.h"

namespace vsebuild
{

namespace
{

bool IsSelectionBlank(char c)
{
    return c == ' ' || c == '\t' || c == '\r';
}

// The lines of a text, without their line breaks and without what follows a `#`.
void SelectionLines(vse::StringView text, List<Text>* out)
{
    vse::usize start = 0;
    while (start <= text.Length())
    {
        vse::usize end = start;
        while (end < text.Length() && text[end] != '\n')
        {
            ++end;
        }
        vse::StringView line = text.Substring(start, end - start);
        const vse::usize hash = line.IndexOf('#');
        if (hash != line.Length())
        {
            line = line.Substring(0, hash);
        }
        out->Push(MakeText(line));
        start = end + 1;
    }
}

// The blank-separated words of a line.
void SelectionWords(vse::StringView line, List<Text>* out)
{
    vse::usize i = 0;
    while (i < line.Length())
    {
        while (i < line.Length() && IsSelectionBlank(line[i]))
        {
            ++i;
        }
        const vse::usize start = i;
        while (i < line.Length() && !IsSelectionBlank(line[i]))
        {
            ++i;
        }
        if (i > start)
        {
            out->Push(MakeText(line.Substring(start, i - start)));
        }
    }
}

bool ParseWholeNumber(vse::StringView text, vse::u32* out)
{
    if (text.Length() == 0 || text.Length() > 9)
    {
        return false;
    }
    vse::u32 value = 0;
    for (vse::usize i = 0; i < text.Length(); ++i)
    {
        if (text[i] < '0' || text[i] > '9')
        {
            return false;
        }
        value = value * 10 + static_cast<vse::u32>(text[i] - '0');
    }
    *out = value;
    return true;
}

void AddPhase(List<vse::u32>* phases, vse::u32 phase)
{
    for (const vse::u32 p : *phases)
    {
        if (p == phase)
        {
            return;
        }
    }
    vse::usize at = phases->Size();
    phases->Push(phase);
    while (at > 0 && (*phases)[at - 1] > phase)
    {
        (*phases)[at] = (*phases)[at - 1];
        --at;
    }
    (*phases)[at] = phase;
}

bool Glob(vse::StringView pattern, vse::StringView path)
{
    return GlobMatches(pattern, path, false);
}

}  // namespace

bool TestModuleMap::Parse(vse::StringView text, Text* error)
{
    entries_.Clear();
    List<Text> lines;
    SelectionLines(text, &lines);
    for (vse::usize n = 0; n < lines.Size(); ++n)
    {
        List<Text> words;
        SelectionWords(lines[n].View(), &words);
        if (words.Size() == 0)
        {
            continue;
        }
        if (words.Size() < 2)
        {
            *error = Concat({"tests/module_map.txt: '", words[0].View(), "' has no phases"});
            return false;
        }
        Entry entry;
        entry.path = MakeText(words[0].View());
        if (words[1].View() == "-")
        {
            entry.nothing = true;
        }
        else
        {
            vse::usize start = 0;
            const vse::StringView list = words[1].View();
            while (start <= list.Length())
            {
                vse::usize end = start;
                while (end < list.Length() && list[end] != ',')
                {
                    ++end;
                }
                vse::u32 phase = 0;
                if (!ParseWholeNumber(list.Substring(start, end - start), &phase))
                {
                    *error = Concat({"tests/module_map.txt: '", words[1].View(), "' of '", words[0].View(),
                                     "' is not a list of phases"});
                    return false;
                }
                entry.phases.Push(phase);
                start = end + 1;
            }
        }
        entries_.Push(vse::Move(entry));
    }
    return true;
}

TestModuleMap::Result TestModuleMap::Lookup(vse::StringView path, List<vse::u32>* phases) const
{
    const Entry* best = nullptr;
    for (const Entry& e : entries_)
    {
        const vse::StringView p = e.path.View();
        const bool covers = path == p || (path.Length() > p.Length() && path.StartsWith(p) && path[p.Length()] == '/');
        if (covers && (best == nullptr || p.Length() > best->path.Length()))
        {
            best = &e;
        }
    }
    if (best == nullptr)
    {
        return Result::Unmapped;
    }
    if (best->nothing)
    {
        return Result::Nothing;
    }
    for (const vse::u32 p : best->phases)
    {
        phases->Push(p);
    }
    return Result::Phases;
}

Widening WideningOf(vse::StringView path)
{
    if (path.StartsWith("third_party/"))
    {
        return Widening::Always;  // a vendored library, its fixtures included
    }
    if (path.Find("/fixtures/") != path.Length())
    {
        return Widening::Never;  // planted files of a test
    }
    // A test, tool or program directory's own build file only defines that directory's targets and tests.
    if (Glob("tests/*/build.conf", path) || Glob("tools/*/build.conf", path) || Glob("game/*/build.conf", path) ||
        Glob("demos/*/build.conf", path) || Glob("benches/*/build.conf", path) || path == "game/build.conf" ||
        path == "demos/build.conf" || path == "benches/build.conf")
    {
        return Widening::Never;
    }
    vse::usize name_start = 0;
    for (vse::usize i = 0; i < path.Length(); ++i)
    {
        name_start = path[i] == '/' ? i + 1 : name_start;
    }
    const vse::StringView name = path.Substring(name_start);
    if (path == "tests/phases.txt" || path == "tests/module_map.txt" || name == "build.conf")
    {
        return Widening::UnlessOnlyAdditions;
    }
    if (path.StartsWith("third_party/") || Glob("engine/foundation/*.h", path))
    {
        return Widening::Always;
    }
    // What the tool does with every build file: the rules, the executor, the scan, the include graph that makes the
    // links, the dependency readers that decide a rebuild, the toolchains, the configurations and the bootstrap.
    for (const char* dir :
         {"tools/vsebuild/rules/", "tools/vsebuild/exec/", "tools/vsebuild/scan/", "tools/vsebuild/toolchain/",
          "tools/vsebuild/buildfile/", "tools/vsebuild/probe/", "tools/vsebuild/graph/", "tools/vsebuild/deps/"})
    {
        if (path.StartsWith(dir))
        {
            return Widening::Always;
        }
    }
    if (path == "tools/vsebuild/configurations.cpp")
    {
        return Widening::Always;
    }
    if (path == "bootstrap.sh" || path == "bootstrap.ps1" || path == "tools/vsebuild/bootstrap.cpp")
    {
        return Widening::UnlessOnlyAdditions;  // a new source or include is an addition
    }
    return Widening::Never;
}

bool ParsePhaseNumber(vse::StringView text, vse::u32* phase, Text* error)
{
    List<Text> lines;
    SelectionLines(text, &lines);
    Text joined = MakeText("");
    for (const Text& l : lines)
    {
        List<Text> words;
        SelectionWords(l.View(), &words);
        for (const Text& w : words)
        {
            joined.Append(w.View());
        }
    }
    if (!ParseWholeNumber(joined.View(), phase))
    {
        *error = Concat({"'", joined.View(), "' in CURRENT_PHASE is not a phase number (a whole number like 4)"});
        return false;
    }
    return true;
}

bool ParsePhaseList(vse::StringView text, List<vse::u32>* out, Text* error)
{
    List<Text> lines;
    SelectionLines(text, &lines);
    for (const Text& l : lines)
    {
        List<Text> words;
        SelectionWords(l.View(), &words);
        if (words.Size() == 0)
        {
            continue;
        }
        vse::u32 phase = 0;
        if (words.Size() != 1 || !ParseWholeNumber(words[0].View(), &phase))
        {
            *error = Concat({"'", l.View(), "' in SIDE_PHASES is not a phase number"});
            return false;
        }
        out->Push(phase);
    }
    return true;
}

void KnownPhases(vse::StringView phases_text, List<vse::u32>* out)
{
    List<Text> lines;
    SelectionLines(phases_text, &lines);
    for (const Text& l : lines)
    {
        List<Text> words;
        SelectionWords(l.View(), &words);
        vse::u32 phase = 0;
        if (words.Size() >= 2 && words[0].View() != "flavors" && ParseWholeNumber(words[1].View(), &phase))
        {
            AddPhase(out, phase);
        }
    }
}

bool SelectPhases(const SelectionInput& input, SelectionOutput* out, Text* error)
{
    switch (input.mode)
    {
    case SelectMode::All:
        out->full = true;
        out->reasons.Push(MakeText("--all"));
        break;
    case SelectMode::Phase:
    {
        bool known = false;
        if (input.known != nullptr)
        {
            for (const vse::u32 p : *input.known)
            {
                known = known || p == input.phase_arg;
            }
        }
        if (!known)
        {
            Text list = MakeText("");
            if (input.known != nullptr)
            {
                for (const vse::u32 p : *input.known)
                {
                    list.Append(list.Length() > 0 ? " " : "");
                    list.Append(DecimalText(p).View());
                }
            }
            *error = Concat(
                {"'", DecimalText(input.phase_arg).View(), "' is not a known phase (known: ", list.View(), ")"});
            return false;
        }
        AddPhase(&out->phases, input.phase_arg);
        break;
    }
    case SelectMode::Current: AddPhase(&out->phases, input.current_phase); break;
    case SelectMode::Affected:
        AddPhase(&out->phases, input.current_phase);
        for (const Text& f : input.changed)
        {
            const vse::StringView path = f.View();
            const Widening widening = WideningOf(path);
            if (widening == Widening::Always ||
                (widening == Widening::UnlessOnlyAdditions &&
                 !(input.only_additions != nullptr && input.only_additions(input.user, path))))
            {
                out->full = true;
                out->reasons.Push(MakeText(path));
                continue;
            }
            List<vse::u32> phases;
            switch (input.modules->Lookup(path, &phases))
            {
            case TestModuleMap::Result::Unmapped: out->unmapped.Push(MakeText(path)); break;
            case TestModuleMap::Result::Nothing: break;
            case TestModuleMap::Result::Phases:
                for (const vse::u32 p : phases)
                {
                    AddPhase(&out->phases, p);
                }
                break;
            }
            if (path.StartsWith("engine/foundation/") || path.StartsWith("tests/foundation/"))
            {
                out->platform_touched = true;
            }
        }
        break;
    }
    if (out->full)
    {
        out->phases.Clear();
    }
    return true;
}

KindChoice ChooseKinds(SelectMode mode, const SelectionOutput& selection, Choice display, Choice crashes, Choice soak)
{
    KindChoice kinds;
    if (display == Choice::No)
    {
        kinds.display = false;
    }
    else if (display == Choice::Auto && !selection.full &&
             (mode == SelectMode::Current || mode == SelectMode::Affected))
    {
        bool phase_one = false;
        for (const vse::u32 p : selection.phases)
        {
            phase_one = phase_one || p == 1;
        }
        kinds.display = phase_one || selection.platform_touched;
    }
    kinds.crashes = !(crashes == Choice::Auto && mode != SelectMode::All);
    kinds.soak = !(soak == Choice::Auto && mode != SelectMode::All);
    return kinds;
}

Text ExcludedKindsPattern(const KindChoice& kinds)
{
    Text out = MakeText("");
    auto add = [&out](const char* name)
    {
        out.Append(out.Length() > 0 ? "|" : "");
        out.Append(name);
    };
    if (!kinds.display)
    {
        add("display");
    }
    if (!kinds.crashes)
    {
        add("crash");
    }
    if (!kinds.soak)
    {
        add("soak");
    }
    if (out.Length() == 0)
    {
        return out;
    }
    return Concat({"^(", out.View(), ")$"});
}

Text SummaryText(const SelectionOutput& selection, const List<vse::u32>& side_added, vse::StringView flavors,
                 const KindChoice& kinds)
{
    Text out = MakeText("phases:");
    if (selection.full)
    {
        out.Append(" all");
    }
    for (const vse::u32 p : selection.phases)
    {
        out.Append(' ');
        out.Append(DecimalText(p).View());
        for (const vse::u32 s : side_added)
        {
            if (s == p)
            {
                out.Append(" (side)");
            }
        }
    }
    out.Append("; flavors: ");
    out.Append(flavors);
    out.Append("; display: ");
    out.Append(kinds.display ? "included" : "excluded");
    out.Append("; crash tests: ");
    out.Append(kinds.crashes ? "included" : "excluded");
    out.Append("; soak: ");
    out.Append(kinds.soak ? "included" : "excluded");
    return out;
}

}  // namespace vsebuild
