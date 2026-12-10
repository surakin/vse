#include "buildfile/build_file.h"

#include "algorithm.h"
#include "containers/array.h"
#include "cstr/format.h"
#include "settings/config_text.h"
#include "settings/key.h"
#include "lang/initializer_list.h"

namespace vsebuild
{
namespace
{

using vse::StringView;
using vse::usize;

struct KeyRule
{
    const char* name;
    bool scalar;
};

// The keys each section kind takes (the spec's table). Scalars take exactly one item.
constexpr KeyRule kTargetKeys[] = {
    {"kind", true},
    {"name", true},
    {"sources", false},
    {"exclude", false},
    {"linux_exclude", false},
    {"windows_exclude", false},
    {"macos_exclude", false},
    {"defines", false},
    {"public_defines", false},
    {"include_dirs", false},
    {"public_include_dirs", false},
    {"links", false},
    {"uses", false},
    {"system_libs", false},
    {"platforms", false},
    {"architectures", false},
    {"x64_defines", false},
    {"x64_options", false},
    {"arm64_defines", false},
    {"arm64_options", false},
    {"macos_x64_defines", false},
    {"macos_x64_options", false},
    {"macos_arm64_defines", false},
    {"macos_arm64_options", false},
    {"flavors", false},
    {"options", false},
    {"language", true},
    {"unity", true},
    {"unity_exclude", false},
    {"sanitize", true},
    {"test_label", true},
    {"test_suffix", false},
    {"private_links", false},
    {"plain_uses", false},
    {"asan_uses", false},
    {"tsan_uses", false},
    {"plain_defines", false},
    {"asan_defines", false},
    {"tsan_defines", false},
    {"plain_options", false},
    {"asan_options", false},
    {"tsan_options", false},
    {"link_options", false},
    {"nojit_defines", false},
    {"nojit_public_defines", false},
    {"generated_sources", false},
    {"linux_generated_sources", false},
    {"windows_generated_sources", false},
    {"macos_generated_sources", false},
    {"host", true},
    {"universal", true},
    {"dsym", true},
    {"macos_test_env", false},
    {"shared_only", true},
    {"zone", true},
    {"whole_archive", true},
    {"exports", true},
    {"more_sources", false},
    {"linux_sources", false},
    {"windows_sources", false},
    {"macos_sources", false},
    {"linux_defines", false},
    {"linux_public_defines", false},
    {"linux_include_dirs", false},
    {"linux_public_include_dirs", false},
    {"linux_system_libs", false},
    {"linux_options", false},
    {"linux_link_options", false},
    {"linux_links", false},
    {"linux_private_links", false},
    {"windows_defines", false},
    {"windows_public_defines", false},
    {"windows_include_dirs", false},
    {"windows_public_include_dirs", false},
    {"windows_system_libs", false},
    {"windows_options", false},
    {"windows_link_options", false},
    {"windows_links", false},
    {"windows_private_links", false},
    {"macos_defines", false},
    {"macos_public_defines", false},
    {"macos_include_dirs", false},
    {"macos_public_include_dirs", false},
    {"macos_system_libs", false},
    {"macos_options", false},
    {"macos_link_options", false},
    {"macos_links", false},
    {"macos_private_links", false},
    {"test_exclude_tags", false},
    {"display_tags", false},
    {"drop_links", false},
    {"shared_links", false},
    {"private_system_libs", false},
    {"test_env", false},
    {"test_labels", false},
    {"header_check", false},
    {"cases", false},
};
constexpr KeyRule kStepKeys[] = {
    {"program", true},    {"arguments", false},     {"inputs", false},        {"outputs", false}, {"defines", false},
    {"platforms", false}, {"architectures", false}, {"jit_arguments", false}, {"target", true},   {"group", true},
};
constexpr KeyRule kTestKeys[] = {
    {"program", true},    {"script", true},         {"arguments", false},     {"labels", false},
    {"items", false},     {"linux_items", false},   {"windows_items", false}, {"macos_items", false},
    {"platforms", false}, {"architectures", false},
};
constexpr KeyRule kFlavorKeys[] = {
    {"defines", false},
    {"options", false},
    {"test_exclude_tags", false},
    {"linux_test_exclude_tags", false},
    {"windows_test_exclude_tags", false},
    {"macos_test_exclude_tags", false},
};

template <usize N> const KeyRule* FindRule(const KeyRule (&rules)[N], StringView key)
{
    for (const KeyRule& rule : rules)
    {
        if (key == StringView(rule.name))
        {
            return &rule;
        }
    }
    return nullptr;
}

const KeyRule* RuleFor(StringView kind, StringView key)
{
    if (kind.Length() == 0 || kind == "variant")
    {
        return FindRule(kTargetKeys, key);
    }
    if (kind == "step")
    {
        return FindRule(kStepKeys, key);
    }
    if (kind == "test")
    {
        return FindRule(kTestKeys, key);
    }
    if (kind == "flavor")
    {
        return FindRule(kFlavorKeys, key);
    }
    return nullptr;
}

bool IsOneOf(StringView value, vse::InitializerList<const char*> choices)
{
    for (const char* choice : choices)
    {
        if (value == StringView(choice))
        {
            return true;
        }
    }
    return false;
}

bool IsNumber(StringView value)
{
    if (value.Length() == 0)
    {
        return false;
    }
    for (usize i = 0; i < value.Length(); ++i)
    {
        if (value[i] < '0' || value[i] > '9')
        {
            return false;
        }
    }
    return true;
}

// Splits a value into its blank-separated items. An item that starts with a double quote runs to the closing quote and
// may hold blanks; inside it `\"`, `\\`, `\n` and `\t` are a quote, a backslash, a new line and a tab. A quote inside
// an item (a define `NAME="text"`) is an ordinary character.
void SplitItems(StringView value, List<Text>* out)
{
    usize i = 0;
    while (i < value.Length())
    {
        while (i < value.Length() && (value[i] == ' ' || value[i] == '\t'))
        {
            ++i;
        }
        if (i < value.Length() && value[i] == '"')
        {
            Text item = MakeText("");
            ++i;
            while (i < value.Length() && value[i] != '"')
            {
                if (value[i] == '\\' && i + 1 < value.Length() &&
                    (value[i + 1] == '"' || value[i + 1] == '\\' || value[i + 1] == 'n' || value[i + 1] == 't'))
                {
                    item.Append(value[i + 1] == 'n' ? '\n' : value[i + 1] == 't' ? '\t' : value[i + 1]);
                    i += 2;
                }
                else
                {
                    item.Append(value[i]);
                    ++i;
                }
            }
            ++i;  // the closing quote (none: the item ran to the end)
            out->Push(vse::Move(item));
            continue;
        }
        const usize start = i;
        while (i < value.Length() && value[i] != ' ' && value[i] != '\t')
        {
            ++i;
        }
        if (i > start)
        {
            out->Push(MakeText(value.Substring(start, i - start)));
        }
    }
}

// `sources_3` is the third part of `sources`: returns the base key and the part number (1 for the key itself).
void SplitContinuation(StringView key, StringView* base, vse::u32* part)
{
    *base = key;
    *part = 1;
    usize i = key.Length();
    while (i > 0 && key[i - 1] >= '0' && key[i - 1] <= '9')
    {
        --i;
    }
    if (i == key.Length() || i < 2 || key[i - 1] != '_')
    {
        return;
    }
    vse::u32 n = 0;
    for (usize k = i; k < key.Length() && n < 100000; ++k)
    {
        n = n * 10 + static_cast<vse::u32>(key[k] - '0');
    }
    if (n < 2)
    {
        return;  // `x_1` and `x_0` are not continuations
    }
    *base = key.Substring(0, i - 1);
    *part = n;
}

void Problem(List<BuildFileProblem>* problems, StringView file, vse::u32 line, vse::u32 column, Text message,
             bool warning = false)
{
    problems->Push(BuildFileProblem{MakeText(file), line, column, vse::Move(message), warning});
}

Text Cat(vse::InitializerList<StringView> parts)
{
    Text out(vse::HeapAllocator::Default());
    for (StringView part : parts)
    {
        out.Append(part);
    }
    return out;
}

Text NumberOf(vse::u32 value)
{
    vse::Array<char, 16> buffer;
    vse::FormatTo(buffer.Data(), buffer.Size(), "%u", value);
    return MakeText(StringView(buffer.Data()));
}

// Checks a scalar's value; returns an empty text when it is good, else what is wrong.
Text CheckScalar(StringView key, StringView value)
{
    if (key == "kind" && !IsOneOf(value, {"library", "program", "test", "module", "compile_fail", "none"}))
    {
        return Cat({"kind is library, program, test, module, compile_fail or none, not '", value, "'"});
    }
    if (key == "language" && !IsOneOf(value, {"c", "c++", "objc", "objc++", "asm"}))
    {
        return Cat({"language is c, c++, objc, objc++ or asm, not '", value, "'"});
    }
    if ((key == "host" || key == "universal" || key == "dsym") && !IsOneOf(value, {"on", "off"}))
    {
        return Cat({"host is on or off, not '", value, "'"});
    }
    if ((key == "shared_only" || key == "whole_archive") && !IsOneOf(value, {"on", "off"}))
    {
        return Cat({key, " is on or off, not '", value, "'"});
    }
    if (key == "zone" && !IsOneOf(value, {"production", "test"}))
    {
        return Cat({"zone is production or test, not '", value, "'"});
    }
    if (key == "unity" && !IsOneOf(value, {"on", "off"}))
    {
        return Cat({"unity is on or off, not '", value, "'"});
    }
    if (key == "sanitize" && !IsOneOf(value, {"address", "thread"}))
    {
        return Cat({"sanitize is address or thread, not '", value, "'"});
    }
    if ((key == "phase" || key == "timeout") && !IsNumber(value))
    {
        return Cat({key, " takes a number, not '", value, "'"});
    }
    return Text(vse::HeapAllocator::Default());
}

// Checks a list's items where the key has a fixed vocabulary.
Text CheckItems(StringView key, const List<Text>& items)
{
    for (const Text& item : items)
    {
        if (key == "platforms" && !IsOneOf(item.View(), {"linux", "windows", "macos"}))
        {
            return Cat({"platforms are linux, windows or macos, not '", item.View(), "'"});
        }
        if (key == "architectures" && !IsOneOf(item.View(), {"x64", "arm64"}))
        {
            return Cat({"architectures are x64 or arm64, not '", item.View(), "'"});
        }
        if (key == "flavors" && !IsOneOf(item.View(), {"plain", "asan", "tsan"}))
        {
            return Cat({"flavors are plain, asan or tsan, not '", item.View(), "'"});
        }
        if (key == "cases" && !IsNumber(item.View()))
        {
            return Cat({"cases are numbers, not '", item.View(), "'"});
        }
    }
    return Text(vse::HeapAllocator::Default());
}

}  // namespace

const BuildSection::Value* BuildSection::Find(StringView key) const
{
    for (const Value& value : values)
    {
        if (value.key == key)
        {
            return &value;
        }
    }
    return nullptr;
}

namespace
{

void SectionLinks(const BuildSection& section, List<BuildLink>* out)
{
    for (const BuildSection::Value& value : section.values)
    {
        const vse::StringView key = value.key.View();
        const bool system = key.EndsWith("system_libs");
        if (key.StartsWith("drop_") || (!system && !key.EndsWith("links")))
        {
            continue;
        }
        for (const Text& item : value.items)
        {
            out->Push(BuildLink{value.line, MakeText(item.View()), system});
        }
    }
}

}  // namespace

void BuildLinks(const BuildFile& file, List<BuildLink>* out)
{
    SectionLinks(file.top, out);
    for (const BuildSection& section : file.sections)
    {
        SectionLinks(section, out);
    }
}

Text FormatProblem(const BuildFileProblem& problem)
{
    Text out = MakeText(problem.file.View());
    vse::Array<char, 32> numbers;
    vse::FormatTo(numbers.Data(), numbers.Size(), ":%u:%u: ", problem.line, problem.column);
    out.Append(numbers.Data());
    out.Append(problem.message.View());
    return out;
}

void ParseBuildFile(StringView path, StringView text, BuildFile* out, List<BuildFileProblem>* problems)
{
    const usize first_problem = problems->Size();
    out->path = MakeText(path);
    out->dir = MakeText(path);
    const StringView suffix("/build.conf");
    if (path.EndsWith(suffix))
    {
        out->dir = MakeText(path.Substring(0, path.Length() - suffix.Length()));
    }
    // The first non-blank line: a comment says what the file overrides and why.
    for (usize i = 0; i < text.Length(); ++i)
    {
        const char c = text[i];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
        {
            continue;
        }
        out->starts_with_comment = c == '#' || c == ';';
        break;
    }

    vse::settings::ConfigDocument doc;
    vse::settings::ConfigReport report;
    doc.Parse(text, &report);
    for (vse::u32 i = 0; i < report.error_count && i < vse::settings::kMaxConfigProblems; ++i)
    {
        const vse::settings::ConfigProblem& p = report.errors[i];
        Problem(problems, path, p.line, p.column, MakeText(StringView(p.message)));
    }
    for (vse::u32 i = 0; i < report.warning_count && i < vse::settings::kMaxConfigProblems; ++i)
    {
        const vse::settings::ConfigProblem& p = report.warnings[i];
        Problem(problems, path, p.line, p.column, MakeText(StringView(p.message)), true);
    }

    vse::Vector<vse::settings::Key> keys;
    doc.Keys(StringView(""), &keys);

    // Continuations are joined after all keys are read; remember each part with its number. Sections are named by index
    // (-1 the top level): the section list grows while the keys are read.
    struct Part
    {
        vse::i64 section;
        Text base;
        vse::u32 part;
        StringView value;
        vse::u32 line;
    };
    List<Part> parts;
    auto section_at = [out](vse::i64 index) -> BuildSection&
    { return index < 0 ? out->top : out->sections[static_cast<usize>(index)]; };
    for (const vse::settings::Key& key : keys)
    {
        const StringView full = key.View();
        const vse::u32 line = doc.LineOf(full);
        StringView value;
        doc.Find(full, &value);
        vse::i64 section = -1;
        StringView name = full;
        const vse::u32 segments = key.Segments();
        if (segments == 3)
        {
            const StringView section_path = key.Section();  // "kind.name"
            const usize dot = section_path.Find(".");
            const StringView kind = section_path.Substring(0, dot);
            const StringView section_name = section_path.Substring(dot + 1);
            if (!IsOneOf(kind, {"variant", "step", "test", "flavor"}))
            {
                Problem(problems, path, line, 1,
                        Cat({"unknown section kind '", kind, "' (variant, step, test or flavor)"}));
                continue;
            }
            if (kind == "flavor" && !IsOneOf(section_name, {"plain", "asan", "tsan"}))
            {
                Problem(problems, path, line, 1, Cat({"unknown flavor '", section_name, "' (plain, asan or tsan)"}));
                continue;
            }
            for (usize k = 0; k < out->sections.Size(); ++k)
            {
                if (out->sections[k].kind == kind && out->sections[k].name == section_name)
                {
                    section = static_cast<vse::i64>(k);
                }
            }
            if (section < 0)
            {
                section = static_cast<vse::i64>(out->sections.Size());
                out->sections.Push(BuildSection{MakeText(kind), MakeText(section_name), line, {}});
            }
            name = key.Name();
        }
        else if (segments != 1)
        {
            Problem(problems, path, line, 1,
                    Cat({"'", full, "' is neither a top-level key nor `<key>` in a `[kind.name]` section"}));
            continue;
        }
        StringView base;
        vse::u32 part = 1;
        SplitContinuation(name, &base, &part);
        const StringView kind = section_at(section).kind.View();
        const KeyRule* rule = RuleFor(kind, base);
        if (rule == nullptr)
        {
            Problem(problems, path, line, 1,
                    Cat({"unknown key '", base, "'",
                         kind.Length() > 0 ? StringView(" in a [") : StringView(" at the top level"), kind,
                         kind.Length() > 0 ? StringView("] section") : StringView("")}));
            continue;
        }
        if (rule->scalar && part != 1)
        {
            Problem(problems, path, line, 1, Cat({"'", base, "' takes one value, not a continued list"}));
            continue;
        }
        parts.Push(Part{section, MakeText(base), part, value, line});
    }

    // Join each key's parts in number order; a part without its first one is an error.
    for (const Part& first : parts)
    {
        if (first.part != 1)
        {
            bool has_first = false;
            for (const Part& other : parts)
            {
                has_first = has_first ||
                            (other.section == first.section && other.base == first.base.View() && other.part == 1);
            }
            if (!has_first)
            {
                Problem(
                    problems, path, first.line, 1,
                    Cat({"'", first.base.View(), "_N' continues a list, but there is no '", first.base.View(), "'"}));
            }
            continue;
        }
        BuildSection::Value value{MakeText(first.base.View()), List<Text>(), first.line};
        SplitItems(first.value, &value.items);
        vse::u32 last = 1;
        for (vse::u32 next = 2;; ++next)
        {
            const Part* found = nullptr;
            for (const Part& other : parts)
            {
                if (other.section == first.section && other.base == first.base.View() && other.part == next)
                {
                    found = &other;
                }
            }
            if (found == nullptr)
            {
                break;
            }
            SplitItems(found->value, &value.items);
            last = next;
        }
        // A part after a gap in the numbering would be dropped: an error, not a silent loss.
        for (const Part& other : parts)
        {
            if (other.section == first.section && other.base == first.base.View() && other.part > last + 1)
            {
                Problem(
                    problems, path, other.line, 1,
                    Cat({"'", first.base.View(), "_", NumberOf(other.part).View(), "' follows no '", first.base.View(),
                         "_", NumberOf(last + 1).View(), "' (the parts of a list are numbered without gaps)"}));
            }
        }
        const KeyRule* rule = RuleFor(section_at(first.section).kind.View(), first.base.View());
        Text wrong(vse::HeapAllocator::Default());
        if (rule->scalar)
        {
            if (value.items.Size() != 1)
            {
                wrong = Cat({"'", first.base.View(), "' takes one value"});
            }
            else
            {
                wrong = CheckScalar(first.base.View(), value.items[0].View());
            }
        }
        else
        {
            wrong = CheckItems(first.base.View(), value.items);
        }
        if (wrong.Length() > 0)
        {
            Problem(problems, path, first.line, 1, vse::Move(wrong));
            continue;
        }
        section_at(first.section).values.Push(vse::Move(value));
    }
    // This file's problems in line order (the list may hold other files' before them).
    vse::StableSort(vse::Span<BuildFileProblem>(problems->Data() + first_problem, problems->Size() - first_problem),
                    [](const BuildFileProblem& a, const BuildFileProblem& b) { return a.line < b.line; });
}

}  // namespace vsebuild
