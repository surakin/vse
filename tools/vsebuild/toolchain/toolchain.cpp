#include "toolchain/toolchain.h"

#include "containers/array.h"
#include "lang/initializer_list.h"
#include "string/string.h"

namespace vsebuild
{
namespace
{

using vse::StringView;
using vse::usize;

// Appends to the error and returns false, so a failing step reads `return Fail(error, ...)`.
bool Fail(Text* error, StringView a, StringView b = StringView(), StringView c = StringView(),
          StringView d = StringView(), StringView e = StringView())
{
    error->Clear();
    error->Append(a);
    error->Append(b);
    error->Append(c);
    error->Append(d);
    error->Append(e);
    return false;
}

StringView FirstLine(StringView text)
{
    usize end = 0;
    while (end < text.Length() && text[end] != '\n' && text[end] != '\r')
    {
        ++end;
    }
    usize start = 0;
    while (start < end && (text[start] == ' ' || text[start] == '\t'))
    {
        ++start;
    }
    while (end > start && (text[end - 1] == ' ' || text[end - 1] == '\t'))
    {
        --end;
    }
    return text.Substring(start, end - start);
}

Text Lower(StringView text)
{
    Text out = MakeText("");
    for (usize i = 0; i < text.Length(); ++i)
    {
        const char c = text[i];
        out.Append(c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c);
    }
    return out;
}

StringView DirectoryOfPath(StringView path)
{
    const usize slash = path.LastIndexOf('/');
    return slash == path.Length() ? StringView() : path.Substring(0, slash);
}

// Runs a program with up to a few arguments; true when it started and exited with 0.
bool RunTool(DiscoveryHost* host, StringView program, vse::InitializerList<StringView> arguments, RunResult* result)
{
    List<StringView> list;
    for (const StringView& argument : arguments)
    {
        list.Push(argument);
    }
    return host->Run(program, vse::Span<const StringView>(list.Data(), list.Size()), 0, result) && result->started &&
           result->exit_code == 0;
}

// The version after `marker` in a program's output (`clang version 23.1.5`).
bool VersionAfter(StringView output, StringView marker, Version* out)
{
    const usize at = output.Find(marker);
    return at != output.Length() && ParseVersion(output.Substring(at + marker.Length()), out);
}

// The first `N.N.N` in a text, whatever words surround it (cl's banner is translated: `Version 19.51.36231`,
// `version 19.51.36231 pour x64`, `19.51.36231 版`).
bool FindDottedVersion(StringView text, Version* out)
{
    for (usize i = 0; i < text.Length(); ++i)
    {
        if (text[i] < '0' || text[i] > '9' || (i > 0 && text[i - 1] >= '0' && text[i - 1] <= '9'))
        {
            continue;
        }
        usize j = i;
        int dots = 0;
        while (j < text.Length() && ((text[j] >= '0' && text[j] <= '9') || (text[j] == '.' && j + 1 < text.Length() &&
                                                                            text[j + 1] >= '0' && text[j + 1] <= '9')))
        {
            dots += text[j] == '.' ? 1 : 0;
            ++j;
        }
        if (dots >= 2)
        {
            return ParseVersion(text.Substring(i, j - i), out);
        }
    }
    return false;
}

Text VersionText(const Version& v)
{
    vse::StringBuilder<vse::HeapAllocator> b(vse::HeapAllocator::Default());
    b.AppendUInt(v.major).Append('.').AppendUInt(v.minor).Append('.').AppendUInt(v.patch);
    return MakeText(b.View());
}

bool CheckMinimum(const Toolchain& t, Text* error)
{
    const Version minimum = MinimumVersion(t.family);
    if (CompareVersion(t.version, minimum) >= 0)
    {
        return true;
    }
    const Text found = VersionText(t.version);
    const Text needed = VersionText(minimum);
    error->Clear();
    error->Append(CompilerFamilyName(t.family));
    error->Append(" ");
    error->Append(found);
    error->Append(" (");
    error->Append(t.cxx);
    error->Append(") is too old: the engine needs ");
    error->Append(needed);
    error->Append(" or newer (BUILD.md)");
    return false;
}

// --- Linux ----------------------------------------------------------------------------------------------------------

// The compiler's family and version from its `--version` (and GCC's `-dumpfullversion`, which `--version` words by
// distribution).
bool IdentifyCompiler(DiscoveryHost* host, Toolchain* t, Text* error)
{
    RunResult result;
    if (!RunTool(host, t->cxx, {"--version"}, &result))
    {
        return Fail(error, "cannot run ", t->cxx, " --version");
    }
    const StringView output = result.output.View();
    if (output.Contains("Apple clang version"))
    {
        t->family = CompilerFamily::AppleClang;
        if (!VersionAfter(output, "Apple clang version ", &t->version))
        {
            return Fail(error, "cannot read the version of ", t->cxx, " from: ", FirstLine(output));
        }
        return true;
    }
    if (output.Contains("clang version"))
    {
        t->family = CompilerFamily::Clang;
        if (!VersionAfter(output, "clang version ", &t->version))
        {
            return Fail(error, "cannot read the version of ", t->cxx, " from: ", FirstLine(output));
        }
        return true;
    }
    if (output.Contains("Free Software Foundation") || output.Contains("(GCC)"))
    {
        t->family = CompilerFamily::Gcc;
        RunResult full;
        if (!RunTool(host, t->cxx, {"-dumpfullversion"}, &full) || !ParseVersion(FirstLine(full.output), &t->version))
        {
            return Fail(error, "cannot read the version of ", t->cxx, " (-dumpfullversion)");
        }
        return true;
    }
    return Fail(error, t->cxx, " is neither Clang nor GCC (its --version says: ", FirstLine(output), ")");
}

// A program named in the environment (`CXX=clang++-23`): an absolute path as it is, a bare name looked up in PATH. A
// relative path is refused: the tree would depend on the directory configure ran from.
bool ResolveProgram(DiscoveryHost* host, StringView value, Text* out)
{
    if (value.IndexOf('/') != value.Length())
    {
        *out = MakeText(value);
        return value[0] == '/' && host->FileExists(value);
    }
    return FindInPath(*host, value, out);
}

bool DiscoverLinux(const ToolchainRequest& request, DiscoveryHost* host, Toolchain* t, Text* error)
{
    if (request.arch != Arch::X64)
    {
        return Fail(error, "Linux builds for x64 only (arm64 Linux is not a supported target)");
    }
    Text cxx_env = MakeText("");
    Text cc_env = MakeText("");
    const bool from_environment = !request.family_given && host->GetEnvironment("CXX", &cxx_env);
    if (from_environment)
    {
        // CMake's rule: CXX (and CC) name the compilers when set.
        if (!ResolveProgram(host, cxx_env, &t->cxx))
        {
            return Fail(error, "CXX names ", cxx_env, ", which is not there (give an absolute path or a name on PATH)");
        }
        if (!IdentifyCompiler(host, t, error))
        {
            return false;
        }
        if (host->GetEnvironment("CC", &cc_env))
        {
            if (!ResolveProgram(host, cc_env, &t->cc))
            {
                return Fail(error, "CC names ", cc_env,
                            ", which is not there (give an absolute path or a name on PATH)");
            }
        }
        else
        {
            // The C compiler beside the C++ one (clang++ -> clang, g++ -> gcc).
            const StringView c_name = t->family == CompilerFamily::Gcc ? StringView("gcc") : StringView("clang");
            Text beside = JoinPath(DirectoryOfPath(t->cxx), c_name);
            if (!host->FileExists(beside) && !FindInPath(*host, c_name, &beside))
            {
                return Fail(error, "CXX names ", t->cxx, " but no ", c_name, " is beside it or on PATH; set CC");
            }
            t->cc = vse::Move(beside);
        }
    }
    else
    {
        const bool want_clang = !request.family_given || request.family == CompilerFamily::Clang;
        const bool want_gcc = !request.family_given || request.family == CompilerFamily::Gcc;
        Text cxx = MakeText("");
        Text cc = MakeText("");
        if (want_clang && FindInPath(*host, "clang++", &cxx) && FindInPath(*host, "clang", &cc))
        {
            t->family = CompilerFamily::Clang;
        }
        else if (want_gcc && FindInPath(*host, "g++", &cxx) && FindInPath(*host, "gcc", &cc))
        {
            t->family = CompilerFamily::Gcc;
        }
        else if (request.family_given)
        {
            return Fail(error, request.family == CompilerFamily::Gcc ? "no g++ and gcc on PATH (install gcc)"
                                                                     : "no clang++ and clang on PATH (install clang)");
        }
        else
        {
            return Fail(error, "no C++ compiler on PATH: neither clang++ with clang nor g++ with gcc (install clang, "
                               "BUILD.md)");
        }
        t->cxx = vse::Move(cxx);
        t->cc = vse::Move(cc);
        if (!IdentifyCompiler(host, t, error))
        {
            return false;
        }
        if (request.family_given && t->family != request.family)
        {
            return Fail(error, t->cxx, " is ", CompilerFamilyName(t->family), ", not ",
                        CompilerFamilyName(request.family));
        }
    }
    if (t->family != CompilerFamily::Clang && t->family != CompilerFamily::Gcc)
    {
        return Fail(error, t->cxx, " is ", CompilerFamilyName(t->family), ": Linux builds with Clang or GCC");
    }
    // The archiver CMake picks: LLVM's beside Clang (else on PATH), the system's ar for GCC and as the fallback.
    Text ar = MakeText("");
    if (t->family == CompilerFamily::Clang)
    {
        Text beside = JoinPath(DirectoryOfPath(t->cxx), "llvm-ar");
        if (host->FileExists(beside))
        {
            ar = vse::Move(beside);
        }
        else
        {
            FindInPath(*host, "llvm-ar", &ar);
        }
    }
    if (ar.Length() == 0 && !FindInPath(*host, "ar", &ar))
    {
        return Fail(error, "no archiver: neither llvm-ar nor ar is on PATH (install binutils)");
    }
    t->archiver = vse::Move(ar);
    t->linker = MakeText(t->cxx);  // programs and shared libraries link through the compiler driver
    return CheckMinimum(*t, error);
}

// --- macOS ----------------------------------------------------------------------------------------------------------

bool Xcrun(DiscoveryHost* host, vse::InitializerList<StringView> arguments, Text* out)
{
    // What xcrun's answer depends on besides itself, asked so the configure cache sees a change: the developer
    // directory chosen by the environment or by `xcode-select -s`, and the SDK the environment names.
    Text ignored = MakeText("");
    host->GetEnvironment("DEVELOPER_DIR", &ignored);
    host->GetEnvironment("SDKROOT", &ignored);
    host->FileStamp("/var/db/xcode_select_link", &ignored);
    RunResult result;
    if (!RunTool(host, "/usr/bin/xcrun", arguments, &result))
    {
        return false;
    }
    *out = MakeText(FirstLine(result.output));
    return out->Length() > 0;
}

bool DiscoverMacos(const ToolchainRequest& request, DiscoveryHost* host, Toolchain* t, Text* error)
{
    if (request.family_given && request.family != CompilerFamily::AppleClang)
    {
        return Fail(error, "macOS builds with Apple clang from the Command Line Tools only");
    }
    // Through xcrun, so a MacPorts or Homebrew clang first on PATH is never picked up by accident.
    if (!Xcrun(host, {"--find", "clang++"}, &t->cxx) || !Xcrun(host, {"--find", "clang"}, &t->cc) ||
        !host->FileExists(t->cxx) || !host->FileExists(t->cc))
    {
        return Fail(error, "no Apple clang found through xcrun: install the Command Line Tools with "
                           "xcode-select --install");
    }
    if (!IdentifyCompiler(host, t, error))
    {
        return false;
    }
    if (t->family != CompilerFamily::AppleClang)
    {
        return Fail(error, t->cxx, " (from xcrun) is not Apple clang");
    }
    if (!Xcrun(host, {"--show-sdk-path"}, &t->sysroot) || !host->DirectoryExists(t->sysroot))
    {
        return Fail(error, "xcrun --show-sdk-path names no SDK: reinstall the Command Line Tools");
    }
    if (!Xcrun(host, {"--find", "ar"}, &t->archiver) && !FindInPath(*host, "ar", &t->archiver))
    {
        return Fail(error, "no ar found through xcrun or on PATH");
    }
    if (!Xcrun(host, {"--find", "dsymutil"}, &t->dsymutil))
    {
        t->dsymutil.Clear();
        t->notes.Push(MakeText("dsymutil not found (xcode-select --install): no dSYMs, so stack traces name functions "
                               "without file and line"));
    }
    t->linker = MakeText(t->cxx);
    const StringView arch = request.arch == Arch::Arm64 ? StringView("arm64") : StringView("x86_64");
    for (List<Text>* flags : {&t->compile_flags, &t->link_flags})
    {
        flags->Push(MakeText("-arch"));
        flags->Push(MakeText(arch));
        flags->Push(MakeText("-isysroot"));  // CMake's order: the SDK, then the deployment target
        flags->Push(MakeText(t->sysroot));
        flags->Push(MakeText("-mmacosx-version-min=13.3"));  // the presets' deployment target
    }
    // arm64 runs on Apple silicon only; an Intel Mac builds it compile-only. x86-64 runs everywhere (Rosetta 2).
    t->can_run = request.arch == Arch::X64 || host->HostRunsArm64();
    return CheckMinimum(*t, error);
}

// --- Windows --------------------------------------------------------------------------------------------------------

// An override: the request's value, else the environment variable of the same name.
Text Override(DiscoveryHost* host, StringView given, StringView variable)
{
    if (given.Length() > 0)
    {
        return NormalizePath(given);
    }
    Text value = MakeText("");
    if (host->GetEnvironment(variable, &value))
    {
        return NormalizePath(value);
    }
    return MakeText("");
}

// A Developer Command Prompt's INCLUDE and LIB come after the directories passed on the command line, so a prompt for
// another MSVC or SDK would add a second set of headers and libraries behind ours: stop, unless an override chose the
// mix.
bool CheckPrompt(DiscoveryHost* host, StringView variable, StringView what, StringView found, bool overridden,
                 Toolchain* t, Text* error)
{
    Text value = MakeText("");
    if (!host->GetEnvironment(variable, &value))
    {
        return true;
    }
    const Text prompt = NormalizePath(value);
    if (Lower(prompt) == Lower(found).View())
    {
        return true;
    }
    if (overridden)
    {
        Text note = MakeText("this shell's Developer Command Prompt names ");
        note.Append(what);
        note.Append(" ");
        note.Append(prompt);
        note.Append(", but the override selects ");
        note.Append(found);
        note.Append("; the prompt's INCLUDE and LIB stay behind the override's directories");
        t->notes.Push(vse::Move(note));
        return true;
    }
    error->Clear();
    error->Append("this shell's Developer Command Prompt names ");
    error->Append(what);
    error->Append(" ");
    error->Append(prompt);
    error->Append(", but the build found ");
    error->Append(found);
    error->Append(". Configure from a plain shell, or set ENGINE_VS_INSTALL_DIR / ENGINE_WINDOWS_SDK_DIR / "
                  "ENGINE_WINDOWS_SDK_VERSION to what you mean");
    return false;
}

bool FindNewestVersionDirectory(DiscoveryHost* host, StringView parent, StringView prefix,
                                vse::InitializerList<StringView> required_files, Text* out)
{
    List<Text> names;
    if (!host->ListDirectory(parent, &names))
    {
        return false;
    }
    out->Clear();
    for (const Text& name : names)
    {
        if (!name.View().StartsWith(prefix))
        {
            continue;
        }
        bool complete = true;
        for (const StringView& file : required_files)
        {
            Text path = JoinPath(JoinPath(parent, name), file);
            complete = complete && host->FileExists(path);
        }
        if (complete && (out->Length() == 0 || CompareDottedVersions(name, *out) > 0))
        {
            *out = MakeText(name);
        }
    }
    return out->Length() > 0;
}

bool DiscoverLlvm(const ToolchainRequest& request, DiscoveryHost* host, StringView vs_dir, Toolchain* t, Text* error)
{
    Text llvm = Override(host, request.llvm_dir, "ENGINE_LLVM_DIR");
    Text searched = MakeText("");
    if (llvm.Length() == 0)
    {
        // Visual Studio's own LLVM, then the LLVM installer's registry key, then %ProgramFiles%/LLVM (where winget's
        // LLVM.LLVM goes, with no registry key and not on PATH).
        List<Text> candidates;
        candidates.Push(JoinPath(vs_dir, "VC/Tools/Llvm/x64"));
        Text registry = MakeText("");
        if (host->ReadRegistry("HKLM\\SOFTWARE\\LLVM\\LLVM", "", &registry) && registry.Length() > 0)
        {
            candidates.Push(NormalizePath(registry));
        }
        Text program_files = MakeText("");
        if (!host->GetEnvironment("ProgramFiles", &program_files))
        {
            program_files = MakeText("C:/Program Files");
        }
        candidates.Push(JoinPath(NormalizePath(program_files), "LLVM"));
        for (const Text& candidate : candidates)
        {
            const Text clang_cl = JoinPath(candidate, "bin/clang-cl.exe");
            if (searched.Length() > 0)
            {
                searched.Append(", ");
            }
            searched.Append(clang_cl);
            if (host->FileExists(clang_cl) && host->FileExists(View(JoinPath(candidate, "bin/lld-link.exe"))))
            {
                llvm = MakeText(candidate);
                break;
            }
        }
    }
    else
    {
        searched = JoinPath(llvm, "bin/clang-cl.exe");
    }
    if (llvm.Length() == 0 || !host->FileExists(View(JoinPath(llvm, "bin/clang-cl.exe"))))
    {
        return Fail(error, "no clang-cl found (looked for ", searched,
                    "). Install LLVM (BUILD.md: winget install --id LLVM.LLVM -e) or set ENGINE_LLVM_DIR");
    }
    // Native unsigned __int128 division calls compiler-rt's builtins, which clang-cl does not link against the MSVC
    // runtime: the library of the newest lib/clang/<major> (compared as numbers, so 23 beats 9).
    Text clang_versions = JoinPath(llvm, "lib/clang");
    Text newest = MakeText("");
    if (!FindNewestVersionDirectory(host, clang_versions, "", {"lib/windows/clang_rt.builtins-x86_64.lib"}, &newest))
    {
        return Fail(error, "LLVM at ", llvm,
                    " has no lib/clang/<version>/lib/windows/clang_rt.builtins-x86_64.lib (needed for __int128 "
                    "division)");
    }
    t->link_libraries.Push(JoinPath(JoinPath(clang_versions, newest), "lib/windows/clang_rt.builtins-x86_64.lib"));
    t->cxx = JoinPath(llvm, "bin/clang-cl.exe");
    t->cc = MakeText(t->cxx);
    t->linker = JoinPath(llvm, "bin/lld-link.exe");
    t->archiver = JoinPath(llvm, "bin/llvm-lib.exe");
    t->llvm_dir = vse::Move(llvm);
    RunResult result;
    if (!RunTool(host, t->cxx, {"--version"}, &result) || !VersionAfter(result.output, "clang version ", &t->version))
    {
        return Fail(error, "cannot read the version of ", t->cxx, " (--version)");
    }
    return true;
}

bool DiscoverWindows(const ToolchainRequest& request, DiscoveryHost* host, Toolchain* t, Text* error)
{
    if (request.arch != Arch::X64)
    {
        return Fail(error, "Windows builds for x64 only");
    }
    if (request.family_given && request.family != CompilerFamily::Msvc && request.family != CompilerFamily::ClangCl)
    {
        return Fail(error, "Windows builds with MSVC or clang-cl");
    }
    const CompilerFamily family = request.family_given ? request.family : CompilerFamily::Msvc;

    // Visual Studio and MSVC.
    Text vs_dir = Override(host, request.vs_install_dir, "ENGINE_VS_INSTALL_DIR");
    const bool vs_overridden = vs_dir.Length() > 0;
    if (!vs_overridden)
    {
        Text program_files = MakeText("");
        if (!host->GetEnvironment("ProgramFiles(x86)", &program_files))
        {
            program_files = MakeText("C:/Program Files (x86)");
        }
        const Text vswhere = JoinPath(NormalizePath(program_files), "Microsoft Visual Studio/Installer/vswhere.exe");
        if (!host->FileExists(vswhere))
        {
            return Fail(
                error, "no Visual Studio found: ", vswhere,
                " does not exist. Install the Visual Studio Build Tools (BUILD.md) or set ENGINE_VS_INSTALL_DIR");
        }
        // vswhere's answer changes when an instance is installed or removed: its instance directory is asked, so the
        // configure cache sees that.
        Text program_data = MakeText("C:/ProgramData");
        Text instances_stamp = MakeText("");
        host->GetEnvironment("ProgramData", &program_data);
        host->FileStamp(View(JoinPath(View(NormalizePath(program_data)), "Microsoft/VisualStudio/Packages/_Instances")),
                        &instances_stamp);
        RunResult result;
        if (!RunTool(host, vswhere,
                     {"-latest", "-products", "*", "-requires", "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
                      "-property", "installationPath", "-utf8"},
                     &result) ||
            FirstLine(result.output).Length() == 0)
        {
            return Fail(error, "vswhere (", vswhere,
                        ") found no Visual Studio with the C++ x64 tools (component "
                        "Microsoft.VisualStudio.Component.VC.Tools.x86.x64). Install the C++ build tools workload "
                        "(BUILD.md) or set ENGINE_VS_INSTALL_DIR");
        }
        vs_dir = NormalizePath(FirstLine(result.output));
    }
    const Text version_file = JoinPath(vs_dir, "VC/Auxiliary/Build/Microsoft.VCToolsVersion.default.txt");
    Text version_text = MakeText("");
    if (!host->ReadTextFile(version_file, &version_text) || FirstLine(version_text).Length() == 0)
    {
        return Fail(error, "Visual Studio at ", vs_dir, " has no ", version_file, ": it lacks the C++ tools");
    }
    const Text msvc_version = MakeText(FirstLine(version_text));
    t->msvc_dir = JoinPath(JoinPath(vs_dir, "VC/Tools/MSVC"), msvc_version);
    const Text msvc_bin = JoinPath(t->msvc_dir, "bin/Hostx64/x64");
    for (const StringView tool : {StringView("cl.exe"), StringView("link.exe"), StringView("lib.exe")})
    {
        if (!host->FileExists(View(JoinPath(msvc_bin, tool))))
        {
            return Fail(error, "MSVC ", msvc_version, ": ", View(JoinPath(msvc_bin, tool)), " not found");
        }
    }

    // The Windows SDK.
    Text sdk_dir = Override(host, request.windows_sdk_dir, "ENGINE_WINDOWS_SDK_DIR");
    Text sdk_version = Override(host, request.windows_sdk_version, "ENGINE_WINDOWS_SDK_VERSION");
    const bool sdk_overridden = sdk_dir.Length() > 0 || sdk_version.Length() > 0;
    if (sdk_dir.Length() == 0)
    {
        Text registry = MakeText("");
        if (!host->ReadRegistry("HKLM\\SOFTWARE\\Microsoft\\Windows Kits\\Installed Roots", "KitsRoot10", &registry) ||
            !host->DirectoryExists(View(JoinPath(NormalizePath(registry), "Include"))))
        {
            return Fail(error, "no Windows SDK found: the registry value HKLM\\SOFTWARE\\Microsoft\\Windows Kits\\"
                               "Installed Roots\\KitsRoot10 is missing or names no Include directory. Install a "
                               "Windows SDK (BUILD.md) or set ENGINE_WINDOWS_SDK_DIR");
        }
        sdk_dir = NormalizePath(registry);
    }
    if (sdk_version.Length() == 0)
    {
        // The newest version with both the headers and the libraries (an SDK can be half removed).
        List<Text> names;
        host->ListDirectory(View(JoinPath(sdk_dir, "Include")), &names);
        for (const Text& name : names)
        {
            const Text include = JoinPath(JoinPath(JoinPath(sdk_dir, "Include"), name), "um/windows.h");
            const Text lib = JoinPath(JoinPath(JoinPath(sdk_dir, "Lib"), name), "um/x64/kernel32.lib");
            if (name.View().StartsWith("10.") && host->FileExists(include) && host->FileExists(lib) &&
                (sdk_version.Length() == 0 || CompareDottedVersions(name, sdk_version) > 0))
            {
                sdk_version = MakeText(name);
            }
        }
    }
    if (sdk_version.Length() == 0)
    {
        return Fail(error, "the Windows SDK at ", sdk_dir,
                    " has no version with Include/<v>/um/windows.h and Lib/<v>/um/x64/kernel32.lib");
    }
    const Text sdk_bin = JoinPath(JoinPath(JoinPath(sdk_dir, "bin"), sdk_version), "x64");
    for (const StringView tool : {StringView("rc.exe"), StringView("mt.exe")})
    {
        if (!host->FileExists(View(JoinPath(sdk_bin, tool))))
        {
            return Fail(error, "Windows SDK ", sdk_version, ": ", View(JoinPath(sdk_bin, tool)), " not found");
        }
    }
    if (!CheckPrompt(host, "VCToolsInstallDir", "MSVC", t->msvc_dir, vs_overridden, t, error) ||
        !CheckPrompt(host, "WindowsSdkDir", "the Windows SDK at", sdk_dir, sdk_overridden, t, error) ||
        !CheckPrompt(host, "WindowsSDKVersion", "Windows SDK version", sdk_version, sdk_overridden, t, error))
    {
        return false;
    }

    // The compiler.
    if (family == CompilerFamily::Msvc)
    {
        t->cxx = JoinPath(msvc_bin, "cl.exe");
        t->cc = MakeText(t->cxx);
        t->linker = JoinPath(msvc_bin, "link.exe");
        t->archiver = JoinPath(msvc_bin, "lib.exe");
        RunResult result;
        // cl prints its banner (`... Compiler Version 19.51.36231 for x64`, translated with a language pack) on
        // standard error; with no input it exits nonzero, so only the banner counts.
        if (!host->Run(t->cxx, vse::Span<const StringView>(), 0, &result) || !result.started ||
            !FindDottedVersion(result.output, &t->version))
        {
            return Fail(error, "cannot read the version of ", t->cxx, " (its banner)");
        }
    }
    else if (!DiscoverLlvm(request, host, vs_dir, t, error))
    {
        return false;
    }
    t->family = family;

    // Include and library directories, as flags: system headers for the compiler (no warnings from them), never read
    // from INCLUDE and LIB.
    const Text include_root = JoinPath(JoinPath(sdk_dir, "Include"), sdk_version);
    const Text lib_root = JoinPath(JoinPath(sdk_dir, "Lib"), sdk_version);
    List<Text> includes;
    includes.Push(JoinPath(t->msvc_dir, "include"));
    for (const StringView part : {StringView("ucrt"), StringView("um"), StringView("shared"), StringView("winrt")})
    {
        includes.Push(JoinPath(include_root, part));
    }
    const StringView include_flag = family == CompilerFamily::Msvc ? StringView("/external:I") : StringView("/imsvc");
    for (const Text& dir : includes)
    {
        Text flag = MakeText(include_flag);
        flag.Append(dir);
        t->compile_flags.Push(vse::Move(flag));
        Text rc = MakeText("/I");
        rc.Append(dir);
        t->resource_flags.Push(vse::Move(rc));
    }
    if (family == CompilerFamily::Msvc)
    {
        t->compile_flags.Push(MakeText("/external:W0"));
    }
    List<Text> libs;
    libs.Push(JoinPath(t->msvc_dir, "lib/x64"));
    libs.Push(JoinPath(lib_root, "ucrt/x64"));
    libs.Push(JoinPath(lib_root, "um/x64"));
    for (const Text& dir : libs)
    {
        Text flag = MakeText("/LIBPATH:");
        flag.Append(dir);
        t->link_flags.Push(vse::Move(flag));
    }
    t->resource_compiler = JoinPath(sdk_bin, "rc.exe");
    t->manifest_tool = JoinPath(sdk_bin, "mt.exe");
    t->runtime_dirs.Push(MakeText(msvc_bin));  // the AddressSanitizer runtime DLL is beside cl.exe
    t->windows_sdk_dir = vse::Move(sdk_dir);
    t->windows_sdk_version = vse::Move(sdk_version);

    // The Vulkan SDK (optional: without it the tree builds Direct3D 12 only).
    Text vulkan = Override(host, request.vulkan_sdk, "ENGINE_VULKAN_SDK");
    if (vulkan.Length() == 0)
    {
        vulkan = Override(host, "", "VULKAN_SDK");
    }
    if (vulkan.Length() == 0)
    {
        Text newest = MakeText("");
        if (FindNewestVersionDirectory(host, "C:/VulkanSDK", "", {"Include/vulkan/vulkan_core.h"}, &newest))
        {
            vulkan = JoinPath("C:/VulkanSDK", newest);
        }
    }
    if (vulkan.Length() > 0 && host->FileExists(View(JoinPath(vulkan, "Include/vulkan/vulkan_core.h"))))
    {
        t->vulkan_sdk = vse::Move(vulkan);
    }
    return CheckMinimum(*t, error);
}

}  // namespace

const char* CompilerFamilyName(CompilerFamily family)
{
    switch (family)
    {
    case CompilerFamily::Clang: return "clang";
    case CompilerFamily::Gcc: return "gcc";
    case CompilerFamily::AppleClang: return "apple-clang";
    case CompilerFamily::Msvc: return "msvc";
    case CompilerFamily::ClangCl: return "clang-cl";
    }
    return "unknown";
}

bool IsMsvcLike(CompilerFamily family)
{
    return family == CompilerFamily::Msvc || family == CompilerFamily::ClangCl;
}

const char* ArchName(Arch arch)
{
    return arch == Arch::Arm64 ? "arm64" : "x64";
}

bool ParseVersion(StringView text, Version* out)
{
    Version v;
    const vse::Array<vse::u32*, 3> parts = {&v.major, &v.minor, &v.patch};
    usize i = 0;
    for (usize part = 0; part < 3; ++part)
    {
        if (i >= text.Length() || text[i] < '0' || text[i] > '9')
        {
            if (part == 0)
            {
                return false;
            }
            break;
        }
        vse::u32 value = 0;
        while (i < text.Length() && text[i] >= '0' && text[i] <= '9')
        {
            value = value > 100000000u ? value : value * 10 + static_cast<vse::u32>(text[i] - '0');
            ++i;
        }
        *parts[part] = value;
        if (i < text.Length() && text[i] == '.')
        {
            ++i;
        }
        else
        {
            break;
        }
    }
    *out = v;
    return true;
}

int CompareVersion(const Version& a, const Version& b)
{
    if (a.major != b.major)
    {
        return a.major < b.major ? -1 : 1;
    }
    if (a.minor != b.minor)
    {
        return a.minor < b.minor ? -1 : 1;
    }
    if (a.patch != b.patch)
    {
        return a.patch < b.patch ? -1 : 1;
    }
    return 0;
}

int CompareDottedVersions(StringView a, StringView b)
{
    usize i = 0;
    usize j = 0;
    while (i < a.Length() || j < b.Length())
    {
        usize ei = i;
        while (ei < a.Length() && a[ei] != '.')
        {
            ++ei;
        }
        usize ej = j;
        while (ej < b.Length() && b[ej] != '.')
        {
            ++ej;
        }
        const StringView pa = a.Substring(i, ei - i);
        const StringView pb = b.Substring(j, ej - j);
        Version va;
        Version vb;
        const bool na = pa.Length() > 0 && ParseVersion(pa, &va) && pa.IndexOf('.') == pa.Length();
        const bool nb = pb.Length() > 0 && ParseVersion(pb, &vb) && pb.IndexOf('.') == pb.Length();
        // A missing part is the smallest; a number sorts before a text; two numbers compare by value.
        int c = 0;
        if (pa.Length() == 0 || pb.Length() == 0)
        {
            c = pa.Length() == pb.Length() ? 0 : (pa.Length() == 0 ? -1 : 1);
        }
        else if (na && nb)
        {
            c = va.major == vb.major ? 0 : (va.major < vb.major ? -1 : 1);
            if (c == 0 && pa.Length() != pb.Length())
            {
                c = pa.Compare(pb);  // equal values with other digits (007 and 7): any fixed order
            }
        }
        else if (na != nb)
        {
            c = na ? -1 : 1;
        }
        else
        {
            c = pa.Compare(pb);
        }
        if (c != 0)
        {
            return c < 0 ? -1 : 1;
        }
        i = ei < a.Length() ? ei + 1 : ei;
        j = ej < b.Length() ? ej + 1 : ej;
    }
    return 0;
}

Version MinimumVersion(CompilerFamily family)
{
    switch (family)
    {
    case CompilerFamily::Clang:
    case CompilerFamily::ClangCl: return Version{18, 0, 0};
    case CompilerFamily::Gcc: return Version{13, 0, 0};
    case CompilerFamily::AppleClang: return Version{17, 0, 0};
    case CompilerFamily::Msvc: return Version{19, 40, 0};
    }
    return Version{};
}

bool DiscoverToolchain(const ToolchainRequest& request, DiscoveryHost* host, Toolchain* out, Text* error)
{
    Toolchain t;
    t.platform = request.platform;
    t.arch = request.arch;
    if (request.platform != host->HostPlatform())
    {
        error->Clear();
        error->Clear();
        error->Append("cannot configure a ");
        error->Append(PlatformName(request.platform));
        error->Append(" configuration on this ");
        error->Append(PlatformName(host->HostPlatform()));
        error->Append(" machine: configure it on a ");
        error->Append(PlatformName(request.platform));
        error->Append(" machine (building for another system is not supported yet)");
        return false;
    }
    bool ok = false;
    switch (request.platform)
    {
    case Platform::Linux: ok = DiscoverLinux(request, host, &t, error); break;
    case Platform::Macos: ok = DiscoverMacos(request, host, &t, error); break;
    case Platform::Windows: ok = DiscoverWindows(request, host, &t, error); break;
    }
    if (ok)
    {
        *out = vse::Move(t);
    }
    return ok;
}

}  // namespace vsebuild
