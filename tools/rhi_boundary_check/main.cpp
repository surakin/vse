// rhi_boundary_check: the RHI boundary gate (Phase 4 Day 66). A C++ program since Phase 29 Day 527 (it was check.cmake,
// run with cmake -P; the two gave the same report on the tree and on every fixture before the script was deleted).
//
//   rhi_boundary_check --root <tree> --allowlist <file>
//
// Rule 1: no file under engine/, game/, tools/, tests/renderer/ outside engine/rhi/vulkan/ names a Vulkan API
// identifier (vk*, Vk*, VK_*,
//         PFN_vk*) or includes a vulkan header; the same for Direct3D 12 and DXGI outside engine/rhi/dx12/ and for
//         Metal outside engine/rhi/metal/ and tools/metal_mint/. In the Win32 platform directory
//         (engine/platform/windows/), `VK_` names are Win32 virtual-key codes (VK_ESCAPE, VK_SHIFT), not Vulkan's:
//         there only vk*, Vk*, PFN_vk* and a Vulkan include count.
// Rule 2: backend-agnostic engine/rhi/*.h must not include Vulkan/Wayland/X11 headers (or the headers of another
// backend). Exceptions live in the allow list as `path|reason`; stale or reasonless entries fail.
//
// Exit status: 0 clean; 1 problems; 2 a file or directory could not be read; 64 wrong arguments.
#include "gate_support.h"

#include "cstr/format.h"
#include "io/directory.h"
#include "log/output.h"
#include "os/command_line.h"

