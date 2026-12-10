#include "rules/commands.h"

#include "lang/initializer_list.h"
#include "string/string.h"

namespace vsebuild
{
namespace
{

using vse::StringView;
using vse::usize;

void Add(List<Text>* out, StringView arg)
{
    out->Push(MakeText(arg));
}

void AddAll(List<Text>* out, vse::InitializerList<StringView> args)
{
    for (const StringView a : args)
    {
        Add(out, a);
    }
}

void AddJoined(List<Text>* out, StringView a, StringView b)
{
    Text t = MakeText(a);
    t.Append(b);
    out->Push(vse::Move(t));
}

bool IsGnuLike(CompilerFamily family)
{
    return !IsMsvcLike(family);
}

bool IsCxxLike(Language language)
{
    return language == Language::Cxx || language == Language::ObjCxx;
}

bool IsObjC(Language language)
{
    return language == Language::ObjC || language == Language::ObjCxx;
}

// What the build type adds to a compile: The defaults per configuration (MSVC's /RTC1 removed, as the root does).
void BuildTypeCompileFlags(CompilerFamily family, BuildType type, List<Text>* out)
{
    if (IsMsvcLike(family))
    {
        switch (type)
        {
        case BuildType::Debug: AddAll(out, {"/Ob0", "/Od", "/MDd"}); break;
        case BuildType::Release: AddAll(out, {"/O2", "/Ob2", "/DNDEBUG", "/MD"}); break;
        case BuildType::RelWithDebInfo: AddAll(out, {"/O2", "/Ob1", "/DNDEBUG", "/MD"}); break;
        case BuildType::MinSizeRel: AddAll(out, {"/O1", "/Ob1", "/DNDEBUG", "/MD"}); break;
        }
        return;
    }
    switch (type)
    {
    case BuildType::Debug: Add(out, "-g"); break;
    case BuildType::Release: AddAll(out, {"-O3", "-DNDEBUG"}); break;
    case BuildType::RelWithDebInfo: AddAll(out, {"-O2", "-g", "-DNDEBUG"}); break;
    case BuildType::MinSizeRel: AddAll(out, {"-Os", "-DNDEBUG"}); break;
    }
}

bool HasDebugInfo(const Choices& choices)
{
    return choices.build_type == BuildType::Debug || choices.build_type == BuildType::RelWithDebInfo;
}

// The flavor's sanitizer options, or the target's own sanitizer (`sanitize`) whatever the flavor.
void FlavorFlags(CompilerFamily family, Flavor flavor, StringView sanitize, List<Text>* compile, List<Text>* link)
{
    Flavor effective = flavor;
    if (sanitize == StringView("address"))
    {
        effective = Flavor::Asan;
    }
    else if (sanitize == StringView("thread"))
    {
        effective = Flavor::Tsan;
    }
    SanitizerOptions(family, effective, compile, link);
}

void Append(List<Text>* out, const List<Text>& more)
{
    for (const Text& t : more)
    {
        out->Push(MakeText(t));
    }
}

// The toolchain's flags; a universal macOS target gets both processors (`-arch x86_64 -arch arm64`, as the
// OSX_ARCHITECTURES "x86_64;arm64") where the toolchain names the tree's one.
void AppendToolchainFlags(List<Text>* out, const List<Text>& flags, bool universal)
{
    for (usize i = 0; i < flags.Size(); ++i)
    {
        if (universal && flags[i].View() == StringView("-arch") && i + 1 < flags.Size())
        {
            Add(out, "-arch");
            Add(out, "x86_64");
            Add(out, "-arch");
            Add(out, "arm64");
            ++i;
        }
        else
        {
            out->Push(MakeText(flags[i].View()));
        }
    }
}

// A target's own options: the ones written with a dash are for every compiler but cl, the ones with a slash for cl only
// (a vendored library lists `-w /w`). clang-cl takes the dash ones except the two the build writes nothing for with the
// MSVC front end: position-independent code (there is none on Windows) and a C standard (`-std=gnu99`); a C++ standard
// (`-std=c++17`) becomes the form that front end takes (`/std:c++17`). Assembly takes no `-std=` either. An option may
// be written `c:<option>` or `cxx:<option>` to reach the sources of that language only (a library with C and C++
// files).
void AppendOptions(List<Text>* out, const List<Text>& options, CompilerFamily family, Language language)
{
    const bool cl = family == CompilerFamily::Msvc;
    for (const Text& item : options)
    {
        StringView o = item.View();
        bool wanted = true;
        // Prefixes, in any order: `c:` (C, Objective-C and assembly sources), `cxx:` (C++ and Objective-C++), `gcc:`
        // (GCC only), `notgcc:` (every other compiler).
        for (bool prefixed = true; prefixed;)
        {
            prefixed = false;
            if (o.StartsWith("c:") || o.StartsWith("cxx:"))
            {
                const bool c_only = o.StartsWith("c:");
                wanted = wanted && c_only != IsCxxLike(language);
                o = o.Substring(c_only ? 2 : 4);
                prefixed = true;
            }
            else if (o.StartsWith("gcc:") || o.StartsWith("notgcc:"))
            {
                const bool gcc_only = o.StartsWith("gcc:");
                wanted = wanted && gcc_only == (family == CompilerFamily::Gcc);
                o = o.Substring(gcc_only ? 4 : 7);
                prefixed = true;
            }
        }
        if (!wanted)
        {
            continue;
        }
        const bool slash = o.Length() > 0 && o[0] == '/';
        if (slash != cl)
        {
            continue;
        }
        if (language == Language::Asm && o.StartsWith("-std="))
        {
            continue;
        }
        if (family == CompilerFamily::ClangCl)
        {
            if (o == StringView("-fPIC"))
            {
                continue;
            }
            if (o.StartsWith("-std=c++"))
            {
                Text translated = MakeText("/std:");
                translated.Append(o.Substring(5));
                out->Push(vse::Move(translated));
                continue;
            }
            if (o.StartsWith("-std="))
            {
                continue;
            }
        }
        out->Push(MakeText(o));
    }
}

// Whether the target's own options name a C++ standard (the usual CXX_STANDARD on the target replaces the project's):
// the compile then leaves its default out. `-std=c++N` counts for every compiler but cl, `/std:c++N` for cl.
bool OwnCxxStandard(const List<Text>& options, CompilerFamily family)
{
    List<Text> mine;
    AppendOptions(&mine, options, family,
                  Language::Cxx);  // the prefixes and the family's spelling, as the compile reads them
    for (const Text& o : mine)
    {
        if (o.View().StartsWith("-std=c++") || o.View().StartsWith("/std:c++"))
        {
            return true;
        }
    }
    return false;
}

void GnuCompile(const Toolchain& tc, const Choices& choices, const CompileSpec& spec, List<Text>* out)
{
    const bool ours = spec.zone != Zone::Vendored;
    Add(out, spec.language == Language::C || spec.language == Language::ObjC || spec.language == Language::Asm
                 ? tc.cc.View()
                 : tc.cxx.View());
    for (const Text& d : spec.defines)
    {
        AddJoined(out, "-D", d);
    }
    for (const Text& i : spec.include_dirs)
    {
        AddJoined(out, "-I", i);
    }
    BuildTypeCompileFlags(tc.family, choices.build_type, out);
    if (choices.split_debug_info && tc.platform == Platform::Linux && !HasDebugInfo(choices))
    {
        Add(out, "-g");  // the release symbols of a split build (scripts/split-debug.sh takes them out of programs)
    }
    if (IsCxxLike(spec.language) && !OwnCxxStandard(spec.options, tc.family))
    {
        Add(out, "-std=c++20");
    }
    // macOS: the build writes a vendored C library's own standard (`-std=gnu99`) before the toolchain's `-arch` and SDK
    // flags.
    List<Text> own_options;
    AppendOptions(&own_options, spec.options, tc.family, spec.language);
    const bool standard_first = tc.platform == Platform::Macos;
    if (standard_first)
    {
        for (const Text& o : own_options)
        {
            if (o.View().StartsWith("-std="))
            {
                Add(out, o.View());
            }
        }
    }
    AppendToolchainFlags(out, tc.compile_flags, spec.universal);
    // A library that names the flags itself (the vendored ones) gets each once, where it wrote it.
    List<Text> own;
    Append(&own, own_options);
    AppendOptions(&own, spec.flavor_options, tc.family, spec.language);
    auto names = [&own](StringView flag)
    {
        for (const Text& o : own)
        {
            if (o.View() == flag)
            {
                return true;
            }
        }
        return false;
    };
    if (spec.pic && !names("-fPIC"))
    {
        Add(out, "-fPIC");
    }
    if (spec.hidden && spec.language != Language::Asm)
    {
        if (!names("-fvisibility=hidden"))
        {
            Add(out, "-fvisibility=hidden");
        }
        if (IsCxxLike(spec.language))
        {
            Add(out, "-fvisibility-inlines-hidden");
        }
    }
    if (ours)
    {
        AddAll(out, {"-Wall", "-Wextra", "-Werror", "-ffp-contract=off", "-fno-fast-math"});
    }
    if (spec.zone == Zone::Production)
    {
        if (IsCxxLike(
                spec.language))  // the build gives a C file (the generated Wayland protocol code) none of the three
        {
            AddAll(out, {"-fno-exceptions", "-fno-rtti", "-fno-stack-protector"});
        }
        if (tc.platform == Platform::Macos && IsCxxLike(spec.language))  // the build gives a C file none of them
        {
            Add(out, "-fasynchronous-unwind-tables");
        }
    }
    if (tc.platform == Platform::Macos && ours)
    {
        if (IsObjC(spec.language))
        {
            Add(out, "-fobjc-arc");
        }
        Add(out, "-D__ASSERT_MACROS_DEFINE_VERSIONS_WITHOUT_UNDERSCORES=0");
    }
    for (const Text& o : own_options)
    {
        if (!(standard_first && o.View().StartsWith("-std=")))  // written above
        {
            Add(out, o.View());
        }
    }
    List<Text> sanitizer_compile;
    List<Text> sanitizer_link;
    FlavorFlags(tc.family, spec.flavor, spec.sanitize, &sanitizer_compile, &sanitizer_link);
    Append(out, sanitizer_compile);
    AppendOptions(out, spec.flavor_options, tc.family, spec.language);
    AddAll(out, {"-MD", "-MT"});
    Add(out, spec.object);
    Add(out, "-MF");
    Add(out, spec.depfile);
    Add(out, "-o");
    Add(out, spec.object);
    Add(out, "-c");
    Add(out, spec.source);
}

void MsvcCompile(const Toolchain& tc, const Choices& choices, const CompileSpec& spec, List<Text>* out)
{
    const bool ours = spec.zone != Zone::Vendored;
    const bool clang_cl = tc.family == CompilerFamily::ClangCl;
    Add(out, spec.language == Language::C || spec.language == Language::Asm ? tc.cc.View() : tc.cxx.View());
    // `/TP` for C++, as the build writes it; a C file is C by its extension (the build gives it no /TC).
    Add(out, "/nologo");
    if (spec.language != Language::C)
    {
        Add(out, spec.language == Language::Asm ? "/TC" : "/TP");
    }
    AddAll(out, {"/DWIN32", "/D_WINDOWS"});
    for (const Text& d : spec.defines)
    {
        AddJoined(out, "/D", d);
    }
    for (const Text& i : spec.include_dirs)
    {
        AddJoined(out, "/I", i);
    }
    // In the usual order: the toolchain's system directories, the build type's flags, the standard, the runtime
    // library, then /FS (the usual /Zi /FS come after its runtime flag).
    Append(out, tc.compile_flags);
    Add(out, "/Zi");
    List<Text> build_type;
    BuildTypeCompileFlags(tc.family, choices.build_type, &build_type);
    // A target with an optimization level of its own (LuaJIT's /O2) drops the build type's /Od and /Ob0, as the
    // directory does, so cl does not warn that one overrides the other.
    bool own_optimization = false;
    for (const Text& o : spec.options)
    {
        own_optimization = own_optimization || o.View() == StringView("/O1") || o.View() == StringView("/O2") ||
                           o.View() == StringView("/Ox");
    }
    Text runtime = MakeText("");
    for (const Text& f : build_type)
    {
        if (f.View() == StringView("/MDd") || f.View() == StringView("/MD"))
        {
            runtime = MakeText(f.View());
        }
        else if (!(own_optimization && (f.View() == StringView("/Od") || f.View() == StringView("/Ob0"))))
        {
            Add(out, f.View());
        }
    }
    if (spec.language == Language::Cxx && !OwnCxxStandard(spec.options, tc.family))
    {
        Add(out, "/std:c++20");
    }
    if (runtime.Length() > 0)
    {
        Add(out, runtime.View());
    }
    Add(out, "/FS");
    if (ours)
    {
        Add(out, "/utf-8");
        if (!clang_cl && spec.language == Language::Cxx)
        {
            AddAll(out, {"/permissive-", "/Zc:__cplusplus", "/Zc:preprocessor"});
        }
        AddAll(out, {"/DNOMINMAX", "/DWIN32_LEAN_AND_MEAN", "/DUNICODE", "/D_UNICODE", "/D_CRT_SECURE_NO_WARNINGS"});
        AddAll(out, {"/W4", "/WX", "/wd4324"});
        if (clang_cl)
        {
            AddAll(out, {"/clang:-ffp-contract=off", "/clang:-fno-fast-math"});
        }
        else
        {
            Add(out, "/fp:precise");
        }
    }
    if (spec.zone == Zone::Production && spec.language == Language::Cxx)
    {
        AddAll(out, {"/EHs-c-", "/GR-", "/GS-", "/D_HAS_EXCEPTIONS=0"});  // C++ only, as the build gives them
    }
    AppendOptions(out, spec.options, tc.family, spec.language);
    List<Text> sanitizer_compile;
    List<Text> sanitizer_link;
    FlavorFlags(tc.family, spec.flavor, spec.sanitize, &sanitizer_compile, &sanitizer_link);
    Append(out, sanitizer_compile);
    if (spec.zone != Zone::Production && spec.language == Language::Cxx)
    {
        // C++ only: exception handling means nothing to a C file, and the build gives it none. After the sanitizer,
        // where the usual /EHsc lands (Catch2's interface options follow a target's own).
        Add(out, "/EHsc");
    }
    AppendOptions(out, spec.flavor_options, tc.family, spec.language);
    Add(out, "/showIncludes");
    AddJoined(out, "/Fo", spec.object);
    Text pdb = MakeText(spec.object);
    pdb.Append(".pdb");
    AddJoined(out, "/Fd", pdb);
    Add(out, "/c");
    Add(out, spec.source);
}

// One argument quoted as the Microsoft C runtime reads it back (CommandLineToArgvW): backslashes are literal except
// before a quote, where 2n backslashes and a quote stand for n backslashes and the end of the argument, so the
// backslashes before an escaped quote and before the closing quote are doubled.
void AppendWindowsQuoted(StringView a, Text* out)
{
    out->Append('"');
    usize backslashes = 0;
    for (usize k = 0; k < a.Length(); ++k)
    {
        if (a[k] == '\\')
        {
            ++backslashes;
            continue;
        }
        const usize repeat = a[k] == '"' ? 2 * backslashes + 1 : backslashes;
        for (usize r = 0; r < repeat; ++r)
        {
            out->Append('\\');
        }
        backslashes = 0;
        out->Append(a[k]);
    }
    for (usize r = 0; r < 2 * backslashes; ++r)
    {
        out->Append('\\');
    }
    out->Append('"');
}

bool IsWhole(const LinkSpec& spec, const Text& library)
{
    for (const Text& w : spec.whole_libraries)
    {
        if (w.View() == library.View())
        {
            return true;
        }
    }
    return false;
}

// The static libraries of a GNU-like link: those named whole stand in runs between push-state and pop-state (macOS:
// force_load for each), as the WHOLE_ARCHIVE link feature writes them.
void GnuLibraries(const Toolchain& tc, const LinkSpec& spec, List<Text>* out)
{
    bool open = false;
    for (const Text& l : spec.libraries)
    {
        const bool whole = IsWhole(spec, l);
        if (tc.platform == Platform::Macos)
        {
            if (whole)
            {
                AddJoined(out, "-Wl,-force_load,", l);
                continue;
            }
        }
        else if (whole != open)
        {
            if (whole)
            {
                AddAll(out, {"-Xlinker", "--push-state", "-Xlinker", "--whole-archive"});
            }
            else
            {
                AddAll(out, {"-Xlinker", "--pop-state"});
            }
            open = whole;
        }
        Add(out, l);
    }
    if (open)
    {
        AddAll(out, {"-Xlinker", "--pop-state"});
    }
}

}  // namespace

void CompileCommand(const Toolchain& toolchain, const Choices& choices, const CompileSpec& spec, List<Text>* out,
                    DepsKind* deps)
{
    out->Clear();
    if (IsGnuLike(toolchain.family))
    {
        GnuCompile(toolchain, choices, spec, out);
        *deps = DepsKind::Depfile;
    }
    else
    {
        MsvcCompile(toolchain, choices, spec, out);
        *deps = DepsKind::ShowIncludes;
    }
}

void ArchiveCommand(const Toolchain& toolchain, const List<Text>& objects, StringView output, List<Text>* out)
{
    out->Clear();
    Add(out, toolchain.archiver);
    if (IsMsvcLike(toolchain.family))
    {
        Add(out, "/nologo");
        AddJoined(out, "/OUT:", output);
    }
    else
    {
        Add(out, "qcs");
        Add(out, output);
    }
    Append(out, objects);
}

void LinkCommand(const Toolchain& toolchain, const Choices& choices, const LinkSpec& spec, List<Text>* out)
{
    out->Clear();
    List<Text> sanitizer_compile;
    List<Text> sanitizer_link;
    FlavorFlags(toolchain.family, spec.flavor, spec.sanitize, &sanitizer_compile, &sanitizer_link);
    if (IsMsvcLike(toolchain.family))
    {
        Add(out, toolchain.linker);
        Add(out, "/nologo");
        Append(out, spec.objects);
        Append(out, spec.libraries);
        for (const Text& w : spec.whole_libraries)
        {
            AddJoined(out, "/WHOLEARCHIVE:", w);
        }
        Append(out, spec.system_items);
        Append(out, toolchain.link_libraries);
        AddJoined(out, "/OUT:", spec.output);
        AddAll(out, {"/DEBUG:FULL", "/INCREMENTAL:NO", "/machine:x64"});
        // link.exe and lld-link both read slash options.
        AppendOptions(out, spec.options, CompilerFamily::Msvc, Language::Cxx);
        // Every program links as a console program; ENGINE_WINDOWED_PROGRAM's own linker pragma picks the GUI
        // subsystem (a test's `main` is in Catch2's library: without the flag the linker stops before it searches).
        Add(out, spec.kind == TargetKind::Module ? "/DLL" : "/subsystem:console");
        Append(out, sanitizer_link);
        Append(out, toolchain.link_flags);
        return;
    }
    Add(out, spec.c_only ? toolchain.cc.View() : toolchain.linker.View());
    BuildTypeCompileFlags(toolchain.family, choices.build_type, out);
    if (spec.kind == TargetKind::Module)
    {
        Add(out, toolchain.platform == Platform::Macos ? "-dynamiclib" : "-shared");
    }
    if (toolchain.platform == Platform::Linux)
    {
        Add(out, "-Wl,--build-id");  // a crash report and a minidump name the exact binary
    }
    AppendOptions(out, spec.options, toolchain.family, Language::Cxx);  // after --build-id, as the build puts them
    Append(out, sanitizer_link);  // after the tree's linker flags, as the build puts a target's link options
    AppendToolchainFlags(out, toolchain.link_flags, spec.universal);
    Append(out, spec.objects);
    Add(out, "-o");
    Add(out, spec.output);
    const bool group = spec.group && toolchain.platform == Platform::Linux;
    if (group)
    {
        Add(out, "-Wl,--start-group");
    }
    if (spec.whole_libraries.Size() > 0)
    {
        GnuLibraries(toolchain, spec, out);
    }
    else
    {
        Append(out, spec.libraries);
    }
    if (group)
    {
        Add(out, "-Wl,--end-group");
    }
    Append(out, spec.system_items);
    Append(out, toolchain.link_libraries);
}

Text OutputFileName(const Toolchain& toolchain, TargetKind kind, StringView name)
{
    const bool windows = toolchain.platform == Platform::Windows;
    Text out = MakeText("");
    switch (kind)
    {
    case TargetKind::Library:
        out = MakeText(windows ? "" : "lib");
        out.Append(name);
        out.Append(windows ? ".lib" : ".a");
        break;
    case TargetKind::Module:
        out = MakeText(windows ? "" : "lib");
        out.Append(name);
        out.Append(windows ? ".dll" : toolchain.platform == Platform::Macos ? ".dylib" : ".so");
        break;
    case TargetKind::Program:
    case TargetKind::Test:
    case TargetKind::CompileFail:
        out = MakeText(name);
        if (windows)
        {
            out.Append(".exe");
        }
        break;
    }
    return out;
}

StringView FlavorSuffix(Flavor flavor)
{
    switch (flavor)
    {
    case Flavor::Plain: return "";
    case Flavor::Asan: return "_asan";
    case Flavor::Tsan: return "_tsan";
    }
    return "";
}

usize ResponseFileLimit(const Toolchain& toolchain)
{
    // CreateProcess takes 32,767 characters; Linux and macOS take far more (ARG_MAX), but a line that long is
    // unreadable in an error, so it goes to a file as well.
    return toolchain.platform == Platform::Windows ? 8000 : 100000;
}

bool UseResponseFile(const Toolchain& toolchain, List<Text>* command, StringView rsp_path, Text* rsp_text)
{
    usize length = 0;
    for (const Text& a : *command)
    {
        length += a.Length() + 1;
    }
    if (length <= ResponseFileLimit(toolchain) || command->Size() < 2)
    {
        return false;
    }
    rsp_text->Clear();
    for (usize i = 1; i < command->Size(); ++i)
    {
        const StringView a = (*command)[i];
        if (IsMsvcLike(toolchain.family))
        {
            AppendWindowsQuoted(a, rsp_text);
        }
        else
        {
            // Quoted, with `\` and `"` escaped: what GCC, Clang and ar read back.
            rsp_text->Append('"');
            for (usize k = 0; k < a.Length(); ++k)
            {
                if (a[k] == '"' || a[k] == '\\')
                {
                    rsp_text->Append('\\');
                }
                rsp_text->Append(a[k]);
            }
            rsp_text->Append('"');
        }
        rsp_text->Append('\n');
    }
    Text program = MakeText((*command)[0]);
    command->Clear();
    command->Push(vse::Move(program));
    AddJoined(command, "@", rsp_path);
    return true;
}

}  // namespace vsebuild
