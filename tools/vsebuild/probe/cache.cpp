#include "probe/cache.h"

#include "cli.h"

#include "containers/array.h"
#include "lang/initializer_list.h"
#include "string/string.h"

namespace vsebuild
{
namespace
{

using vse::StringView;
using vse::usize;

const StringView kHeader = "vsebuild-configure-cache";
const StringView kFormat = "1";

// Fields are separated by tabs; a field's own tab, line break, carriage return and backslash are escaped.
void AppendField(Text* line, StringView field)
{
    line->Append('\t');
    for (usize i = 0; i < field.Length(); ++i)
    {
        const char c = field[i];
        if (c == '\\')
        {
            line->Append("\\\\");
        }
        else if (c == '\t')
        {
            line->Append("\\t");
        }
        else if (c == '\n')
        {
            line->Append("\\n");
        }
        else if (c == '\r')
        {
            line->Append("\\r");
        }
        else
        {
            line->Append(c);
        }
    }
}

void SplitFields(StringView line, List<Text>* out)
{
    out->Clear();
    Text field = MakeText("");
    for (usize i = 0; i <= line.Length(); ++i)
    {
        if (i == line.Length() || line[i] == '\t')
        {
            out->Push(vse::Move(field));
            field = MakeText("");
            continue;
        }
        if (line[i] == '\\' && i + 1 < line.Length())
        {
            const char n = line[++i];
            field.Append(n == 't' ? '\t' : (n == 'n' ? '\n' : (n == 'r' ? '\r' : n)));
            continue;
        }
        field.Append(line[i]);
    }
}

void AddLine(Text* line, vse::InitializerList<StringView> fields)
{
    bool first = true;
    for (const StringView f : fields)
    {
        if (first)
        {
            line->Append(f);  // the record's kind: never escaped
            first = false;
        }
        else
        {
            AppendField(line, f);
        }
    }
    line->Append('\n');
}

StringView Bool(bool value)
{
    return value ? StringView("1") : StringView("0");
}

// FNV-1a over a file's content: a read file is compared by what it says.
Text Hash(StringView text)
{
    vse::u64 h = 14695981039346656037ull;
    for (usize i = 0; i < text.Length(); ++i)
    {
        h ^= static_cast<vse::u8>(text[i]);
        h *= 1099511628211ull;
    }
    vse::StringBuilder<vse::HeapAllocator> b(vse::HeapAllocator::Default());
    b.AppendHex(h, 16);
    return MakeText(b.View());
}

Text JoinNames(const List<Text>& names)
{
    Text joined = MakeText("");
    for (usize i = 0; i < names.Size(); ++i)
    {
        joined.Append(i > 0 ? "/" : "");
        joined.Append(names[i]);
    }
    return joined;
}

struct TextField
{
    const char* name;
    Text Toolchain::* field;
};

constexpr vse::Array<TextField, 13> kToolchainTexts = {{
    {"cxx", &Toolchain::cxx},
    {"cc", &Toolchain::cc},
    {"archiver", &Toolchain::archiver},
    {"linker", &Toolchain::linker},
    {"resource_compiler", &Toolchain::resource_compiler},
    {"manifest_tool", &Toolchain::manifest_tool},
    {"dsymutil", &Toolchain::dsymutil},
    {"sysroot", &Toolchain::sysroot},
    {"msvc_dir", &Toolchain::msvc_dir},
    {"windows_sdk_dir", &Toolchain::windows_sdk_dir},
    {"windows_sdk_version", &Toolchain::windows_sdk_version},
    {"llvm_dir", &Toolchain::llvm_dir},
    {"vulkan_sdk", &Toolchain::vulkan_sdk},
}};

struct ListField
{
    const char* name;
    List<Text> Toolchain::* field;
};

constexpr vse::Array<ListField, 6> kToolchainLists = {{
    {"compile_flags", &Toolchain::compile_flags},
    {"link_flags", &Toolchain::link_flags},
    {"resource_flags", &Toolchain::resource_flags},
    {"link_libraries", &Toolchain::link_libraries},
    {"runtime_dirs", &Toolchain::runtime_dirs},
    {"notes", &Toolchain::notes},
}};

bool ParseFamily(StringView name, CompilerFamily* out)
{
    for (const CompilerFamily f : {CompilerFamily::Clang, CompilerFamily::Gcc, CompilerFamily::AppleClang,
                                   CompilerFamily::Msvc, CompilerFamily::ClangCl})
    {
        if (name == StringView(CompilerFamilyName(f)))
        {
            *out = f;
            return true;
        }
    }
    return false;
}

bool ParseFlavor(StringView name, Flavor* out)
{
    for (const Flavor f : {Flavor::Plain, Flavor::Asan, Flavor::Tsan})
    {
        if (name == StringView(FlavorName(f)))
        {
            *out = f;
            return true;
        }
    }
    return false;
}

// Asks one recorded question again; true when the answer is the same.
bool SameAnswer(const List<Text>& q, DiscoveryHost* host)
{
    const StringView kind = q[1];
    Text answer = MakeText("");
    if (kind == StringView("env") && q.Size() == 5)
    {
        const bool found = host->GetEnvironment(q[2], &answer);
        return Bool(found) == q[3].View() && (!found || answer == q[4].View());
    }
    if (kind == StringView("envset") && q.Size() == 4)
    {
        return Bool(host->HasEnvironment(q[2])) == q[3].View();
    }
    if (kind == StringView("file") && q.Size() == 4)
    {
        return Bool(host->FileExists(q[2])) == q[3].View();
    }
    if (kind == StringView("dir") && q.Size() == 4)
    {
        return Bool(host->DirectoryExists(q[2])) == q[3].View();
    }
    if (kind == StringView("list") && q.Size() == 5)
    {
        List<Text> names;
        const bool found = host->ListDirectory(q[2], &names);
        return Bool(found) == q[3].View() && (!found || JoinNames(names) == q[4].View());
    }
    if (kind == StringView("read") && q.Size() == 5)
    {
        const bool found = host->ReadTextFile(q[2], &answer);
        return Bool(found) == q[3].View() && (!found || Hash(answer) == q[4].View());
    }
    if (kind == StringView("stamp") && q.Size() == 5)
    {
        const bool found = host->FileStamp(q[2], &answer);
        return Bool(found) == q[3].View() && (!found || answer == q[4].View());
    }
    if (kind == StringView("reg") && q.Size() == 6)
    {
        const bool found = host->ReadRegistry(q[2], q[3], &answer);
        return Bool(found) == q[4].View() && (!found || answer == q[5].View());
    }
    if (kind == StringView("arm64") && q.Size() == 4)
    {
        return Bool(host->HostRunsArm64()) == q[3].View();
    }
    return false;  // a question this version does not know: ask everything again
}

}  // namespace

void RecordingHost::Record(StringView kind, StringView a, bool answer, StringView b, StringView c) const
{
    Text line = MakeText("q");
    AppendField(&line, kind);
    AppendField(&line, a);
    if (kind == StringView("reg"))
    {
        AppendField(&line, b);  // the value name comes before the answer
        AppendField(&line, Bool(answer));
        AppendField(&line, c);
    }
    else
    {
        AppendField(&line, Bool(answer));
        if (b.Length() > 0 || kind == StringView("env") || kind == StringView("list") || kind == StringView("read") ||
            kind == StringView("stamp"))
        {
            AppendField(&line, b);
        }
    }
    line.Append('\n');
    questions_.Push(vse::Move(line));
}

bool RecordingHost::HostRunsArm64()
{
    const bool answer = inner_->HostRunsArm64();
    Record("arm64", "host", answer);
    return answer;
}

bool RecordingHost::GetEnvironment(StringView name, Text* out) const
{
    const bool found = inner_->GetEnvironment(name, out);
    Record("env", name, found, found ? out->View() : StringView());
    return found;
}

bool RecordingHost::HasEnvironment(StringView name) const
{
    const bool set = inner_->HasEnvironment(name);
    Record("envset", name, set);
    return set;
}

bool RecordingHost::RemoveTree(StringView path)
{
    return inner_->RemoveTree(path);  // what configure changes is its result, not a question
}

bool RecordingHost::FileExists(StringView path) const
{
    const bool found = inner_->FileExists(path);
    Record("file", path, found);
    return found;
}

bool RecordingHost::DirectoryExists(StringView path) const
{
    const bool found = inner_->DirectoryExists(path);
    Record("dir", path, found);
    return found;
}

bool RecordingHost::ListDirectory(StringView path, List<Text>* names) const
{
    const bool found = inner_->ListDirectory(path, names);
    const Text joined = found ? JoinNames(*names) : MakeText("");
    Record("list", path, found, joined);
    return found;
}

bool RecordingHost::ReadTextFile(StringView path, Text* out) const
{
    const bool found = inner_->ReadTextFile(path, out);
    const Text hash = found ? Hash(*out) : MakeText("");
    Record("read", path, found, hash);
    return found;
}

bool RecordingHost::WriteTextFile(StringView path, StringView text)
{
    return inner_->WriteTextFile(path, text);  // what configure writes is its result, not a question
}

bool RecordingHost::Run(StringView program, vse::Span<const StringView> arguments, vse::u32 timeout_ms, RunResult* out)
{
    // A program is the same while its file is: its size and time are the question (a bare name was looked up in
    // PATH, which the lookup recorded).
    Text stamp = MakeText("");
    const bool found = inner_->FileStamp(program, &stamp);
    Record("stamp", program, found, stamp);
    return inner_->Run(program, arguments, timeout_ms, out);
}

bool RecordingHost::FileStamp(StringView path, Text* out) const
{
    const bool found = inner_->FileStamp(path, out);
    Record("stamp", path, found, found ? out->View() : StringView());
    return found;
}

bool RecordingHost::ReadRegistry(StringView key, StringView value, Text* out) const
{
    const bool found = inner_->ReadRegistry(key, value, out);
    Record("reg", key, found, value, found ? out->View() : StringView());
    return found;
}

void WriteConfigureCache(const Choices& choices, const RecordingHost& host, const ConfiguredTree& tree,
                         const ProbeResults& probes, Text* out)
{
    Text choices_text = MakeText("");
    WriteChoices(choices, &choices_text);
    AddLine(out, {kHeader, kFormat, kToolVersion});
    AddLine(out, {"choices", choices_text});
    for (const Text& q : host.Questions())
    {
        out->Append(q);
    }
    const Toolchain& t = tree.toolchain;
    vse::StringBuilder<vse::HeapAllocator> version(vse::HeapAllocator::Default());
    version.AppendUInt(t.version.major).Append('.').AppendUInt(t.version.minor).Append('.').AppendUInt(t.version.patch);
    AddLine(out, {"tcv", CompilerFamilyName(t.family), version.View(), PlatformName(t.platform), ArchName(t.arch),
                  Bool(t.can_run)});
    for (const TextField& f : kToolchainTexts)
    {
        AddLine(out, {"tc", f.name, t.*f.field});
    }
    for (const ListField& f : kToolchainLists)
    {
        for (const Text& item : t.*f.field)
        {
            AddLine(out, {"tcl", f.name, item});
        }
    }
    AddLine(out, {"tree", Bool(tree.compile_only), Bool(tree.have_vulkan)});
    for (const Flavor flavor : tree.flavors)
    {
        AddLine(out, {"flavor", FlavorName(flavor)});
    }
    for (const Text& d : tree.dropped_flavors)
    {
        AddLine(out, {"dropped", d});
    }
    for (const Text& d : tree.defines)
    {
        AddLine(out, {"tdef", d});
    }
    for (const LibraryProbe& l : probes.libraries)
    {
        AddLine(out, {"lib", l.name, l.cmake_name, Bool(l.required), Bool(l.found), l.version, l.source, l.note});
        for (const Text& v : l.targets)
        {
            AddLine(out, {"libt", v});
        }
        for (const Text& v : l.include_dirs)
        {
            AddLine(out, {"libi", v});
        }
        for (const Text& v : l.link_items)
        {
            AddLine(out, {"libl", v});
        }
    }
    for (const ProgramProbe& p : probes.programs)
    {
        AddLine(out, {"prog", p.name, Bool(p.required), p.path, p.version, p.note});
    }
    for (const FeatureDefine& d : probes.defines)
    {
        AddLine(out, {"fdef", d.define, d.target, Bool(d.exported)});
    }
    AddLine(out, {"pr", Bool(probes.have_pipewire), Bool(probes.have_slangc), probes.slangc, probes.vulkan_headers});
    AddLine(out, {"end"});
}

bool ReadConfigureCache(StringView text, const Choices& choices, DiscoveryHost* host, ConfiguredTree* tree_out,
                        ProbeResults* probes_out, Text* why)
{
    why->Clear();
    if (text.Length() == 0)
    {
        return false;
    }
    Text choices_text = MakeText("");
    WriteChoices(choices, &choices_text);
    ConfiguredTree tree;
    ProbeResults probes;
    bool have_toolchain = false;
    bool have_choices = false;
    bool complete = false;
    vse::u32 line_number = 0;
    usize start = 0;
    List<Text> f;
    auto stale = [&](StringView reason) -> bool
    {
        *why = MakeText(reason);
        return false;
    };
    while (start < text.Length())
    {
        usize end = start;
        while (end < text.Length() && text[end] != '\n')
        {
            ++end;
        }
        SplitFields(text.Substring(start, end - start), &f);
        start = end + 1;
        ++line_number;
        const StringView kind = f[0];
        if (line_number == 1)
        {
            if (!(kind == kHeader) || f.Size() != 3 || !(f[1] == kFormat))
            {
                return stale("the cache is not in this version's format");
            }
            if (!(f[2] == StringView(kToolVersion)))
            {
                return stale("the cache was written by another version of the tool");
            }
            continue;
        }
        if (kind == StringView("choices") && f.Size() == 2)
        {
            if (!(f[1] == choices_text.View()))
            {
                return stale("the choices changed");
            }
            have_choices = true;
        }
        else if (kind == StringView("q") && f.Size() >= 4)
        {
            if (!SameAnswer(f, host))
            {
                Text reason = MakeText("an answer changed (");
                reason.Append(f[1]);
                reason.Append(' ');
                reason.Append(f[2]);
                reason.Append(')');
                *why = vse::Move(reason);
                return false;
            }
        }
        else if (kind == StringView("tcv") && f.Size() == 6)
        {
            Toolchain& t = tree.toolchain;
            if (!ParseFamily(f[1], &t.family) || !ParseVersion(f[2], &t.version) || !ParsePlatform(f[3], &t.platform))
            {
                return stale("the cache is damaged");
            }
            t.arch = f[4] == StringView("arm64") ? Arch::Arm64 : Arch::X64;
            t.can_run = f[5] == StringView("1");
            have_toolchain = true;
        }
        else if (kind == StringView("tc") && f.Size() == 3)
        {
            for (const TextField& field : kToolchainTexts)
            {
                if (f[1] == StringView(field.name))
                {
                    tree.toolchain.*field.field = MakeText(f[2]);
                }
            }
        }
        else if (kind == StringView("tcl") && f.Size() == 3)
        {
            for (const ListField& field : kToolchainLists)
            {
                if (f[1] == StringView(field.name))
                {
                    (tree.toolchain.*field.field).Push(MakeText(f[2]));
                }
            }
        }
        else if (kind == StringView("tree") && f.Size() == 3)
        {
            tree.compile_only = f[1] == StringView("1");
            tree.have_vulkan = f[2] == StringView("1");
        }
        else if (kind == StringView("flavor") && f.Size() == 2)
        {
            Flavor flavor = Flavor::Plain;
            if (!ParseFlavor(f[1], &flavor))
            {
                return stale("the cache is damaged");
            }
            tree.flavors.Push(flavor);
        }
        else if (kind == StringView("dropped") && f.Size() == 2)
        {
            tree.dropped_flavors.Push(MakeText(f[1]));
        }
        else if (kind == StringView("tdef") && f.Size() == 2)
        {
            tree.defines.Push(MakeText(f[1]));
        }
        else if (kind == StringView("lib") && f.Size() == 8)
        {
            LibraryProbe l;
            l.name = MakeText(f[1]);
            l.cmake_name = MakeText(f[2]);
            l.required = f[3] == StringView("1");
            l.found = f[4] == StringView("1");
            l.version = MakeText(f[5]);
            l.source = MakeText(f[6]);
            l.note = MakeText(f[7]);
            probes.libraries.Push(vse::Move(l));
        }
        else if ((kind == StringView("libt") || kind == StringView("libi") || kind == StringView("libl")) &&
                 f.Size() == 2 && probes.libraries.Size() > 0)
        {
            LibraryProbe& l = probes.libraries[probes.libraries.Size() - 1];
            List<Text>& list = kind == StringView("libt")   ? l.targets
                               : kind == StringView("libi") ? l.include_dirs
                                                            : l.link_items;
            list.Push(MakeText(f[1]));
        }
        else if (kind == StringView("prog") && f.Size() == 6)
        {
            ProgramProbe p;
            p.name = MakeText(f[1]);
            p.required = f[2] == StringView("1");
            p.path = MakeText(f[3]);
            p.version = MakeText(f[4]);
            p.note = MakeText(f[5]);
            probes.programs.Push(vse::Move(p));
        }
        else if (kind == StringView("fdef") && f.Size() == 4)
        {
            FeatureDefine d;
            d.define = MakeText(f[1]);
            d.target = MakeText(f[2]);
            d.exported = f[3] == StringView("1");
            probes.defines.Push(vse::Move(d));
        }
        else if (kind == StringView("pr") && f.Size() == 5)
        {
            probes.have_pipewire = f[1] == StringView("1");
            probes.have_slangc = f[2] == StringView("1");
            probes.slangc = MakeText(f[3]);
            probes.vulkan_headers = MakeText(f[4]);
        }
        else if (kind == StringView("end") && f.Size() == 1)
        {
            complete = true;
        }
        else if (!(kind.Length() == 0 && f.Size() == 1))
        {
            return stale("the cache is damaged");
        }
    }
    // A cache cut short (a killed configure, a full disk) is never trusted: the last line says it is whole.
    if (!complete || !have_choices || !have_toolchain || tree.flavors.Size() == 0)
    {
        return stale("the cache is incomplete");
    }
    // A flavor left out depends on what no recorded answer shows (a sanitizer runtime installed since): asked again.
    if (tree.dropped_flavors.Size() > 0)
    {
        return stale("a flavor was left out last time");
    }
    CopyChoices(choices, &tree.choices);
    *tree_out = vse::Move(tree);
    *probes_out = vse::Move(probes);
    return true;
}

}  // namespace vsebuild
