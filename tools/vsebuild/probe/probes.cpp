#include "probe/probes.h"

#include "probe/pc_file.h"

#include "containers/array.h"
#include "lang/initializer_list.h"
#include "string/string.h"

namespace vsebuild
{
namespace
{

using vse::StringView;
using vse::usize;

// `slangc -v` gets as long as CMake gives it: a program of that name that waits for input would hang configure.
constexpr vse::u32 kSlangcTimeoutMs = 10000;

// A system library the Linux build links, found from its .pc file (CMake's pkg_check_modules), else by a plain search
// for the library and its header.
struct PkgSpec
{
    const char* package;  // the .pc name
    const char* cmake;    // the CMake imported target
    const char* library;  // the fallback: lib<library>.so
    const char* header;   // the fallback: a header under /usr/include
    const char* targets;  // the modules that link it, blank-separated
};

constexpr vse::Array<PkgSpec, 6> kLinuxPackages = {{
    {"wayland-client", "PkgConfig::WaylandClient", "wayland-client", "wayland-client.h", "platform"},
    {"xkbcommon", "PkgConfig::XkbCommon", "xkbcommon", "xkbcommon/xkbcommon.h", "platform"},
    {"x11", "PkgConfig::X11Client", "X11", "X11/Xlib.h", "platform"},
    {"xcursor", "PkgConfig::XcursorClient", "Xcursor", "X11/Xcursor/Xcursor.h", "platform"},
    {"xi", "PkgConfig::XiClient", "Xi", "X11/extensions/XInput2.h", "platform"},
    {"xfixes", "PkgConfig::XfixesClient", "Xfixes", "X11/extensions/Xfixes.h", "platform"},
}};

// A library of the Windows SDK or MSVC and the modules that link it (the CMake files' lists).
struct NamedSpec
{
    const char* name;
    const char* targets;
};

constexpr vse::Array<NamedSpec, 18> kWindowsLibraries = {{
    {"wtsapi32", "foundation_base"},
    {"user32", "foundation_base platform"},
    {"bcrypt", "foundation_base foundation_io"},
    {"advapi32", "foundation_io foundation_settings"},
    {"shell32", "foundation_io platform"},
    {"ole32", "foundation_io platform audio"},
    {"dbghelp", "foundation_debug"},
    {"psapi", "foundation_debug"},
    {"synchronization", "foundation_debug"},
    {"shlwapi", "sentry"},
    {"version", "sentry"},
    {"gdi32", "platform"},
    {"d3d12", "rhi_dx12"},
    {"dxgi", "rhi_dx12"},
    {"dxguid", "rhi_dx12"},
    {"avrt", "audio"},
    {"ws2_32", "net"},
    {"iphlpapi", "net"},
}};

constexpr vse::Array<NamedSpec, 11> kMacosFrameworks = {{
    {"Foundation", "foundation_base foundation_io rhi_metal metal_mint"},
    {"CoreGraphics", "foundation_base"},
    {"CoreServices", "foundation_io"},
    {"CoreFoundation", "foundation_settings audio"},
    {"AppKit", "platform rhi_metal engine_c"},
    {"QuartzCore", "platform rhi_metal engine_c"},
    {"Metal", "rhi_metal metal_mint"},
    {"AudioToolbox", "audio"},
    {"CoreAudio", "audio"},
    {"CoreVideo", "host_cocoa"},
    {"Carbon", "macos_input_tests"},
}};

void SplitWords(StringView text, List<Text>* out)
{
    usize i = 0;
    while (i < text.Length())
    {
        while (i < text.Length() && text[i] == ' ')
        {
            ++i;
        }
        const usize start = i;
        while (i < text.Length() && text[i] != ' ')
        {
            ++i;
        }
        if (i > start)
        {
            out->Push(MakeText(text.Substring(start, i - start)));
        }
    }
}

StringView FirstOutputLine(StringView text)
{
    usize end = 0;
    while (end < text.Length() && text[end] != '\n' && text[end] != '\r')
    {
        ++end;
    }
    return text.Substring(0, end);
}

void AddDefine(ProbeResults* out, StringView define, StringView target, bool exported)
{
    FeatureDefine d;
    d.define = MakeText(define);
    d.target = MakeText(target);
    d.exported = exported;
    out->defines.Push(vse::Move(d));
}

void AddProgram(ProbeResults* out, StringView name, bool required, Text path, StringView note)
{
    ProgramProbe p;
    p.name = MakeText(name);
    p.required = required;
    p.path = vse::Move(path);
    p.note = MakeText(note);
    out->programs.Push(vse::Move(p));
}

// Whether a path is under the Windows directory (`SystemRoot`, else C:/Windows), compared without case.
bool UnderWindowsDirectory(const DiscoveryHost& host, StringView path)
{
    Text root = MakeText("C:/Windows");
    Text from_env = MakeText("");
    if (host.GetEnvironment("SystemRoot", &from_env))
    {
        root = NormalizePath(from_env);
    }
    if (path.Length() <= root.Length() || path[root.Length()] != '/')
    {
        return false;
    }
    for (usize i = 0; i < root.Length(); ++i)
    {
        char a = path[i];
        char b = root.View()[i];
        a = (a >= 'A' && a <= 'Z') ? static_cast<char>(a - 'A' + 'a') : a;
        b = (b >= 'A' && b <= 'Z') ? static_cast<char>(b - 'A' + 'a') : b;
        if (a != b)
        {
            return false;
        }
    }
    return true;
}

// The first of several names on PATH.
Text FindFirst(const DiscoveryHost& host, vse::InitializerList<StringView> names)
{
    Text path = MakeText("");
    for (const StringView name : names)
    {
        if (FindInPath(host, name, &path))
        {
            return path;
        }
    }
    return MakeText("");
}

void ProbeLinuxLibraries(DiscoveryHost* host, ProbeResults* out)
{
    List<Text> pc_dirs;
    PcSearchDirectories(*host, &pc_dirs);
    List<Text> lib_dirs;
    SystemLibraryDirectories(*host, &lib_dirs);
    for (const PkgSpec& spec : kLinuxPackages)
    {
        LibraryProbe probe;
        probe.name = MakeText(spec.package);
        probe.cmake_name = MakeText(spec.cmake);
        SplitWords(spec.targets, &probe.targets);
        PcPackage package;
        Text why = MakeText("");
        if (ResolvePcPackage(host, pc_dirs, spec.package, "", &package, &why))
        {
            probe.found = true;
            probe.source = MakeText("pkg-config file");
            probe.version = vse::Move(package.version);
            for (Text& dir : package.include_dirs)
            {
                // The compiler searches these two itself; CMake's imported targets leave them out as well.
                if (dir != "/usr/include" && dir != "/usr/local/include")
                {
                    probe.include_dirs.Push(vse::Move(dir));
                }
            }
            probe.link_items = vse::Move(package.link_items);
        }
        else
        {
            // No usable .pc file: the library and its header where the system keeps them.
            for (const Text& dir : lib_dirs)
            {
                Text file = JoinPath(dir, "lib");
                file.Append(spec.library);
                file.Append(".so");
                if (!probe.found && host->FileExists(file))
                {
                    probe.found = true;
                    probe.link_items.Push(vse::Move(file));
                }
            }
            const Text header = JoinPath("/usr/include", spec.header);
            probe.found = probe.found && host->FileExists(header);
            if (probe.found)
            {
                probe.source = MakeText("library search");
                probe.note = vse::Move(why);  // /usr/include is the compiler's own directory: no -I for it
            }
            else
            {
                probe.link_items.Clear();
                probe.note = vse::Move(why);
                probe.note.Append("; nor lib");
                probe.note.Append(spec.library);
                probe.note.Append(".so with ");
                probe.note.Append(spec.header);
                probe.note.Append(" in the system's directories");
            }
        }
        out->libraries.Push(vse::Move(probe));
    }
    // The PipeWire and SPA client headers: optional (libpipewire is loaded at run time, never linked).
    struct HeaderSpec
    {
        const char* name;
        const char* header;
        const char* suffix;
    };
    const vse::Array<HeaderSpec, 2> headers = {{
        {"pipewire", "pipewire/pipewire.h", "pipewire-0.3"},
        {"spa", "spa/param/audio/format-utils.h", "spa-0.2"},
    }};
    bool all = true;
    for (const HeaderSpec& spec : headers)
    {
        LibraryProbe probe;
        probe.name = MakeText(spec.name);
        probe.cmake_name = MakeText(spec.name[0] == 'p' ? "ENGINE_PIPEWIRE_INCLUDE" : "ENGINE_SPA_INCLUDE");
        probe.targets.Push(MakeText("audio"));
        probe.required = false;
        probe.source = MakeText("header search");
        for (const StringView root : {StringView("/usr/local/include"), StringView("/usr/include")})
        {
            for (const bool with_suffix : {false, true})
            {
                const Text dir = with_suffix ? JoinPath(root, spec.suffix) : MakeText(root);
                if (!probe.found && host->FileExists(View(JoinPath(dir, spec.header))))
                {
                    probe.found = true;
                    probe.include_dirs.Push(MakeText(dir));
                }
            }
        }
        if (!probe.found)
        {
            probe.note = MakeText("no ");
            probe.note.Append(spec.header);
            probe.note.Append(": the PipeWire audio device is left out (ALSA stays)");
        }
        all = all && probe.found;
        out->libraries.Push(vse::Move(probe));
    }
    out->have_pipewire = all;
}

void ProbeWindowsLibraries(const Toolchain& t, DiscoveryHost* host, ProbeResults* out)
{
    for (const NamedSpec& spec : kWindowsLibraries)
    {
        LibraryProbe probe;
        probe.name = MakeText(spec.name);
        probe.cmake_name = MakeText(spec.name);
        SplitWords(spec.targets, &probe.targets);
        Text file = MakeText(spec.name);
        file.Append(".lib");
        for (const Text& flag : t.link_flags)
        {
            const StringView prefix("/LIBPATH:");
            if (!probe.found && flag.View().StartsWith(prefix) &&
                host->FileExists(View(JoinPath(flag.View().Substring(prefix.Length()), file))))
            {
                probe.found = true;
            }
        }
        probe.source = MakeText("Windows SDK");
        if (probe.found)
        {
            probe.link_items.Push(vse::Move(file));
        }
        else
        {
            probe.note = MakeText("not in the MSVC or Windows SDK library directories");
        }
        out->libraries.Push(vse::Move(probe));
    }
}

void ProbeMacosFrameworks(const Toolchain& t, DiscoveryHost* host, ProbeResults* out)
{
    for (const NamedSpec& spec : kMacosFrameworks)
    {
        LibraryProbe probe;
        probe.name = MakeText(spec.name);
        probe.cmake_name = MakeText("-framework ");
        probe.cmake_name.Append(spec.name);
        SplitWords(spec.targets, &probe.targets);
        probe.source = MakeText("framework");
        Text dir = JoinPath(t.sysroot, "System/Library/Frameworks");
        dir = JoinPath(dir, spec.name);
        dir.Append(".framework");
        probe.found = host->DirectoryExists(dir);
        if (probe.found)
        {
            probe.link_items.Push(MakeText("-framework"));
            probe.link_items.Push(MakeText(spec.name));
        }
        else
        {
            probe.note = MakeText("not in the SDK (");
            probe.note.Append(dir);
            probe.note.Append(")");
        }
        out->libraries.Push(vse::Move(probe));
    }
}

// Whether the copy under `to` holds a header or directory that `from` no longer has (an SDK update dropped it).
bool HasDroppedHeaders(DiscoveryHost* host, StringView from, StringView to)
{
    List<Text> names;
    if (!host->ListDirectory(to, &names))
    {
        return false;  // nothing copied yet
    }
    for (const Text& name : names)
    {
        const Text source = JoinPath(from, name);
        const Text target = JoinPath(to, name);
        if (host->DirectoryExists(target))
        {
            if (HasDroppedHeaders(host, source, target))
            {
                return true;
            }
        }
        else if (!host->FileExists(source))
        {
            return true;
        }
    }
    return false;
}

// Copies the Vulkan SDK's vulkan/ and vk_video/ headers into the tree, so the SDK's other headers (slang, shaderc, dxc)
// stay out of the include path.
bool CopyHeaders(DiscoveryHost* host, StringView from, StringView to, Text* error)
{
    List<Text> names;
    if (!host->ListDirectory(from, &names))
    {
        *error = MakeText("cannot list ");
        error->Append(from);
        return false;
    }
    for (const Text& name : names)
    {
        const Text source = JoinPath(from, name);
        const Text target = JoinPath(to, name);
        if (host->DirectoryExists(source))
        {
            if (!CopyHeaders(host, source, target, error))
            {
                return false;
            }
        }
        else if (name.View().EndsWith(".h"))
        {
            // Written only when it differs: a rewritten header is newer than the objects that include it, and every
            // build whose probes ran again would compile all of them again.
            Text text = MakeText("");
            Text present = MakeText("");
            if (!host->ReadTextFile(source, &text))
            {
                *error = MakeText("cannot copy ");
                error->Append(source);
                return false;
            }
            if (host->ReadTextFile(target, &present) && present.View() == text.View())
            {
                continue;
            }
            if (!host->WriteTextFile(target, text))
            {
                *error = MakeText("cannot copy ");
                error->Append(source);
                return false;
            }
        }
    }
    return true;
}

void ProbePrograms(const ConfiguredTree& tree, DiscoveryHost* host, ProbeResults* out)
{
    const Toolchain& t = tree.toolchain;
    const bool windows = t.platform == Platform::Windows;
    const Text git = FindFirst(*host, {"git"});
    Text bash = MakeText("");
    if (windows)
    {
        // Git for Windows' bash: beside its git (cmd/git.exe -> bin/bash.exe), else where it installs, else on PATH but
        // never under the Windows directory (System32's bash.exe starts WSL, a Linux system, not Git Bash).
        const usize slash = git.View().LastIndexOf('/');
        if (slash != git.Length())
        {
            const StringView cmd_dir = git.View().Substring(0, slash);
            const usize up = cmd_dir.LastIndexOf('/');
            const Text candidate = JoinPath(up == cmd_dir.Length() ? cmd_dir : cmd_dir.Substring(0, up),
                                            "bin/bash.exe");
            if (host->FileExists(candidate))
            {
                bash = MakeText(candidate);
            }
        }
        if (bash.Length() == 0 && host->FileExists("C:/Program Files/Git/bin/bash.exe"))
        {
            bash = MakeText("C:/Program Files/Git/bin/bash.exe");
        }
        Text on_path = MakeText("");
        if (bash.Length() == 0 && FindInPath(*host, "bash", &on_path) && !UnderWindowsDirectory(*host, on_path))
        {
            bash = vse::Move(on_path);
        }
    }
    else
    {
        FindInPath(*host, "bash", &bash);
    }
    AddProgram(out, "bash", true, vse::Move(bash), "runs scripts/test-phase.sh and the script tests");
    AddProgram(out, "git", false, MakeText(git), "the scoped test runs (--affected) and the phase map's tests");
    if (!windows)
    {
        AddProgram(out, "strip", false, FindFirst(*host, {"strip"}), "the split-debug-info tests");
        AddProgram(out, "nawk", false, FindFirst(*host, {"nawk", "original-awk"}),
                   "the test-phase script's check under a second awk");
    }
    // The tests that read a built binary's imports use what the CMake build uses: readelf on Linux, link.exe /dump with
    // MSVC and the llvm-readobj beside clang-cl on Windows (macOS reads none).
    if (t.platform == Platform::Linux)
    {
        AddProgram(out, "readobj", false, FindFirst(*host, {"readelf"}), "the tests that read a built binary");
    }
    else if (windows)
    {
        Text tool = t.family == CompilerFamily::ClangCl ? JoinPath(t.llvm_dir, "bin/llvm-readobj.exe")
                                                        : MakeText(t.linker);
        AddProgram(out, "readobj", false, host->FileExists(tool) ? vse::Move(tool) : MakeText(""),
                   "the tests that read a built binary's imports");
    }
    AddProgram(out, "spirv-val", false, FindFirst(*host, {"spirv-val"}), "validates minted SPIR-V");

    // slangc: ENGINE_SLANGC, then the install locations BUILD.md records, then PATH; refused when -v is not a Slang
    // version (an unrelated program of that name exists: kitty's on the Mac). Not used by a compile-only tree.
    ProgramProbe slangc;
    slangc.name = MakeText("slangc");
    slangc.note = MakeText("re-mints the shaders; without it the committed outputs are used");
    if (!tree.compile_only)
    {
        Text candidate = MakeText("");
        if (!host->GetEnvironment("ENGINE_SLANGC", &candidate))
        {
            Text home = MakeText("");
            const Text from_home = host->GetEnvironment("HOME", &home)
                                       ? JoinPath(home, "tools/slang-2026.18.2/bin/slangc")
                                       : MakeText("");
            const Text windows_tools = MakeText("C:/Tools/slang-2026.18.2/bin/slangc.exe");
            if (windows && host->FileExists(windows_tools))
            {
                candidate = MakeText(windows_tools);
            }
            else if (from_home.Length() > 0 && host->FileExists(from_home))
            {
                candidate = MakeText(from_home);
            }
            else
            {
                FindInPath(*host, "slangc", &candidate);
            }
        }
        else
        {
            candidate = NormalizePath(candidate);
        }
        if (candidate.Length() > 0)
        {
            RunResult result;
            const vse::Array<StringView, 1> arguments = {"-v"};
            const bool ran = host->Run(candidate, vse::Span<const StringView>(arguments.Data(), arguments.Size()),
                                       kSlangcTimeoutMs, &result) &&
                             result.started;
            const StringView version = result.timed_out ? StringView("no answer in 10 s")
                                                        : FirstOutputLine(result.output);
            if (ran && IsSlangVersion(version))
            {
                slangc.path = vse::Move(candidate);
                slangc.version = MakeText(version.StartsWith("v") ? version.Substring(1) : version);
                if (!(slangc.version == StringView(kPinnedSlangVersion)))
                {
                    slangc.note = MakeText("not the version BUILD.md pins (");
                    slangc.note.Append(kPinnedSlangVersion);
                    slangc.note.Append("): minted shaders would differ from the committed ones");
                }
            }
            else
            {
                slangc.note = MakeText(candidate);
                slangc.note.Append(" is not the Slang compiler (-v said '");
                slangc.note.Append(version);
                slangc.note.Append("'): the committed shader outputs are used");
            }
        }
    }
    else
    {
        slangc.note = MakeText("compile-only: the committed shader outputs are used");
    }
    out->have_slangc = slangc.path.Length() > 0;
    out->slangc = MakeText(slangc.path);
    out->programs.Push(vse::Move(slangc));
}

}  // namespace

bool IsSlangVersion(StringView text)
{
    usize i = text.StartsWith("v") ? 1 : 0;
    if (text.Length() < i + 4 || text[i] != '2' || text[i + 1] != '0')
    {
        return false;
    }
    int parts = 0;
    while (i < text.Length())
    {
        const usize start = i;
        while (i < text.Length() && text[i] >= '0' && text[i] <= '9')
        {
            ++i;
        }
        if (i == start)
        {
            return false;
        }
        ++parts;
        if (i < text.Length())
        {
            if (text[i] != '.')
            {
                return false;
            }
            ++i;
            if (i == text.Length())
            {
                return false;
            }
        }
    }
    return parts == 2 || parts == 3;
}

bool RunProbes(const ConfiguredTree& tree, DiscoveryHost* host, StringView build_dir, ProbeResults* out, Text* error)
{
    ProbeResults results;
    const Toolchain& t = tree.toolchain;
    switch (t.platform)
    {
    case Platform::Linux: ProbeLinuxLibraries(host, &results); break;
    case Platform::Windows: ProbeWindowsLibraries(t, host, &results); break;
    case Platform::Macos: ProbeMacosFrameworks(t, host, &results); break;
    }
    // libdl: CMake's CMAKE_DL_LIBS (os::LoadLibrary, the audio backends' dlopen): `-ldl` on Linux, nothing on Windows
    // and macOS (where CMake's variable is empty), so a build file names it on every platform.
    LibraryProbe dl;
    dl.name = MakeText("dl");
    dl.cmake_name = MakeText("${CMAKE_DL_LIBS}");
    SplitWords("foundation_base audio", &dl.targets);
    dl.found = true;
    dl.source = MakeText(t.platform == Platform::Linux ? "C library" : "the system (nothing to link)");
    if (t.platform == Platform::Linux)
    {
        dl.link_items.Push(MakeText("-ldl"));
    }
    results.libraries.Push(vse::Move(dl));
    // The maths library (`m` in CMake's link lines of UNIX systems, libvorbis's): `-lm` on Linux and macOS.
    LibraryProbe maths;
    maths.name = MakeText("m");
    maths.cmake_name = MakeText("m");
    SplitWords("vorbis", &maths.targets);
    maths.found = true;
    maths.source = MakeText(t.platform == Platform::Windows ? "the system (nothing to link)" : "C library");
    if (t.platform != Platform::Windows)
    {
        maths.link_items.Push(MakeText("-lm"));
    }
    results.libraries.Push(vse::Move(maths));
    // The POSIX real-time and thread libraries that sentry-native (`rt`) and libunwind (`pthread`) name in CMake:
    // `-lrt` and `-lpthread` on Linux, nothing elsewhere (macOS has them in the system library).
    for (const char* name : {"rt", "pthread"})
    {
        LibraryProbe posix;
        posix.name = MakeText(name);
        posix.cmake_name = MakeText(name);
        SplitWords(StringView(name) == StringView("rt") ? "sentry" : "unwind", &posix.targets);
        posix.found = true;
        posix.source = MakeText(t.platform == Platform::Linux ? "C library" : "the system (nothing to link)");
        if (t.platform == Platform::Linux)
        {
            Text item = MakeText("-l");
            item.Append(name);
            posix.link_items.Push(vse::Move(item));
        }
        results.libraries.Push(vse::Move(posix));
    }
    if (t.platform == Platform::Windows && tree.have_vulkan)
    {
        results.vulkan_headers = JoinPath(build_dir, "vulkan_headers");
        // A header the SDK no longer has must not stay on the include path: then the copy is made again from nothing.
        // Otherwise the files stay as they are, and only changed ones are written.
        bool dropped = false;
        for (const StringView part : {StringView("vulkan"), StringView("vk_video")})
        {
            dropped = dropped || HasDroppedHeaders(host, View(JoinPath(View(JoinPath(t.vulkan_sdk, "Include")), part)),
                                                   View(JoinPath(results.vulkan_headers, part)));
        }
        if (dropped && !host->RemoveTree(results.vulkan_headers))
        {
            *error = MakeText("cannot remove the old copy of the Vulkan headers in ");
            error->Append(results.vulkan_headers);
            return false;
        }
        for (const StringView part : {StringView("vulkan"), StringView("vk_video")})
        {
            const Text from = JoinPath(View(JoinPath(t.vulkan_sdk, "Include")), part);
            if (host->DirectoryExists(from) &&
                !CopyHeaders(host, from, View(JoinPath(results.vulkan_headers, part)), error))
            {
                return false;
            }
        }
        // Asked again so the cache sees a copy that went missing.
        if (!host->DirectoryExists(View(JoinPath(results.vulkan_headers, "vulkan"))))
        {
            *error = MakeText("the copy of the Vulkan headers in ");
            error->Append(results.vulkan_headers);
            error->Append(" is missing");
            return false;
        }
    }
    if (t.platform == Platform::Windows)
    {
        // The copy as a header-only library: `os` names it (engine/foundation/os/build.conf), so every compile that
        // links the foundation sees it, as CMake's foundation_base exports it. Without Vulkan it is there and empty.
        LibraryProbe headers;
        headers.name = MakeText("vulkan-headers");
        headers.cmake_name = MakeText("ENGINE_VULKAN_HEADERS_DIR");
        headers.targets.Push(MakeText("os"));
        headers.found = true;
        headers.source = MakeText(tree.have_vulkan ? "the tree's copy of the Vulkan SDK's headers"
                                                   : "none (no Vulkan)");
        if (tree.have_vulkan)
        {
            headers.include_dirs.Push(MakeText(results.vulkan_headers));
        }
        results.libraries.Push(vse::Move(headers));
    }
    ProbePrograms(tree, host, &results);

    // The feature defines (and the targets the CMake files set them on).
    AddDefine(&results, tree.have_vulkan ? "ENGINE_RHI_VULKAN_IN_BUILD=1" : "ENGINE_RHI_VULKAN_IN_BUILD=0", "rhi",
              false);
    if (tree.have_vulkan)
    {
        AddDefine(&results, "ENGINE_RHI_HAVE_VULKAN=1", "rhi_vulkan", true);
    }
    if (t.platform == Platform::Windows)
    {
        AddDefine(&results, "ENGINE_RHI_HAVE_DX12=1", "rhi_backends", false);
    }
    if (t.platform == Platform::Macos)
    {
        AddDefine(&results, "ENGINE_RHI_HAVE_METAL=1", "rhi_backends", false);
    }
    if (t.platform !=
        Platform::Windows)  // CMake names it on Linux and macOS (macOS has no PipeWire: 0, whatever headers are about)
    {
        AddDefine(&results,
                  t.platform == Platform::Linux && results.have_pipewire ? "ENGINE_AUDIO_HAVE_PIPEWIRE=1"
                                                                         : "ENGINE_AUDIO_HAVE_PIPEWIRE=0",
                  "audio", false);
    }
    AddDefine(&results, "ASSET_MINT_HAVE_LUAJIT=1", "asset_mint", false);  // LuaJIT is built on every platform

    // What is required and missing stops the configure, all of it named at once.
    Text missing = MakeText("");
    for (const LibraryProbe& probe : results.libraries)
    {
        if (probe.required && !probe.found)
        {
            missing.Append("\n  ");
            missing.Append(probe.name);
            missing.Append(": ");
            missing.Append(probe.note);
        }
    }
    for (const ProgramProbe& program : results.programs)
    {
        if (program.required && program.path.Length() == 0)
        {
            missing.Append("\n  ");
            missing.Append(program.name);
            missing.Append(": not found (");
            missing.Append(program.note);
            missing.Append(")");
        }
    }
    if (missing.Length() > 0)
    {
        *error = MakeText("missing what the build needs (BUILD.md lists the packages):");
        error->Append(missing);
        return false;
    }
    *out = vse::Move(results);
    return true;
}

void DescribeProbes(const ProbeResults& results, Text* out)
{
    vse::StringBuilder<vse::HeapAllocator> b(vse::HeapAllocator::Default());
    for (const LibraryProbe& probe : results.libraries)
    {
        b.Append("library:       ").Append(probe.name);
        if (probe.found)
        {
            if (probe.version.Length() > 0)
            {
                b.Append(' ').Append(probe.version);
            }
            b.Append(" (").Append(probe.source).Append(")");
        }
        else
        {
            b.Append(": not found (").Append(probe.note).Append(")");
        }
        b.Append('\n');
    }
    for (const ProgramProbe& program : results.programs)
    {
        b.Append("program:       ").Append(program.name).Append(": ");
        if (program.path.Length() > 0)
        {
            b.Append(program.path);
            if (program.version.Length() > 0)
            {
                b.Append(" (").Append(program.version).Append(')');
            }
        }
        else
        {
            b.Append("not found");
        }
        if (program.note.Length() > 0 && (program.path.Length() == 0 || program.version.Length() > 0))
        {
            b.Append(" - ").Append(program.note);
        }
        b.Append('\n');
    }
    for (const FeatureDefine& d : results.defines)
    {
        b.Append("define:        ")
            .Append(d.define)
            .Append(" (")
            .Append(d.target)
            .Append(d.exported ? ", exported)\n" : ")\n");
    }
    out->Append(b.View());
}

}  // namespace vsebuild
