#include "fake_host.h"

#include "io/file.h"
#include "io/path.h"

#include <catch2/catch_test_macros.hpp>
#include "build_paths.h"

namespace vsebuild::test
{
namespace
{

using vse::StringView;
using vse::usize;

StringView Trim(StringView text)
{
    usize start = 0;
    usize end = text.Length();
    while (start < end && (text[start] == ' ' || text[start] == '\t' || text[start] == '\r'))
    {
        ++start;
    }
    while (end > start && (text[end - 1] == ' ' || text[end - 1] == '\t' || text[end - 1] == '\r'))
    {
        --end;
    }
    return text.Substring(start, end - start);
}

// `\n` in a fixture value is a line break.
Text Unescape(StringView text)
{
    Text out = MakeText("");
    for (usize i = 0; i < text.Length(); ++i)
    {
        if (text[i] == '\\' && i + 1 < text.Length() && text[i + 1] == 'n')
        {
            out.Append('\n');
            ++i;
        }
        else
        {
            out.Append(text[i]);
        }
    }
    return out;
}

// Splits at ` | `.
void SplitFields(StringView text, List<Text>* out)
{
    out->Clear();
    usize start = 0;
    for (;;)
    {
        const usize at = text.Substring(start).Find(" | ");
        if (at == text.Length() - start)
        {
            out->Push(MakeText(Trim(text.Substring(start))));
            return;
        }
        out->Push(MakeText(Trim(text.Substring(start, at))));
        start += at + 3;
    }
}

StringView Parent(StringView path)
{
    const usize slash = path.LastIndexOf('/');
    return slash == path.Length() ? StringView() : path.Substring(0, slash);
}

}  // namespace

bool FakeHost::Load(StringView text, Text* error)
{
    usize start = 0;
    vse::u32 line_number = 0;
    while (start < text.Length())
    {
        usize end = start;
        while (end < text.Length() && text[end] != '\n')
        {
            ++end;
        }
        const StringView line = Trim(text.Substring(start, end - start));
        start = end + 1;
        ++line_number;
        if (line.Length() == 0 || line[0] == '#')
        {
            continue;
        }
        const usize space = line.IndexOf(' ');
        const StringView word = space == line.Length() ? line : line.Substring(0, space);
        const StringView rest = space == line.Length() ? StringView() : Trim(line.Substring(space + 1));
        if (word == StringView("host"))
        {
            if (!ParsePlatform(rest, &platform_))
            {
                *error = MakeText("host is linux, windows or macos");
                return false;
            }
        }
        else if (word == StringView("arm64"))
        {
            arm64_ = true;
        }
        else if (word == StringView("env"))
        {
            const usize eq = rest.IndexOf('=');
            Entry e;
            e.key = MakeText(rest.Substring(0, eq));
            e.value = MakeText(eq == rest.Length() ? StringView() : rest.Substring(eq + 1));
            environment_.Push(vse::Move(e));
        }
        else if (word == StringView("file"))
        {
            const usize eq = rest.Find(" = ");
            Entry e;
            e.key = MakeText(eq == rest.Length() ? rest : rest.Substring(0, eq));
            e.value = eq == rest.Length() ? MakeText("") : Unescape(rest.Substring(eq + 3));
            AddDirectories(Parent(e.key));
            files_.Push(vse::Move(e));
        }
        else if (word == StringView("nofile"))
        {
            for (usize i = files_.Size(); i > 0; --i)
            {
                if (files_[i - 1].key == rest)
                {
                    files_.Remove(i - 1);
                }
            }
        }
        else if (word == StringView("dir"))
        {
            AddDirectories(rest);
        }
        else if (word == StringView("registry"))
        {
            const usize eq = rest.Find(" = ");
            if (eq == rest.Length())
            {
                *error = MakeText("registry KEY | VALUE = DATA");
                return false;
            }
            Entry e;
            e.key = MakeText(Trim(rest.Substring(0, eq)));
            e.value = MakeText(Trim(rest.Substring(eq + 3)));
            registry_.Push(vse::Move(e));
        }
        else if (word == StringView("run"))
        {
            const usize arrow = rest.Find(" => ");
            if (arrow == rest.Length())
            {
                *error = MakeText("run PROGRAM [| ARG]... => EXIT [| OUTPUT]");
                return false;
            }
            List<Text> call;
            SplitFields(rest.Substring(0, arrow), &call);
            List<Text> answer;
            SplitFields(rest.Substring(arrow + 4), &answer);
            Rule rule;
            rule.program = vse::Move(call[0]);
            for (usize i = 1; i < call.Size(); ++i)
            {
                rule.arguments.Push(vse::Move(call[i]));
            }
            rule.exit_code = 0;
            for (usize i = 0; i < answer[0].Length(); ++i)
            {
                const char c = answer[0].View()[i];
                if (c >= '0' && c <= '9')
                {
                    rule.exit_code = rule.exit_code * 10 + (c - '0');
                }
            }
            rule.output = answer.Size() > 1 ? Unescape(answer[1]) : MakeText("");
            rules_.Push(vse::Move(rule));
        }
        else
        {
            vse::StringBuilder<vse::HeapAllocator> b(vse::HeapAllocator::Default());
            b.Append("line ").AppendUInt(line_number).Append(": unknown fact '").Append(word).Append("'");
            *error = MakeText(b.View());
            return false;
        }
    }
    return true;
}

void FakeHost::AddDirectories(StringView path)
{
    while (path.Length() > 0)
    {
        bool known = false;
        for (const Text& d : directories_)
        {
            known = known || d == path;
        }
        if (!known)
        {
            directories_.Push(MakeText(path));
        }
        path = Parent(path);
    }
}

const FakeHost::Entry* FakeHost::Find(const List<Entry>& list, StringView key) const
{
    const Entry* found = nullptr;
    for (const Entry& e : list)
    {
        if (e.key == key)
        {
            found = &e;  // the last line for a key wins
        }
    }
    return found;
}

bool FakeHost::RemoveTree(StringView path)
{
    auto inside = [&](StringView p)
    { return p == path || (p.StartsWith(path) && p.Length() > path.Length() && p[path.Length()] == '/'); };
    for (usize i = files_.Size(); i > 0; --i)
    {
        if (inside(files_[i - 1].key))
        {
            files_.Remove(i - 1);
        }
    }
    for (usize i = directories_.Size(); i > 0; --i)
    {
        if (inside(directories_[i - 1]))
        {
            directories_.Remove(i - 1);
        }
    }
    return true;
}

bool FakeHost::GetEnvironment(StringView name, Text* out) const
{
    const Entry* e = Find(environment_, name);
    if (e == nullptr || e->value.Length() == 0)
    {
        return false;
    }
    *out = MakeText(e->value);
    return true;
}

bool FakeHost::FileExists(StringView path) const
{
    return Find(files_, path) != nullptr;
}

bool FakeHost::DirectoryExists(StringView path) const
{
    for (const Text& d : directories_)
    {
        if (d == path)
        {
            return true;
        }
    }
    return false;
}

bool FakeHost::ListDirectory(StringView path, List<Text>* names) const
{
    if (!DirectoryExists(path))
    {
        return false;
    }
    names->Clear();
    auto add = [&](StringView child)
    {
        if (Parent(child) != path)
        {
            return;
        }
        const StringView name = child.Substring(path.Length() + 1);
        for (const Text& n : *names)
        {
            if (n == name)
            {
                return;
            }
        }
        names->Push(MakeText(name));
    };
    for (const Entry& f : files_)
    {
        add(f.key);
    }
    for (const Text& d : directories_)
    {
        add(d);
    }
    // Sorted bytewise, as SystemHost lists them.
    for (usize i = 1; i < names->Size(); ++i)
    {
        for (usize j = i; j > 0 && (*names)[j].View().Compare((*names)[j - 1].View()) < 0; --j)
        {
            vse::Swap((*names)[j], (*names)[j - 1]);
        }
    }
    return true;
}

bool FakeHost::ReadTextFile(StringView path, Text* out) const
{
    const Entry* e = Find(files_, path);
    if (e == nullptr)
    {
        return false;
    }
    *out = MakeText(e->value);
    return true;
}

bool FakeHost::WriteTextFile(StringView path, StringView text)
{
    ++writes_;
    Entry e;
    e.key = MakeText(path);
    e.value = MakeText(text);
    AddDirectories(Parent(path));
    files_.Push(vse::Move(e));
    return true;
}

bool FakeHost::Run(StringView program, vse::Span<const StringView> arguments, vse::u32 timeout_ms, RunResult* out)
{
    last_timeout_ms_ = timeout_ms;
    Text call = MakeText(program);
    for (const StringView& a : arguments)
    {
        call.Append(' ');
        call.Append(a);
    }
    calls_.Push(vse::Move(call));
    for (usize r = rules_.Size(); r > 0; --r)
    {
        const Rule& rule = rules_[r - 1];
        if (!(rule.program == program))
        {
            continue;
        }
        bool all = true;
        for (const Text& wanted : rule.arguments)
        {
            bool present = false;
            for (const StringView& a : arguments)
            {
                present = present || wanted == a;
            }
            all = all && present;
        }
        if (all)
        {
            out->started = true;
            out->exit_code = rule.exit_code;
            out->output = MakeText(rule.output);
            return true;
        }
    }
    out->started = false;
    out->exit_code = -1;
    out->output.Clear();
    return false;
}

bool FakeHost::ReadRegistry(StringView key, StringView value, Text* out) const
{
    Text name = MakeText(key);
    name.Append(" | ");
    name.Append(value);
    // `KEY | ` with an empty value is written `KEY |` once trimmed.
    const Entry* e = Find(registry_, name);
    if (e == nullptr && value.Length() == 0)
    {
        Text bare = MakeText(key);
        bare.Append(" |");
        e = Find(registry_, bare);
    }
    if (platform_ != Platform::Windows || e == nullptr)
    {
        return false;
    }
    *out = MakeText(e->value);
    return true;
}

void LoadFixture(const char* name, FakeHost* host, StringView extra_lines)
{
    Text path = Concat({vse::build_paths::VSEBUILD_TOOLCHAIN_FIXTURE_DIR, "/"});
    path.Append(name);
    List<vse::u8> bytes;
    REQUIRE(vse::io::ReadFile(vse::io::Path(path.View()), &bytes).Ok());
    Text text = MakeText(StringView(reinterpret_cast<const char*>(bytes.Data()), bytes.Size()));
    text.Append("\n");
    text.Append(extra_lines);
    Text error = MakeText("");
    const bool loaded = host->Load(text, &error);
    INFO(error.CStr());
    REQUIRE(loaded);
}

}  // namespace vsebuild::test