namespace
{

using gates::List;
using gates::StringView;
using gates::Text;
using vse::usize;

bool IsBlank(char c)
{
    return c == ' ' || c == '\t';
}

bool IsUpper(char c)
{
    return c >= 'A' && c <= 'Z';
}

bool IsNameChar(char c)
{
    return gates::IsIdentifierChar(c);
}

bool IsUpperNameChar(char c)
{
    return IsUpper(c) || (c >= '0' && c <= '9') || c == '_';
}

// `prefix[A-Z0-9_]+` at `t`.
bool UpperRun(StringView code, usize t, StringView prefix)
{
    if (!code.Substring(t).StartsWith(prefix))
    {
        return false;
    }
    const usize at = t + prefix.Length();
    return at < code.Length() && IsUpperNameChar(code[at]);
}

// `prefix[A-Z]` at `t`.
bool PrefixThenCapital(StringView code, usize t, StringView prefix)
{
    if (!code.Substring(t).StartsWith(prefix))
    {
        return false;
    }
    const usize at = t + prefix.Length();
    return at < code.Length() && IsUpper(code[at]);
}

bool VulkanNameAt(StringView code, usize t, bool win32)
{
    return PrefixThenCapital(code, t, "vk") || PrefixThenCapital(code, t, "Vk") ||
           code.Substring(t).StartsWith("PFN_vk") || (!win32 && UpperRun(code, t, "VK_"));
}

bool DirectXNameAt(StringView code, usize t)
{
    return code.Substring(t).StartsWith("ID3D12") || code.Substring(t).StartsWith("IDXGI") ||
           PrefixThenCapital(code, t, "D3D12") || UpperRun(code, t, "D3D12_") || UpperRun(code, t, "DXGI_") ||
           UpperRun(code, t, "D3D_FEATURE_LEVEL_") || code.Substring(t).StartsWith("PFN_D3D12");
}

// `MTL[A-Z][A-Za-z0-9_]+`: a capital and at least one more name character.
bool MetalNameAt(StringView code, usize t)
{
    return PrefixThenCapital(code, t, "MTL") && t + 5 < code.Length() && IsNameChar(code[t + 4]) &&
           IsNameChar(code[t + 5]);
}

// Whether a name from `Names` begins at an identifier boundary of `code`.
template <typename Predicate> bool HasName(StringView code, Predicate at)
{
    for (usize t = 0; t < code.Length(); ++t)
    {
        if ((t == 0 || !IsNameChar(code[t - 1])) && at(code, t))
        {
            return true;
        }
    }
    return false;
}

// The `<name>` or `"name"` of an include line: `^[ \t]*#[ \t]*(include|import)[ \t]*[<"][^>"]*[>"]`; false when the
// line is not one.
bool IncludeName(StringView line, StringView* name)
{
    usize i = 0;
    while (i < line.Length() && IsBlank(line[i]))
    {
        ++i;
    }
    if (i >= line.Length() || line[i] != '#')
    {
        return false;
    }
    ++i;
    while (i < line.Length() && IsBlank(line[i]))
    {
        ++i;
    }
    if (line.Substring(i).StartsWith("include"))
    {
        i += 7;
    }
    else if (line.Substring(i).StartsWith("import"))
    {
        i += 6;
    }
    else
    {
        return false;
    }
    while (i < line.Length() && IsBlank(line[i]))
    {
        ++i;
    }
    if (i >= line.Length() || (line[i] != '<' && line[i] != '"'))
    {
        return false;
    }
    ++i;
    usize end = i;
    while (end < line.Length() && line[end] != '>' && line[end] != '"')
    {
        ++end;
    }
    if (end >= line.Length())
    {
        return false;
    }
    *name = line.Substring(i, end - i);
    return true;
}

bool Contains(StringView text, StringView part)
{
    return text.Find(part) != text.Length();
}

bool IncludesVulkan(StringView code)
{
    StringView name;
    return IncludeName(code, &name) && (Contains(name, "Vulkan") || Contains(name, "vulkan"));
}

bool IncludesDirectX(StringView code)
{
    StringView name;
    return IncludeName(code, &name) && (Contains(name, "d3d12") || Contains(name, "dxgi") ||
                                        Contains(name, "d3dcommon") || Contains(name, "dxcapi"));
}

// The framework names after `Metal`: "", Kit, PerformanceShaders, PerformanceShadersGraph, FX.
const char* const kMetalSuffixes[] = {"", "Kit", "PerformanceShaders", "PerformanceShadersGraph", "FX"};

bool IncludesMetal(StringView code)
{
    StringView name;
    if (IncludeName(code, &name) && name.StartsWith("Metal"))
    {
        const StringView rest = name.Substring(5);
        for (const char* suffix : kMetalSuffixes)
        {
            const StringView s(suffix);
            if (rest.StartsWith(s) && rest.Length() > s.Length() && rest[s.Length()] == '/')
            {
                return true;
            }
        }
    }
    // `@import Metal;` (the script read the `;` as <SEMI>) or `@import Metal.Foo`.
    usize i = 0;
    while (i < code.Length() && IsBlank(code[i]))
    {
        ++i;
    }
    if (!code.Substring(i).StartsWith("@import"))
    {
        return false;
    }
    i += 7;
    const usize blanks = i;
    while (i < code.Length() && IsBlank(code[i]))
    {
        ++i;
    }
    if (i == blanks || !code.Substring(i).StartsWith("Metal"))
    {
        return false;
    }
    i += 5;
    for (const char* suffix : kMetalSuffixes)
    {
        const StringView s(suffix);
        if (!code.Substring(i).StartsWith(s))
        {
            continue;
        }
        usize k = i + s.Length();
        while (k < code.Length() && IsBlank(code[k]))
        {
            ++k;
        }
        if (k < code.Length() && (code[k] == ';' || code[k] == '.'))
        {
            return true;
        }
    }
    return false;
}

// A backend include in an agnostic header (read on the raw line): wayland, X11, xcb or the headers of another backend.
bool IncludesBackend(StringView line)
{
    StringView name;
    return IncludeName(line, &name) &&
           (Contains(name, "wayland") || Contains(name, "x11") || Contains(name, "X11") || Contains(name, "xcb") ||
            Contains(name, "rhi/null/") || Contains(name, "rhi/dx12/") || Contains(name, "rhi/metal/"));
}

// The script's reading of a line: block comments (which may span lines) and `//` comments dropped; string literals kept
// (dlsym("vkFoo") is Vulkan API use too).
void CodeOf(StringView line, bool* in_block, Text* out)
{
    Text code = vsebuild::MakeText("");
    StringView rest = line;
    while (rest.Length() > 0)
    {
        if (*in_block)
        {
            const usize close = rest.Find("*/");
            if (close == rest.Length())
            {
                rest = StringView();
            }
            else
            {
                rest = rest.Substring(close + 2);
                *in_block = false;
            }
        }
        else
        {
            const usize open = rest.Find("/*");
            const usize slashes = rest.Find("//");
            if (slashes != rest.Length() && (open == rest.Length() || slashes < open))
            {
                code.Append(rest.Substring(0, slashes));
                rest = StringView();
            }
            else if (open == rest.Length())
            {
                code.Append(rest);
                rest = StringView();
            }
            else
            {
                code.Append(rest.Substring(0, open));
                code.Append(' ');
                rest = rest.Substring(open + 2);
                *in_block = true;
            }
        }
    }
    *out = vse::Move(code);
}

int Usage(StringView detail)
{
    vse::out::PrintError("rhi_boundary_check: %.*s\nusage: rhi_boundary_check --root <tree> --allowlist <file>\n",
                         static_cast<int>(detail.Length()), detail.Data());
    return 64;
}

}  // namespace

int main(int argc, char** argv)
{
    static const vse::os::CommandLineOption options[] = {{"root", true}, {"allowlist", true}};
    const vse::os::CommandLine<vse::HeapAllocator> line(vse::HeapAllocator::Default(), argc, argv,
                                                        vse::Span<const vse::os::CommandLineOption>(options, 2));
    StringView root_text;
    StringView allowlist_path;
    if (!line.Ok() || line.ArgCount() != 0 || !line.TryGetOption("root", root_text) ||
        !line.TryGetOption("allowlist", allowlist_path))
    {
        return Usage(line.Ok() ? StringView("--root and --allowlist are required, and nothing else") : line.Error());
    }
    vse::io::Path root;
    if (!vse::io::Path::Parse(root_text, vse::io::NativePathStyle(), &root))
    {
        return Usage("--root is not a path");
    }
    gates::Report report;

    // The allow list: `path|reason`, each path an existing file.
    Text allow_text = vsebuild::MakeText("");
    if (!gates::ReadTextAt(allowlist_path, &allow_text))
    {
        vse::out::PrintError("rhi_boundary_check: cannot read %s\n", allowlist_path.Data());
        return 2;
    }
    List<Text> allowed;
    List<bool> allow_used;
    List<StringView> allow_lines;
    gates::Lines(allow_text.View(), &allow_lines);
    for (const StringView raw : allow_lines)
    {
        const StringView entry = gates::Strip(raw);
        if (entry.Length() == 0 || entry[0] == '#')
        {
            continue;
        }
        const usize bar = entry.Find("|");
        if (bar == entry.Length() || bar < 1)
        {
            report.Problem(vsebuild::Concat({"allow-list entry has no reason: ", entry}).View());
            continue;
        }
        const StringView path = gates::Strip(entry.Substring(0, bar));
        if (gates::Strip(entry.Substring(bar + 1)).Length() == 0)
        {
            report.Problem(vsebuild::Concat({"allow-list entry has an empty reason: ", entry}).View());
            continue;
        }
        if (!vse::io::Exists(root.Join(path)))
        {
            report.Problem(vsebuild::Concat({"stale allow-list entry (file missing): ", path}).View());
            continue;
        }
        allowed.Push(vsebuild::MakeText(path));
        allow_used.Push(false);
    }

    static const StringView kExtensions[] = {".h", ".hpp", ".cpp", ".cc", ".c", ".inl", ".mm"};
    List<Text> files;
    if (!gates::ListSources(root, "engine;game;tools;tests/renderer", kExtensions, 7, &files))
    {
        vse::out::PrintError("rhi_boundary_check: cannot read the tree under %s\n", root_text.Data());
        return 2;
    }
    for (const Text& file : files)
    {
        const StringView f = file.View();
        // Its own fixtures, and the planted violations the other gates keep as fixtures (a D3D12 include in
        // platform_neutral_check's).
        if (f.StartsWith("tools/rhi_boundary_check/"))
        {
            continue;
        }
        if (f.StartsWith("tools/"))
        {
            const StringView rest = f.Substring(6);
            const usize slash = rest.Find("/");
            if (slash != rest.Length() && slash > 0 && rest.Substring(slash).StartsWith("/fixtures/"))
            {
                continue;
            }
        }
        const bool win32 = f.StartsWith("engine/platform/windows/");
        const bool vulkan_ok = f.StartsWith("engine/rhi/vulkan/");
        const bool dx_ok = f.StartsWith("engine/rhi/dx12/");
        const bool mtl_ok = f.StartsWith("engine/rhi/metal/") || f.StartsWith("tools/metal_mint/");
        Text whole = vsebuild::MakeText("");
        if (!gates::ReadText(root, f, &whole))
        {
            vse::out::PrintError("rhi_boundary_check: cannot read %s\n", file.CStr());
            return 2;
        }
        List<StringView> lines;
        gates::Lines(whole.View(), &lines);
        List<Text> hits;
        bool in_block = false;
        for (usize n = 0; n < lines.Size(); ++n)
        {
            Text code = vsebuild::MakeText("");
            CodeOf(lines[n], &in_block, &code);
            const StringView c = code.View();
            bool hit = false;
            if (!vulkan_ok &&
                (IncludesVulkan(c) || HasName(c, [win32](StringView s, usize t) { return VulkanNameAt(s, t, win32); })))
            {
                hit = true;
            }
            else if (!dx_ok && (IncludesDirectX(c) || HasName(c, DirectXNameAt)))
            {
                hit = true;
            }
            else if (!mtl_ok && (IncludesMetal(c) || HasName(c, MetalNameAt)))
            {
                hit = true;
            }
            if (hit)
            {
                char number[24];
                vse::FormatTo(number, sizeof(number), "%zu", n + 1);
                hits.Push(vsebuild::Concat({f, ":", number, ": ", lines[n]}));
            }
        }
        // Reverse rule: agnostic RHI headers.
        if (f.StartsWith("engine/rhi/") && f.Substring(11).Find("/") == f.Substring(11).Length() && f.EndsWith(".h"))
        {
            for (usize n = 0; n < lines.Size(); ++n)
            {
                if (IncludesBackend(lines[n]))
                {
                    char number[24];
                    vse::FormatTo(number, sizeof(number), "%zu", n + 1);
                    hits.Push(vsebuild::Concat({f, ":", number, ": backend include in agnostic header: ", lines[n]}));
                }
            }
        }
        if (hits.Size() == 0)
        {
            continue;
        }
        bool covered = false;
        for (usize a = 0; a < allowed.Size(); ++a)
        {
            if (allowed[a].View() == f)
            {
                covered = true;
                allow_used[a] = true;
            }
        }
        if (!covered)
        {
            for (const Text& h : hits)
            {
                report.Problem(vsebuild::Concat({"boundary violation: ", h.View()}).View());
            }
        }
    }
    for (usize a = 0; a < allowed.Size(); ++a)
    {
        if (!allow_used[a])
        {
            report.Problem(
                vsebuild::Concat({"stale allow-list entry (no Vulkan, D3D12 or Metal use left): ", allowed[a].View()})
                    .View());
        }
    }
    if (report.Count() > 0)
    {
        vse::out::PrintError("rhi_boundary_check: %zu problem(s)\n", report.Count());
        return 1;
    }
    vse::out::Print("rhi_boundary_check: clean (0 problems)\n");
    return 0;
}
