// The rules of vsebuild (tools/vsebuild/rules): the command lines of each compiler family from fixture toolchains,
// unity batching, response files, compile_commands.json and the plan of a small tree.
#include "rules/build_paths.h"
#include "rules/commands.h"
#include "rules/plan.h"

#include "lang/initializer_list.h"
#include "string/string.h"

#include <catch2/catch_test_macros.hpp>

namespace
{

using vse::StringView;
using vse::usize;
using vsebuild::CompilerFamily;
using vsebuild::CompileSpec;
using vsebuild::DepsKind;
using vsebuild::Flavor;
using vsebuild::Language;
using vsebuild::LinkSpec;
using vsebuild::List;
using vsebuild::MakeText;
using vsebuild::Platform;
using vsebuild::TargetKind;
using vsebuild::Text;
using vsebuild::Toolchain;
using vsebuild::Zone;

Toolchain LinuxClang()
{
    Toolchain t;
    t.family = CompilerFamily::Clang;
    t.platform = Platform::Linux;
    t.cxx = MakeText("/usr/bin/clang++");
    t.cc = MakeText("/usr/bin/clang");
    t.archiver = MakeText("/usr/bin/llvm-ar");
    t.linker = MakeText("/usr/bin/clang++");
    return t;
}

Toolchain WindowsMsvc(CompilerFamily family = CompilerFamily::Msvc)
{
    Toolchain t;
    t.family = family;
    t.platform = Platform::Windows;
    const bool clang_cl = family == CompilerFamily::ClangCl;
    t.cxx = MakeText(clang_cl ? "C:/LLVM/bin/clang-cl.exe" : "C:/VS/bin/cl.exe");
    t.cc = MakeText(t.cxx);
    t.archiver = MakeText(clang_cl ? "C:/LLVM/bin/llvm-lib.exe" : "C:/VS/bin/lib.exe");
    t.linker = MakeText(clang_cl ? "C:/LLVM/bin/lld-link.exe" : "C:/VS/bin/link.exe");
    t.manifest_tool = MakeText("C:/Kits/bin/mt.exe");
    if (clang_cl)
    {
        t.link_libraries.Push(MakeText("C:/LLVM/lib/clang_rt.builtins-x86_64.lib"));
    }
    return t;
}

Toolchain MacosClang()
{
    Toolchain t;
    t.family = CompilerFamily::AppleClang;
    t.platform = Platform::Macos;
    t.cxx = MakeText("/usr/bin/clang++");
    t.cc = MakeText("/usr/bin/clang");
    t.archiver = MakeText("/usr/bin/ar");
    t.linker = MakeText("/usr/bin/clang++");
    return t;
}

Text Joined(const List<Text>& command)
{
    Text out = MakeText("");
    for (usize i = 0; i < command.Size(); ++i)
    {
        if (i > 0)
        {
            out.Append(' ');
        }
        out.Append(command[i]);
    }
    return out;
}

CompileSpec Spec(Language language, Zone zone, StringView source, StringView object)
{
    CompileSpec s;
    s.language = language;
    s.zone = zone;
    s.defines.Push(MakeText("A=1"));
    s.include_dirs.Push(MakeText("/r/engine"));
    s.source = MakeText(source);
    s.object = MakeText(object);
    s.depfile = MakeText(object);
    s.depfile.Append(".d");
    return s;
}

Text CompileLine(const Toolchain& t, const CompileSpec& spec, DepsKind* deps = nullptr)
{
    List<Text> command;
    DepsKind kind = DepsKind::None;
    vsebuild::CompileCommand(t, vsebuild::Choices(), spec, &command, &kind);
    if (deps != nullptr)
    {
        *deps = kind;
    }
    return Joined(command);
}

}  // namespace

TEST_CASE("GCC-like compiles carry the engine's options in order", "[rules]")
{
    DepsKind deps = DepsKind::None;
    CHECK(CompileLine(LinuxClang(), Spec(Language::Cxx, Zone::Production, "/r/x.cpp", "/b/x.o"), &deps) ==
          StringView("/usr/bin/clang++ -DA=1 -I/r/engine -g -std=c++20 -Wall -Wextra -Werror -ffp-contract=off "
                     "-fno-fast-math -fno-exceptions -fno-rtti -fno-stack-protector -MD -MT /b/x.o -MF /b/x.o.d -o "
                     "/b/x.o -c /r/x.cpp"));
    CHECK(deps == DepsKind::Depfile);
    // Tests keep exceptions and RTTI (Catch2); vendored code gets none of the engine's warnings.
    CHECK(CompileLine(LinuxClang(), Spec(Language::Cxx, Zone::Test, "/r/t.cpp", "/b/t.o")) ==
          StringView("/usr/bin/clang++ -DA=1 -I/r/engine -g -std=c++20 -Wall -Wextra -Werror -ffp-contract=off "
                     "-fno-fast-math -MD -MT /b/t.o -MF /b/t.o.d -o /b/t.o -c /r/t.cpp"));
    CHECK(CompileLine(LinuxClang(), Spec(Language::C, Zone::Vendored, "/r/v.c", "/b/v.o")) ==
          StringView("/usr/bin/clang -DA=1 -I/r/engine -g -MD -MT /b/v.o -MF /b/v.o.d -o /b/v.o -c /r/v.c"));

    CompileSpec asan = Spec(Language::Cxx, Zone::Test, "/r/t.cpp", "/b/t.o");
    asan.flavor = Flavor::Asan;
    asan.pic = true;
    asan.hidden = true;
    CHECK(CompileLine(LinuxClang(), asan) ==
          StringView("/usr/bin/clang++ -DA=1 -I/r/engine -g -std=c++20 -fPIC -fvisibility=hidden "
                     "-fvisibility-inlines-hidden -Wall -Wextra -Werror -ffp-contract=off "
                     "-fno-fast-math -fsanitize=address,undefined -fno-sanitize=vptr -fno-omit-frame-pointer -g "
                     "-MD -MT /b/t.o -MF /b/t.o.d -o /b/t.o -c /r/t.cpp"));
    // A target's own sanitizer whatever the flavor.
    CompileSpec own = Spec(Language::C, Zone::Vendored, "/r/v.c", "/b/v.o");
    own.sanitize = MakeText("thread");
    CHECK(CompileLine(LinuxClang(), own) ==
          StringView("/usr/bin/clang -DA=1 -I/r/engine -g -fsanitize=thread -fno-omit-frame-pointer -g -MD -MT /b/v.o "
                     "-MF /b/v.o.d -o /b/v.o -c /r/v.c"));
}

TEST_CASE("a target's options: dashes for every compiler but cl, slashes for cl, a flavor's after the sanitizer's",
          "[rules]")
{
    CompileSpec spec = Spec(Language::C, Zone::Vendored, "/r/v.c", "/b/v.o");
    spec.options.Push(MakeText("-fPIC"));
    spec.options.Push(MakeText("-w"));
    spec.options.Push(MakeText("/w"));
    spec.flavor_options.Push(MakeText("-fno-sanitize=undefined"));
    spec.flavor_options.Push(MakeText("/wd1"));
    CHECK(CompileLine(LinuxClang(), spec) ==
          StringView("/usr/bin/clang -DA=1 -I/r/engine -g -fPIC -w -fno-sanitize=undefined -MD -MT /b/v.o -MF /b/v.o.d "
                     "-o /b/v.o -c /r/v.c"));
    spec.flavor = Flavor::Asan;
    CHECK(CompileLine(LinuxClang(), spec) ==
          StringView("/usr/bin/clang -DA=1 -I/r/engine -g -fPIC -w -fsanitize=address,undefined -fno-sanitize=vptr "
                     "-fno-omit-frame-pointer -g -fno-sanitize=undefined -MD -MT /b/v.o -MF /b/v.o.d -o /b/v.o -c "
                     "/r/v.c"));
    const Text cl = CompileLine(WindowsMsvc(), spec);
    CHECK(cl.View().Contains(" /w "));
    CHECK(cl.View().Contains(" /wd1 "));
    CHECK_FALSE(cl.View().Contains("-fPIC"));
    CHECK_FALSE(cl.View().Contains("-w "));
    spec.options.Push(MakeText("-std=gnu99"));
    const Text clang_cl = CompileLine(WindowsMsvc(CompilerFamily::ClangCl), spec);
    CHECK(clang_cl.View().Contains(" -w "));
    CHECK_FALSE(clang_cl.View().Contains(" /w "));
    // the build writes no position-independent code and no C standard for the MSVC front end.
    CHECK_FALSE(clang_cl.View().Contains("-fPIC"));
    CHECK_FALSE(clang_cl.View().Contains("-std=gnu99"));
    CHECK(CompileLine(LinuxClang(), spec).View().Contains("-std=gnu99"));
    // A C++ standard is spelled the MSVC front end's way for clang-cl.
    CompileSpec cxx = Spec(Language::Cxx, Zone::Vendored, "C:/r/v.cc", "C:/b/v.obj");
    cxx.options.Push(MakeText("-std=c++17"));
    CHECK(CompileLine(WindowsMsvc(CompilerFamily::ClangCl), cxx).View().Contains(" /std:c++17 "));
    CHECK_FALSE(CompileLine(WindowsMsvc(CompilerFamily::ClangCl), cxx).View().Contains("-std=c++17"));
    CHECK(CompileLine(LinuxClang(), cxx).View().Contains(" -std=c++17 "));
    // The target's own standard replaces the default, rather than following it.
    CHECK_FALSE(CompileLine(LinuxClang(), cxx).View().Contains("-std=c++20"));
    CHECK_FALSE(CompileLine(WindowsMsvc(CompilerFamily::ClangCl), cxx).View().Contains("/std:c++20"));
    CompileSpec cl_cxx = Spec(Language::Cxx, Zone::Vendored, "C:/r/v.cc", "C:/b/v.obj");
    cl_cxx.options.Push(MakeText("/std:c++17"));
    CHECK(CompileLine(WindowsMsvc(), cl_cxx).View().Contains(" /std:c++17 "));
    CHECK_FALSE(CompileLine(WindowsMsvc(), cl_cxx).View().Contains("/std:c++20"));
    // A standard behind a compiler prefix replaces the default too, where the prefix lets it through.
    CompileSpec prefixed = Spec(Language::Cxx, Zone::Vendored, "/r/p.cc", "/b/p.o");
    prefixed.options.Push(MakeText("notgcc:-std=c++17"));
    CHECK(CompileLine(LinuxClang(), prefixed).View().Contains(" -std=c++17 "));
    CHECK_FALSE(CompileLine(LinuxClang(), prefixed).View().Contains("-std=c++20"));
    // Assembly goes to cl as C, not C++.
    CompileSpec asm_spec = Spec(Language::Asm, Zone::Vendored, "C:/r/a.S", "C:/b/a.obj");
    CHECK(CompileLine(WindowsMsvc(), asm_spec).View().Contains(" /TC "));
    // A language prefix keeps an option to its sources.
    CompileSpec c_file = Spec(Language::C, Zone::Vendored, "/r/v.c", "/b/v.o");
    CompileSpec cxx_file = Spec(Language::Cxx, Zone::Vendored, "/r/v.cc", "/b/v.o");
    for (CompileSpec* f : {&c_file, &cxx_file})
    {
        f->options.Push(MakeText("c:-std=gnu11"));
        f->options.Push(MakeText("cxx:-std=c++20"));
        f->options.Push(MakeText("c:-fvisibility=hidden"));
    }
    const Text c_line = CompileLine(LinuxClang(), c_file);
    const Text cxx_line = CompileLine(LinuxClang(), cxx_file);
    CHECK(c_line.View().Contains(" -std=gnu11 -fvisibility=hidden "));
    CHECK_FALSE(c_line.View().Contains("c++20"));
    CHECK(cxx_line.View().Contains(" -std=c++20 "));
    CHECK_FALSE(cxx_line.View().Contains("gnu11"));
    CHECK_FALSE(cxx_line.View().Contains("visibility"));
    // A compiler prefix keeps an option to GCC, or from it.
    CompileSpec gnu = Spec(Language::C, Zone::Vendored, "/r/v.c", "/b/v.o");
    gnu.options.Push(MakeText("notgcc:-Wno-gnu-include-next"));
    gnu.options.Push(MakeText("gcc:-Wno-format"));
    gnu.options.Push(MakeText("c:notgcc:-Wno-multichar"));
    vsebuild::Toolchain gcc = LinuxClang();
    gcc.family = CompilerFamily::Gcc;
    CHECK(CompileLine(LinuxClang(), gnu).View().Contains(" -Wno-gnu-include-next "));
    CHECK(CompileLine(LinuxClang(), gnu).View().Contains(" -Wno-multichar "));
    CHECK_FALSE(CompileLine(LinuxClang(), gnu).View().Contains("-Wno-format"));
    CHECK_FALSE(CompileLine(gcc, gnu).View().Contains("-Wno-gnu-include-next"));
    CHECK_FALSE(CompileLine(gcc, gnu).View().Contains("-Wno-multichar"));
    CHECK(CompileLine(gcc, gnu).View().Contains(" -Wno-format "));
    // Assembly takes no standard.
    CompileSpec assembly = Spec(Language::Asm, Zone::Vendored, "/r/a.S", "/b/a.o");
    assembly.options.Push(MakeText("-std=gnu99"));
    assembly.options.Push(MakeText("-fPIC"));
    const Text asm_line = CompileLine(LinuxClang(), assembly);
    CHECK(asm_line.View().StartsWith("/usr/bin/clang "));
    CHECK_FALSE(asm_line.View().Contains("-std="));
    CHECK(asm_line.View().Contains(" -fPIC "));
}

TEST_CASE("macOS compiles add ARC to Objective-C and the unwind tables of production code", "[rules]")
{
    CHECK(CompileLine(MacosClang(), Spec(Language::ObjCxx, Zone::Production, "/r/w.mm", "/b/w.o")) ==
          StringView("/usr/bin/clang++ -DA=1 -I/r/engine -g -std=c++20 -Wall -Wextra -Werror -ffp-contract=off "
                     "-fno-fast-math -fno-exceptions -fno-rtti -fno-stack-protector -fasynchronous-unwind-tables "
                     "-fobjc-arc -D__ASSERT_MACROS_DEFINE_VERSIONS_WITHOUT_UNDERSCORES=0 -MD -MT /b/w.o -MF /b/w.o.d "
                     "-o /b/w.o -c /r/w.mm"));
}

// The Command Line Tools' flags as the toolchain gives them: the processor, the SDK and the deployment target (the
// usual order).
Toolchain MacosClangWithSdk()
{
    Toolchain t = MacosClang();
    for (const char* flag : {"-arch", "arm64", "-isysroot", "/SDK", "-mmacosx-version-min=13.3"})
    {
        t.compile_flags.Push(MakeText(flag));
        t.link_flags.Push(MakeText(flag));
    }
    return t;
}

TEST_CASE("macOS: a universal target names both processors on its compile and its link", "[rules]")
{
    CompileSpec spec = Spec(Language::Cxx, Zone::Test, "/r/u.cpp", "/b/u.o");
    const Text plain = CompileLine(MacosClangWithSdk(), spec);
    CHECK(plain.View().Contains("-arch arm64 -isysroot /SDK -mmacosx-version-min=13.3"));
    CHECK_FALSE(plain.View().Contains("x86_64"));
    spec.universal = true;
    const Text both = CompileLine(MacosClangWithSdk(), spec);
    CHECK(both.View().Contains("-arch x86_64 -arch arm64 -isysroot /SDK -mmacosx-version-min=13.3"));

    LinkSpec link;
    link.kind = TargetKind::Program;
    link.objects.Push(MakeText("/b/u.o"));
    link.output = MakeText("/b/u");
    List<Text> command;
    vsebuild::LinkCommand(MacosClangWithSdk(), vsebuild::Choices(), link, &command);
    CHECK(Joined(command).View().Contains("-arch arm64 -isysroot /SDK"));
    CHECK_FALSE(Joined(command).View().Contains("x86_64"));
    link.universal = true;
    vsebuild::LinkCommand(MacosClangWithSdk(), vsebuild::Choices(), link, &command);
    CHECK(Joined(command).View().Contains("-arch x86_64 -arch arm64 -isysroot /SDK"));
}

TEST_CASE("macOS: a C file gets no unwind tables, and a vendored C library's own standard comes before the SDK flags",
          "[rules]")
{
    CompileSpec spec = Spec(Language::C, Zone::Production, "/r/c.c", "/b/c.o");
    CHECK_FALSE(CompileLine(MacosClangWithSdk(), spec).View().Contains("-fasynchronous-unwind-tables"));
    spec.options.Push(MakeText("-std=gnu99"));
    const Text line = CompileLine(MacosClangWithSdk(), spec);
    CHECK(line.View().Contains("-std=gnu99 -arch arm64 -isysroot /SDK"));
    usize count = 0;  // the standard appears once
    for (usize i = 0; i + 9 <= line.Length(); ++i)
    {
        count += line.View().Substring(i, 9) == StringView("-std=gnu9") ? 1 : 0;
    }
    CHECK(count == 1);
}

TEST_CASE("MSVC-like compiles report their headers with /showIncludes", "[rules]")
{
    DepsKind deps = DepsKind::None;
    CHECK(
        CompileLine(WindowsMsvc(), Spec(Language::Cxx, Zone::Production, "C:/r/x.cpp", "C:/b/x.obj"), &deps) ==
        StringView("C:/VS/bin/cl.exe /nologo /TP /DWIN32 /D_WINDOWS /DA=1 /I/r/engine /Zi /Ob0 /Od /std:c++20 /MDd /FS "
                   "/utf-8 /permissive- /Zc:__cplusplus /Zc:preprocessor /DNOMINMAX /DWIN32_LEAN_AND_MEAN "
                   "/DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS /W4 /WX /wd4324 /fp:precise /EHs-c- /GR- /GS- "
                   "/D_HAS_EXCEPTIONS=0 /showIncludes /FoC:/b/x.obj /FdC:/b/x.obj.pdb /c C:/r/x.cpp"));
    CHECK(deps == DepsKind::ShowIncludes);
    CompileSpec asan = Spec(Language::Cxx, Zone::Test, "C:/r/t.cpp", "C:/b/t.obj");
    asan.flavor = Flavor::Asan;
    CHECK(
        CompileLine(WindowsMsvc(CompilerFamily::ClangCl), asan) ==
        StringView(
            "C:/LLVM/bin/clang-cl.exe /nologo /TP /DWIN32 /D_WINDOWS /DA=1 /I/r/engine /Zi /Ob0 /Od /std:c++20 /MDd /FS "
            "/utf-8 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS "
            "/W4 /WX /wd4324 /clang:-ffp-contract=off /clang:-fno-fast-math /EHsc /showIncludes "
            "/FoC:/b/t.obj /FdC:/b/t.obj.pdb /c C:/r/t.cpp"));
}

TEST_CASE("MSVC compiles a C file as C, and a target's own optimization replaces the build type's", "[rules]")
{
    // A C file: no /TC (its extension says C), no /EHsc and no production options (C++ only), in production or test
    // code.
    const Text c_production = CompileLine(WindowsMsvc(), Spec(Language::C, Zone::Production, "C:/r/x.c", "C:/b/x.obj"));
    CHECK_FALSE(c_production.View().Contains("/TC"));
    CHECK_FALSE(c_production.View().Contains("/TP"));
    CHECK_FALSE(c_production.View().Contains("/EHs-c-"));
    CHECK_FALSE(c_production.View().Contains("/GS-"));
    const Text c_test = CompileLine(WindowsMsvc(), Spec(Language::C, Zone::Test, "C:/r/t.c", "C:/b/t.obj"));
    CHECK_FALSE(c_test.View().Contains("/EHsc"));
    // A C++ test file under ASan: the sanitizer before /EHsc, where the usual Catch2 flag lands.
    CompileSpec asan = Spec(Language::Cxx, Zone::Test, "C:/r/t.cpp", "C:/b/t.obj");
    asan.flavor = Flavor::Asan;
    const Text asan_line = CompileLine(WindowsMsvc(), asan);
    CHECK(asan_line.View().Contains("/fsanitize=address"));
    CHECK(asan_line.View().Find("/fsanitize=address") < asan_line.View().Find("/EHsc"));
    // LuaJIT's /O2: the build type's /Od and /Ob0 are left out (cl would warn that /O2 overrides /Od).
    CompileSpec optimized = Spec(Language::C, Zone::Vendored, "C:/r/l.c", "C:/b/l.obj");
    optimized.options.Push(MakeText("/O2"));
    const Text optimized_line = CompileLine(WindowsMsvc(), optimized);
    CHECK(optimized_line.View().Contains(" /O2 "));
    CHECK_FALSE(optimized_line.View().Contains("/Od"));
    CHECK_FALSE(optimized_line.View().Contains("/Ob0"));
}

TEST_CASE("archives are written whole to a fresh name", "[rules]")
{
    List<Text> objects;
    objects.Push(MakeText("/b/a.o"));
    objects.Push(MakeText("/b/b.o"));
    List<Text> command;
    vsebuild::ArchiveCommand(LinuxClang(), objects, "/b/liba.a.tmp", &command);
    CHECK(Joined(command) == StringView("/usr/bin/llvm-ar qcs /b/liba.a.tmp /b/a.o /b/b.o"));
    vsebuild::ArchiveCommand(WindowsMsvc(), objects, "C:/b/a.lib.tmp", &command);
    CHECK(Joined(command) == StringView("C:/VS/bin/lib.exe /nologo /OUT:C:/b/a.lib.tmp /b/a.o /b/b.o"));
}

TEST_CASE("links put libraries in dependency order, then the system's", "[rules]")
{
    LinkSpec link;
    link.kind = TargetKind::Program;
    link.objects.Push(MakeText("/b/main.o"));
    link.libraries.Push(MakeText("/b/libapp.a"));
    link.libraries.Push(MakeText("/b/libio.a"));
    link.system_items.Push(MakeText("-ldl"));
    link.output = MakeText("/b/app");
    List<Text> command;
    vsebuild::LinkCommand(LinuxClang(), vsebuild::Choices(), link, &command);
    CHECK(Joined(command) ==
          StringView("/usr/bin/clang++ -g -Wl,--build-id /b/main.o -o /b/app /b/libapp.a /b/libio.a -ldl"));
    // Libraries that need each other are grouped (only where the linker reads an archive once).
    link.group = true;
    vsebuild::LinkCommand(LinuxClang(), vsebuild::Choices(), link, &command);
    CHECK(Joined(command) == StringView("/usr/bin/clang++ -g -Wl,--build-id /b/main.o -o /b/app -Wl,--start-group "
                                        "/b/libapp.a /b/libio.a -Wl,--end-group -ldl"));
    link.group = false;
    link.flavor = Flavor::Tsan;
    vsebuild::LinkCommand(LinuxClang(), vsebuild::Choices(), link, &command);
    CHECK(Joined(command) == StringView("/usr/bin/clang++ -g -Wl,--build-id -fsanitize=thread /b/main.o -o /b/app "
                                        "/b/libapp.a /b/libio.a -ldl"));

    // The target's own linker options come before the sanitizer's flags (GNU) and after the fixed ones (link).
    link.flavor = Flavor::Plain;
    link.options.Push(MakeText("-Wl,--wrap=malloc"));
    link.options.Push(MakeText("/STACK:8388608"));
    vsebuild::LinkCommand(LinuxClang(), vsebuild::Choices(), link, &command);
    CHECK(Joined(command) == StringView("/usr/bin/clang++ -g -Wl,--build-id -Wl,--wrap=malloc /b/main.o -o /b/app "
                                        "/b/libapp.a /b/libio.a -ldl"));
    link.options.Clear();

    LinkSpec module;
    module.kind = TargetKind::Module;
    module.objects.Push(MakeText("/b/p.o"));
    module.output = MakeText("/b/libp.dylib");
    vsebuild::LinkCommand(MacosClang(), vsebuild::Choices(), module, &command);
    CHECK(Joined(command) == StringView("/usr/bin/clang++ -g -dynamiclib /b/p.o -o /b/libp.dylib"));

    LinkSpec win;
    win.kind = TargetKind::Test;
    win.objects.Push(MakeText("C:/b/t.obj"));
    win.libraries.Push(MakeText("C:/b/io.lib"));
    win.system_items.Push(MakeText("d3d12.lib"));
    win.output = MakeText("C:/b/t.exe");
    vsebuild::LinkCommand(WindowsMsvc(CompilerFamily::ClangCl), vsebuild::Choices(), win, &command);
    CHECK(Joined(command) == StringView("C:/LLVM/bin/lld-link.exe /nologo C:/b/t.obj C:/b/io.lib d3d12.lib "
                                        "C:/LLVM/lib/clang_rt.builtins-x86_64.lib /OUT:C:/b/t.exe /DEBUG:FULL "
                                        "/INCREMENTAL:NO /machine:x64 /subsystem:console"));
    win.options.Push(MakeText("/STACK:8388608"));
    win.options.Push(MakeText("-Wl,--wrap=malloc"));
    vsebuild::LinkCommand(WindowsMsvc(CompilerFamily::ClangCl), vsebuild::Choices(), win, &command);
    CHECK(Joined(command).View().Contains("/machine:x64 /STACK:8388608 /subsystem:console"));
    CHECK(!Joined(command).View().Contains("--wrap"));
}

TEST_CASE("output file names follow the platform and the flavor", "[rules]")
{
    CHECK(vsebuild::OutputFileName(LinuxClang(), TargetKind::Library, "io") == StringView("libio.a"));
    CHECK(vsebuild::OutputFileName(LinuxClang(), TargetKind::Module, "p") == StringView("libp.so"));
    CHECK(vsebuild::OutputFileName(LinuxClang(), TargetKind::Test, "io_tests_asan") == StringView("io_tests_asan"));
    CHECK(vsebuild::OutputFileName(WindowsMsvc(), TargetKind::Library, "io") == StringView("io.lib"));
    CHECK(vsebuild::OutputFileName(WindowsMsvc(), TargetKind::Program, "demo") == StringView("demo.exe"));
    CHECK(vsebuild::OutputFileName(WindowsMsvc(), TargetKind::Module, "p") == StringView("p.dll"));
    CHECK(vsebuild::OutputFileName(MacosClang(), TargetKind::Module, "p") == StringView("libp.dylib"));
    CHECK(vsebuild::FlavorSuffix(Flavor::Plain) == StringView(""));
    CHECK(vsebuild::FlavorSuffix(Flavor::Asan) == StringView("_asan"));
    CHECK(vsebuild::FlavorSuffix(Flavor::Tsan) == StringView("_tsan"));
}

TEST_CASE("a long command passes its arguments in a quoted response file", "[rules]")
{
    const Toolchain t = WindowsMsvc();
    List<Text> command;
    command.Push(MakeText("C:/VS/bin/link.exe"));
    command.Push(MakeText("/nologo"));
    command.Push(MakeText("C:/a dir/x.obj"));
    command.Push(MakeText("/DNAME=\"v\""));
    Text rsp = MakeText("");
    REQUIRE_FALSE(vsebuild::UseResponseFile(t, &command, "C:/b/link.rsp", &rsp));
    REQUIRE(command.Size() == 4);
    Text big = MakeText("");
    for (usize i = 0; i < vsebuild::ResponseFileLimit(t); ++i)
    {
        big.Append('o');
    }
    command.Push(vse::Move(big));
    REQUIRE(vsebuild::UseResponseFile(t, &command, "C:/b/link.rsp", &rsp));
    REQUIRE(command.Size() == 2);
    CHECK(command[0] == StringView("C:/VS/bin/link.exe"));
    CHECK(command[1] == StringView("@C:/b/link.rsp"));
    CHECK(rsp.View().StartsWith("\"/nologo\"\n\"C:/a dir/x.obj\"\n\"/DNAME=\\\"v\\\"\"\n\"ooo"));

    // The Microsoft rules: backslashes are doubled only before a quote and before the closing quote.
    List<Text> win;
    win.Push(MakeText("C:/VS/bin/cl.exe"));
    win.Push(MakeText("/IC:\\dir\\"));
    win.Push(MakeText("/DX=\"C:\\a\\\""));
    win.Push(MakeText("C:\\plain\\x.cpp"));
    Text filler = MakeText("");
    for (usize i = 0; i < vsebuild::ResponseFileLimit(t); ++i)
    {
        filler.Append('f');
    }
    win.Push(vse::Move(filler));
    REQUIRE(vsebuild::UseResponseFile(t, &win, "C:/b/x.rsp", &rsp));
    CHECK(rsp.View().StartsWith("\"/IC:\\dir\\\\\"\n\"/DX=\\\"C:\\a\\\\\\\"\"\n\"C:\\plain\\x.cpp\"\n"));

    // GCC-like tools read `\` as an escape too.
    const Toolchain g = LinuxClang();
    List<Text> gnu;
    gnu.Push(MakeText("/usr/bin/clang++"));
    gnu.Push(MakeText("a\\b"));
    Text long_arg = MakeText("");
    for (usize i = 0; i < vsebuild::ResponseFileLimit(g); ++i)
    {
        long_arg.Append('x');
    }
    gnu.Push(vse::Move(long_arg));
    REQUIRE(vsebuild::UseResponseFile(g, &gnu, "/b/x.rsp", &rsp));
    CHECK(rsp.View().StartsWith("\"a\\\\b\"\n\"xxx"));
}

TEST_CASE("unity batches hold 16 sources and stay put when a source is added at the end", "[rules]")
{
    List<Text> sources;
    for (usize i = 0; i < 16; ++i)
    {
        vse::StringBuilder<vse::HeapAllocator> name(vse::HeapAllocator::Default());
        name.Append("src/f").AppendUInt(10 + i).Append(".cpp");
        sources.Push(MakeText(name.View()));
    }
    List<List<Text>> batches;
    vsebuild::UnityBatches(sources, &batches);
    REQUIRE(batches.Size() == 1);
    REQUIRE(batches[0].Size() == 16);
    sources.Push(MakeText("src/zz.cpp"));
    List<List<Text>> more;
    vsebuild::UnityBatches(sources, &more);
    REQUIRE(more.Size() == 2);
    for (usize i = 0; i < 16; ++i)
    {
        CHECK(more[0][i] == batches[0][i].View());
    }
    REQUIRE(more[1].Size() == 1);
    CHECK(more[1][0] == StringView("src/zz.cpp"));
}

namespace
{

// A tree of two targets: `lib` (`count` C++ sources, src/f10.cpp left out of unity builds) and `app`, which links it.
void SmallTree(usize count, vsebuild::TargetSet* set, vsebuild::ConfiguredTree* tree)
{
    vsebuild::Target app;
    app.name = MakeText("app");
    app.kind = TargetKind::Program;
    app.dir = MakeText("game/app");
    app.module = MakeText("app");
    app.sources.Push(vsebuild::Source{MakeText("game/app/main.cpp"), Language::Cxx, true});
    app.links.Push(vsebuild::Link{MakeText("lib"), MakeText("game/app/main.cpp:1 includes \"lib/lib.h\"")});
    app.flavors.Push(MakeText("plain"));
    app.compile_include_dirs.Push(MakeText("engine"));
    vsebuild::Target lib;
    lib.name = MakeText("lib");
    lib.kind = TargetKind::Library;
    lib.dir = MakeText("engine/lib");
    lib.module = MakeText("lib");
    for (usize i = 0; i < count; ++i)
    {
        vse::StringBuilder<vse::HeapAllocator> name(vse::HeapAllocator::Default());
        name.Append("engine/lib/src/f").AppendUInt(10 + i).Append(".cpp");
        lib.sources.Push(vsebuild::Source{MakeText(name.View()), Language::Cxx, false});
    }
    lib.unity_exclude.Push(MakeText("engine/lib/src/f10.cpp"));
    lib.flavors.Push(MakeText("plain"));
    lib.public_defines.Push(MakeText("LIB_STATIC=1"));
    set->targets.Push(vse::Move(app));
    set->targets.Push(vse::Move(lib));
    tree->toolchain = LinuxClang();
    tree->flavors.Push(Flavor::Plain);
    tree->defines.Push(MakeText("ENGINE_BUILD_CONFIG=\"debug\""));
}

vsebuild::PlanRequest Request()
{
    vsebuild::PlanRequest r;
    r.root = MakeText("/r");
    r.build_dir = MakeText("/b");
    r.flavors.Push(Flavor::Plain);
    return r;
}

const vsebuild::BuildNode* NodeNamed(const vsebuild::BuildPlan& plan, StringView description)
{
    for (usize i = 0; i < plan.graph.Size(); ++i)
    {
        if (plan.graph.Node(i).description == description)
        {
            return &plan.graph.Node(i);
        }
    }
    return nullptr;
}

}  // namespace

TEST_CASE("a plan compiles unity batches and excluded sources, archives and links", "[rules]")
{
    vsebuild::TargetSet set;
    vsebuild::ConfiguredTree tree;
    SmallTree(17, &set, &tree);
    vsebuild::BuildPlan plan;
    Text error = MakeText("");
    vsebuild::PlanRequest request = Request();
    request.targets.Push(MakeText("app"));
    REQUIRE(vsebuild::PlanBuild(set, tree, vsebuild::ProbeResults(), request, &plan, &error));
    // lib: one batch of the 16 unity sources and f10 alone, then the archive; app: its batch and the link.
    REQUIRE(plan.graph.Size() == 5);
    const vsebuild::BuildNode* alone = NodeNamed(plan, "compile engine/lib/src/f10.cpp");
    REQUIRE(alone != nullptr);
    CHECK(alone->outputs[0] == StringView("/b/engine/lib/lib.dir/engine/lib/src/f10.cpp.o"));
    REQUIRE(NodeNamed(plan, "archive liblib.a") != nullptr);
    const vsebuild::BuildNode* link = NodeNamed(plan, "link app");
    REQUIRE(link != nullptr);
    CHECK(Joined(link->command) ==
          StringView("/usr/bin/clang++ -g -Wl,--build-id /b/game/app/app.dir/unity_0_cxx.cxx.o -o /b/game/app/app "
                     "/b/engine/lib/liblib.a"));
    // The user of lib compiles with lib's public define.
    const vsebuild::BuildNode* app_compile = NodeNamed(plan, "compile /b/game/app/app.dir/unity_0_cxx.cxx");
    REQUIRE(app_compile != nullptr);
    CHECK(Joined(app_compile->command).View().Find("-DLIB_STATIC=1") != Joined(app_compile->command).Length());
    REQUIRE(plan.generated.Size() == 2);
    CHECK(plan.generated[0].path == StringView("/b/engine/lib/lib.dir/unity_0_cxx.cxx"));
    CHECK(plan.generated[0].text.View().Find("#include \"/r/engine/lib/src/f10.cpp\"") ==
          plan.generated[0].text.Length());
    CHECK(plan.generated[0].text.View().Find("#include \"/r/engine/lib/src/f11.cpp\"\n") !=
          plan.generated[0].text.Length());

    // A split-debug build splits the programs under game/ after the link; the script is an input of the link.
    tree.choices.split_debug_info = true;
    vsebuild::BuildPlan split;
    REQUIRE(vsebuild::PlanBuild(set, tree, vsebuild::ProbeResults(), request, &split, &error));
    const vsebuild::BuildNode* split_link = NodeNamed(split, "link app");
    REQUIRE(split_link != nullptr);
    REQUIRE(split_link->post_commands.Size() == 1);
    CHECK(Joined(split_link->post_commands[0]) == StringView("/r/scripts/split-debug.sh /b/game/app/app"));
    CHECK(split_link->outputs[1] == StringView("/b/game/app/app.debug"));
    bool script_is_input = false;
    for (const Text& in : split_link->inputs)
    {
        script_is_input = script_is_input || in == StringView("/r/scripts/split-debug.sh");
    }
    CHECK(script_is_input);

    // So are the programs under demos/ and benches/.
    for (const char* dir : {"demos/app", "benches/app"})
    {
        for (vsebuild::Target& target : set.targets)
        {
            if (target.name == StringView("app"))
            {
                target.dir = MakeText(dir);
            }
        }
        vsebuild::BuildPlan moved;
        REQUIRE(vsebuild::PlanBuild(set, tree, vsebuild::ProbeResults(), request, &moved, &error));
        const vsebuild::BuildNode* moved_link = NodeNamed(moved, "link app");
        REQUIRE(moved_link != nullptr);
        CHECK(moved_link->post_commands.Size() == 1);
    }
    for (vsebuild::Target& target : set.targets)
    {
        if (target.name == StringView("app"))
        {
            target.dir = MakeText("game/app");
        }
    }
    tree.choices.split_debug_info = false;

    // The plan is the same every time, and its digest changes with a command.
    vsebuild::BuildPlan again;
    REQUIRE(vsebuild::PlanBuild(set, tree, vsebuild::ProbeResults(), request, &again, &error));
    CHECK(vsebuild::PlanDigest(plan) == vsebuild::PlanDigest(again).View());
    CHECK(vsebuild::PlanDigest(plan).Length() == 16);
    tree.defines.Push(MakeText("MORE=1"));
    vsebuild::BuildPlan changed;
    REQUIRE(vsebuild::PlanBuild(set, tree, vsebuild::ProbeResults(), request, &changed, &error));
    CHECK_FALSE(vsebuild::PlanDigest(plan) == vsebuild::PlanDigest(changed).View());
}

TEST_CASE("a plan substitutes ${source} and ${build}, and never merges vendored sources", "[rules]")
{
    vsebuild::TargetSet set;
    vsebuild::ConfiguredTree tree;
    tree.toolchain = LinuxClang();
    tree.flavors.Push(Flavor::Plain);
    tree.choices.unity = true;
    vsebuild::Target vendor;
    vendor.name = MakeText("vend");
    vendor.kind = TargetKind::Library;
    vendor.dir = MakeText("third_party/vend");
    vendor.module = MakeText("vend");
    vendor.zone = Zone::Vendored;
    vendor.sources.Push(vsebuild::Source{MakeText("third_party/vend/a.c"), Language::C, false});
    vendor.sources.Push(vsebuild::Source{MakeText("third_party/vend/b.c"), Language::C, false});
    vendor.flavors.Push(MakeText("plain"));
    vendor.defines.Push(MakeText("FIXTURES=\"${source}/tests/fixtures\""));
    vendor.public_defines.Push(MakeText("OUT=${build}/gen"));
    vendor.options.Push(MakeText("-ffile-prefix-map=${source}/third_party/vend/="));
    set.targets.Push(vse::Move(vendor));
    vsebuild::BuildPlan plan;
    Text error = MakeText("");
    vsebuild::PlanRequest request = Request();
    request.targets.Push(MakeText("vend"));
    REQUIRE(vsebuild::PlanBuild(set, tree, vsebuild::ProbeResults(), request, &plan, &error));
    // Two compiles (no unity file), each with the substituted define and option, then the archive.
    REQUIRE(plan.graph.Size() == 3);
    CHECK(plan.generated.Size() == 0);
    const vsebuild::BuildNode* a = NodeNamed(plan, "compile third_party/vend/a.c");
    REQUIRE(a != nullptr);
    const Text line = Joined(a->command);
    CHECK(line.View().Contains("-DFIXTURES=\"/r/tests/fixtures\""));
    CHECK(line.View().Contains("-DOUT=/b/third_party/vend/gen"));
    CHECK(line.View().Contains("-ffile-prefix-map=/r/third_party/vend/="));
    CHECK_FALSE(line.View().Contains("${"));
}

TEST_CASE("a private link's headers and defines reach the library that names it, not that library's dependents",
          "[rules]")
{
    vsebuild::TargetSet set;
    vsebuild::ConfiguredTree tree;
    tree.toolchain = LinuxClang();
    tree.flavors.Push(Flavor::Plain);
    tree.choices.unity = false;
    auto make = [](const char* name, const char* dir, Zone zone, const char* source, Language language)
    {
        vsebuild::Target t;
        t.name = MakeText(name);
        t.kind = TargetKind::Library;
        t.dir = MakeText(dir);
        t.module = MakeText(name);
        t.zone = zone;
        t.sources.Push(vsebuild::Source{MakeText(source), language, false});
        t.flavors.Push(MakeText("plain"));
        return t;
    };
    vsebuild::Target vend = make("vend", "third_party/vend", Zone::Vendored, "third_party/vend/v.c", Language::C);
    vend.public_include_dirs.Push(MakeText("third_party/vend/include"));
    vend.public_defines.Push(MakeText("VEND_STATIC"));
    vsebuild::Target mid = make("mid", "engine/mid", Zone::Production, "engine/mid/m.cpp", Language::Cxx);
    mid.links.Push(vsebuild::Link{MakeText("vend"), MakeText("test"), true});
    vsebuild::Target open = make("open", "engine/open", Zone::Production, "engine/open/o.cpp", Language::Cxx);
    open.links.Push(vsebuild::Link{MakeText("vend"), MakeText("test"), false});
    vsebuild::Target top = make("top", "engine/top", Zone::Production, "engine/top/t.cpp", Language::Cxx);
    top.links.Push(vsebuild::Link{MakeText("mid"), MakeText("test"), false});
    vsebuild::Target top2 = make("top2", "engine/top2", Zone::Production, "engine/top2/t.cpp", Language::Cxx);
    top2.links.Push(vsebuild::Link{MakeText("open"), MakeText("test"), false});
    set.targets.Push(vse::Move(vend));
    set.targets.Push(vse::Move(mid));
    set.targets.Push(vse::Move(open));
    set.targets.Push(vse::Move(top));
    set.targets.Push(vse::Move(top2));
    vsebuild::BuildPlan plan;
    Text error = MakeText("");
    vsebuild::PlanRequest request = Request();
    for (const char* name : {"top", "top2"})
    {
        request.targets.Push(MakeText(name));
    }
    REQUIRE(vsebuild::PlanBuild(set, tree, vsebuild::ProbeResults(), request, &plan, &error));
    auto line = [&](const char* description)
    {
        const vsebuild::BuildNode* n = NodeNamed(plan, description);
        REQUIRE(n != nullptr);
        return Joined(n->command);
    };
    // The library that names it privately sees it; its dependent does not; a public link passes it on.
    CHECK(line("compile engine/mid/m.cpp").View().Contains("-I/r/third_party/vend/include"));
    CHECK(line("compile engine/mid/m.cpp").View().Contains("-DVEND_STATIC"));
    CHECK_FALSE(line("compile engine/top/t.cpp").View().Contains("vend"));
    CHECK_FALSE(line("compile engine/top/t.cpp").View().Contains("VEND_STATIC"));
    CHECK(line("compile engine/top2/t.cpp").View().Contains("-I/r/third_party/vend/include"));
}

TEST_CASE("a system library repeated along a link is named once, after everything that uses it", "[rules]")
{
    vsebuild::TargetSet set;
    vsebuild::ConfiguredTree tree;
    tree.toolchain = LinuxClang();
    tree.flavors.Push(Flavor::Plain);
    tree.choices.unity = false;
    auto make = [](const char* name, const char* dir, TargetKind kind, const char* source)
    {
        vsebuild::Target t;
        t.name = MakeText(name);
        t.kind = kind;
        t.dir = MakeText(dir);
        t.module = MakeText(name);
        t.zone = Zone::Production;
        t.sources.Push(vsebuild::Source{MakeText(source), Language::Cxx, false});
        t.flavors.Push(MakeText("plain"));
        return t;
    };
    // prog -> first -> second; `first` needs dl, `second` needs m and dl again: dl comes last, as the build writes it.
    vsebuild::Target second = make("second", "engine/second", TargetKind::Library, "engine/second/s.cpp");
    second.system_libs.Push(MakeText("m"));
    second.system_libs.Push(MakeText("dl"));
    vsebuild::Target first = make("first", "engine/first", TargetKind::Library, "engine/first/f.cpp");
    first.system_libs.Push(MakeText("dl"));
    first.links.Push(vsebuild::Link{MakeText("second"), MakeText("test"), false});
    vsebuild::Target prog = make("prog", "game/prog", TargetKind::Program, "game/prog/p.cpp");
    prog.links.Push(vsebuild::Link{MakeText("first"), MakeText("test"), false});
    set.targets.Push(vse::Move(second));
    set.targets.Push(vse::Move(first));
    set.targets.Push(vse::Move(prog));
    vsebuild::ProbeResults probes;
    for (const char* name : {"dl", "m"})
    {
        vsebuild::LibraryProbe p;
        p.name = MakeText(name);
        p.found = true;
        Text item = MakeText("-l");
        item.Append(name);
        p.link_items.Push(vse::Move(item));
        probes.libraries.Push(vse::Move(p));
    }
    vsebuild::BuildPlan plan;
    Text error = MakeText("");
    vsebuild::PlanRequest request = Request();
    request.targets.Push(MakeText("prog"));
    INFO(error.CStr());
    REQUIRE(vsebuild::PlanBuild(set, tree, probes, request, &plan, &error));
    const vsebuild::BuildNode* link = NodeNamed(plan, "link prog");
    REQUIRE(link != nullptr);
    const Text line = Joined(link->command);
    CHECK(line.View().Contains(" -lm -ldl"));
    CHECK_FALSE(line.View().Contains("-ldl -lm"));
}

TEST_CASE("a substituted path has forward slashes, whatever the root's spelling", "[rules]")
{
    vsebuild::TargetSet set;
    vsebuild::ConfiguredTree tree;
    tree.toolchain = LinuxClang();
    tree.flavors.Push(Flavor::Plain);
    vsebuild::Target vendor;
    vendor.name = MakeText("vend");
    vendor.kind = TargetKind::Library;
    vendor.dir = MakeText("third_party/vend");
    vendor.module = MakeText("vend");
    vendor.zone = Zone::Vendored;
    vendor.sources.Push(vsebuild::Source{MakeText("third_party/vend/a.c"), Language::C, false});
    vendor.flavors.Push(MakeText("plain"));
    vendor.defines.Push(MakeText("DIR=\"${source}/x\""));
    set.targets.Push(vse::Move(vendor));
    vsebuild::PlanRequest request = Request();
    request.root = MakeText("C:\\src\\re");
    request.targets.Push(MakeText("vend"));
    vsebuild::BuildPlan plan;
    Text error = MakeText("");
    REQUIRE(vsebuild::PlanBuild(set, tree, vsebuild::ProbeResults(), request, &plan, &error));
    const vsebuild::BuildNode* a = NodeNamed(plan, "compile third_party/vend/a.c");
    REQUIRE(a != nullptr);
    CHECK(Joined(a->command).View().Contains("-DDIR=\"C:/src/re/x\""));
}

TEST_CASE("a plan refuses unknown targets, unknown links and flavors the tree does not build", "[rules]")
{
    vsebuild::TargetSet set;
    vsebuild::ConfiguredTree tree;
    SmallTree(2, &set, &tree);
    Text error = MakeText("");
    vsebuild::PlanRequest request = Request();
    request.targets.Push(MakeText("nothing"));
    vsebuild::BuildPlan plan;
    CHECK_FALSE(vsebuild::PlanBuild(set, tree, vsebuild::ProbeResults(), request, &plan, &error));
    CHECK(error.View().StartsWith("no target named nothing"));

    request.targets.Clear();
    request.targets.Push(MakeText("app_asan"));
    vsebuild::BuildPlan asan;
    CHECK_FALSE(vsebuild::PlanBuild(set, tree, vsebuild::ProbeResults(), request, &asan, &error));
    CHECK(error == StringView("target app is not built in the asan flavor here"));

    // `--flavor all`: every flavor the tree builds, each named target in those it has.
    tree.flavors.Push(Flavor::Asan);
    request.targets.Clear();
    request.targets.Push(MakeText("app"));
    request.flavors.Push(Flavor::Asan);
    vsebuild::BuildPlan named_asan;
    CHECK_FALSE(vsebuild::PlanBuild(set, tree, vsebuild::ProbeResults(), request, &named_asan, &error));
    CHECK(error == StringView("target app is not built in the asan flavor here"));
    request.all_flavors = true;
    vsebuild::BuildPlan all;
    REQUIRE(vsebuild::PlanBuild(set, tree, vsebuild::ProbeResults(), request, &all, &error));
    CHECK(all.outputs.Size() == 2);  // app and lib, plain
    request.flavors.Clear();
    request.flavors.Push(Flavor::Asan);
    vsebuild::BuildPlan none;
    CHECK_FALSE(vsebuild::PlanBuild(set, tree, vsebuild::ProbeResults(), request, &none, &error));
    CHECK(error == StringView("target app is built in none of the flavors asked"));
    request.all_flavors = false;
    request.flavors.Clear();
    request.flavors.Push(Flavor::Plain);

    set.targets[0].links.Push(vsebuild::Link{MakeText("ghost"), MakeText("a rule")});
    request.targets.Clear();
    request.targets.Push(MakeText("app"));
    vsebuild::BuildPlan unknown;
    CHECK_FALSE(vsebuild::PlanBuild(set, tree, vsebuild::ProbeResults(), request, &unknown, &error));
    CHECK(error.View().StartsWith("target app links ghost (a rule)"));
}

TEST_CASE("compile_commands.json has one entry per source with its unit's flags", "[rules]")
{
    vsebuild::TargetSet set;
    vsebuild::ConfiguredTree tree;
    SmallTree(3, &set, &tree);
    List<vsebuild::CompdbEntry> entries;
    vsebuild::CompdbEntries(set, tree, vsebuild::ProbeResults(), Request(), &entries);
    REQUIRE(entries.Size() == 4);  // app's main.cpp and lib's three
    for (const vsebuild::CompdbEntry& e : entries)
    {
        CHECK(e.arguments[e.arguments.Size() - 1] == e.file.View());
    }
    Text json = MakeText("");
    vsebuild::WriteCompdb(entries, "/b", &json);
    CHECK(json.View().StartsWith("[\n  {\"directory\": \"/b\", \"file\": \"/r/game/app/main.cpp\", \"output\": "
                                 "\"/b/game/app/app.dir/unity_0_cxx.cxx.o\", \"arguments\": [\"/usr/bin/clang++\", "
                                 "\"-DENGINE_BUILD_CONFIG=\\\"debug\\\"\""));
    CHECK(json.View().EndsWith("]}\n]\n"));
}

TEST_CASE("a step runs its host program before the target's compiles, and its arguments follow the JIT choice",
          "[rules]")
{
    auto make = [](bool jit, vsebuild::BuildPlan* plan, vsebuild::TargetSet* set)
    {
        vsebuild::ConfiguredTree tree;
        tree.toolchain = LinuxClang();
        tree.flavors.Push(Flavor::Plain);
        tree.choices.unity = false;
        tree.choices.jit = jit;
        vsebuild::Target gen;
        gen.name = MakeText("gen");
        gen.kind = TargetKind::Program;
        gen.dir = MakeText("third_party/v/host");
        gen.module = MakeText("gen");
        gen.zone = Zone::Vendored;
        gen.host = true;
        gen.sources.Push(vsebuild::Source{MakeText("third_party/v/host/gen.c"), Language::C, false});
        gen.flavors.Push(MakeText("plain"));
        vsebuild::Target lib;
        lib.name = MakeText("vlib");
        lib.kind = TargetKind::Library;
        lib.dir = MakeText("third_party/v");
        lib.module = MakeText("vlib");
        lib.zone = Zone::Vendored;
        lib.sources.Push(vsebuild::Source{MakeText("third_party/v/a.c"), Language::C, false});
        lib.generated_sources.Push(MakeText("${build}/gen/vm.S"));
        lib.nojit_public_defines.Push(MakeText("NO_JIT"));
        lib.public_include_dirs.Push(MakeText("${build}/gen"));
        lib.flavors.Push(MakeText("plain"));
        set->targets.Push(vse::Move(gen));
        set->targets.Push(vse::Move(lib));
        vsebuild::Step step;
        step.name = MakeText("vm");
        step.dir = MakeText("third_party/v");
        step.program = MakeText("gen");
        step.target = MakeText("vlib");
        step.arguments.Push(MakeText("-m"));
        step.arguments.Push(MakeText("${jit_arguments}"));
        step.arguments.Push(MakeText("${dir}/in.txt"));
        step.arguments.Push(MakeText("-o"));
        step.arguments.Push(MakeText("${out}"));
        step.jit_arguments.Push(MakeText("-D"));
        step.jit_arguments.Push(MakeText("JIT=${dir}"));
        step.inputs.Push(MakeText("third_party/v/in.txt"));
        step.outputs.Push(MakeText("${build}/gen/vm.S"));
        set->steps.Push(vse::Move(step));
        vsebuild::PlanRequest request = Request();
        request.targets.Push(MakeText("vlib"));
        Text error = MakeText("");
        REQUIRE(vsebuild::PlanBuild(*set, tree, vsebuild::ProbeResults(), request, plan, &error));
    };
    vsebuild::TargetSet set_jit;
    vsebuild::BuildPlan jit;
    make(true, &jit, &set_jit);
    const vsebuild::BuildNode* step = NodeNamed(jit, "generate third_party/v: vm");
    REQUIRE(step != nullptr);
    CHECK(
        Joined(step->command) ==
        StringView(
            "/b/third_party/v/host/gen -m -D JIT=/r/third_party/v /r/third_party/v/in.txt -o /b/third_party/v/gen/vm.S"));
    // The program is an input (a rebuilt program reruns the step), as is each file the step reads.
    CHECK(step->inputs.Size() == 2);
    CHECK(step->inputs[1] == StringView("/b/third_party/v/host/gen"));
    REQUIRE(step->outputs.Size() == 1);
    // The library's compiles wait for what the step writes; the generated source is compiled from the build tree.
    const vsebuild::BuildNode* a = NodeNamed(jit, "compile third_party/v/a.c");
    REQUIRE(a != nullptr);
    REQUIRE(a->order_only.Size() == 1);
    CHECK(a->order_only[0] == StringView("/b/third_party/v/gen/vm.S"));
    CHECK(a->deps == DepsKind::Depfile);
    CHECK_FALSE(Joined(a->command).View().Contains("NO_JIT"));
    CHECK(Joined(a->command).View().Contains("-I/b/third_party/v/gen"));
    CHECK(NodeNamed(jit, "compile /b/third_party/v/gen/vm.S") != nullptr);
    // The host program is built and the step's output has a producer, so the graph orders them.
    CHECK(jit.graph.Producer("/b/third_party/v/gen/vm.S") != vsebuild::BuildGraph::kNoNode);
    vsebuild::TargetSet set_nojit;
    vsebuild::BuildPlan nojit;
    make(false, &nojit, &set_nojit);
    const vsebuild::BuildNode* plain = NodeNamed(nojit, "generate third_party/v: vm");
    REQUIRE(plain != nullptr);
    CHECK(Joined(plain->command) ==
          StringView("/b/third_party/v/host/gen -m /r/third_party/v/in.txt -o /b/third_party/v/gen/vm.S"));
    CHECK(Joined(NodeNamed(nojit, "compile third_party/v/a.c")->command).View().Contains("-DNO_JIT"));
}

TEST_CASE("a step of a group runs only when the group is named, with the programs the probes found", "[rules]")
{
    vsebuild::TargetSet set;
    vsebuild::Target gen;
    gen.name = MakeText("gen");
    gen.kind = TargetKind::Program;
    gen.dir = MakeText("tools/gen");
    gen.module = MakeText("gen");
    gen.sources.Push(vsebuild::Source{MakeText("tools/gen/gen.cpp"), Language::Cxx, false});
    gen.flavors.Push(MakeText("plain"));
    set.targets.Push(vse::Move(gen));
    vsebuild::Step step;
    step.name = MakeText("mint_a");
    step.dir = MakeText("shaders");
    step.program = MakeText("gen");
    step.group = MakeText("shaders");
    step.arguments.Push(MakeText("--tool=${slangc}"));
    step.arguments.Push(MakeText("--version=${slangc_version}"));
    step.arguments.Push(MakeText("${build}/a.inc"));
    step.outputs.Push(MakeText("${build}/a.inc"));
    set.steps.Push(vse::Move(step));
    vsebuild::ConfiguredTree tree;
    tree.toolchain = LinuxClang();
    tree.flavors.Push(Flavor::Plain);
    vsebuild::ProbeResults probes;
    vsebuild::ProgramProbe slangc;
    slangc.name = MakeText("slangc");
    slangc.path = MakeText("/opt/slang/bin/slangc");
    slangc.version = MakeText("2026.18.2");
    probes.programs.Push(vse::Move(slangc));
    probes.slangc = MakeText("/opt/slang/bin/slangc");
    // Named, the group's steps run (and the program they run is built); `all` leaves them out.
    vsebuild::PlanRequest request = Request();
    request.targets.Push(MakeText("shaders"));
    vsebuild::BuildPlan plan;
    Text error = MakeText("");
    REQUIRE(vsebuild::PlanBuild(set, tree, probes, request, &plan, &error));
    const vsebuild::BuildNode* node = NodeNamed(plan, "generate shaders: mint_a");
    REQUIRE(node != nullptr);
    CHECK(Joined(node->command) ==
          StringView("/b/tools/gen/gen --tool=/opt/slang/bin/slangc --version=v2026.18.2 /b/shaders/a.inc"));
    vsebuild::PlanRequest all = Request();
    vsebuild::BuildPlan all_plan;
    REQUIRE(vsebuild::PlanBuild(set, tree, probes, all, &all_plan, &error));
    CHECK(NodeNamed(all_plan, "generate shaders: mint_a") == nullptr);
    // Without slangc the step is refused with the reason, not run with an empty program name.
    vsebuild::BuildPlan refused;
    CHECK_FALSE(vsebuild::PlanBuild(set, tree, vsebuild::ProbeResults(), request, &refused, &error));
    CHECK(error.View().Contains("slangc"));
}

TEST_CASE(
    "an object a step writes is linked as it is, never compiled or listed in compile_commands.json; C programs link with the C compiler",
    "[rules]")
{
    vsebuild::TargetSet set;
    vsebuild::ConfiguredTree tree;
    tree.toolchain = LinuxClang();
    tree.flavors.Push(Flavor::Plain);
    tree.choices.unity = false;
    vsebuild::Target prog;
    prog.name = MakeText("cprog");
    prog.kind = TargetKind::Program;
    prog.dir = MakeText("third_party/c");
    prog.module = MakeText("cprog");
    prog.zone = Zone::Vendored;
    prog.sources.Push(vsebuild::Source{MakeText("third_party/c/main.c"), Language::C, true});
    prog.generated_sources.Push(MakeText("${build}/gen/vm.o"));
    prog.flavors.Push(MakeText("plain"));
    set.targets.Push(vse::Move(prog));
    vsebuild::PlanRequest request = Request();
    request.targets.Push(MakeText("cprog"));
    vsebuild::BuildPlan plan;
    Text error = MakeText("");
    REQUIRE(vsebuild::PlanBuild(set, tree, vsebuild::ProbeResults(), request, &plan, &error));
    CHECK(NodeNamed(plan, "compile /b/third_party/c/gen/vm.o") == nullptr);
    const vsebuild::BuildNode* link = NodeNamed(plan, "link cprog");
    REQUIRE(link != nullptr);
    CHECK(link->command[0] == StringView("/usr/bin/clang"));
    CHECK(Joined(link->command).View().Contains("/b/third_party/c/gen/vm.o"));
    List<vsebuild::CompdbEntry> entries;
    vsebuild::CompdbEntries(set, tree, vsebuild::ProbeResults(), request, &entries);
    REQUIRE(entries.Size() == 1);
    CHECK(entries[0].file == StringView("/r/third_party/c/main.c"));
}

// ---- build_paths.h
// -------------------------------------------------------------------------------------------------------

namespace
{

bool Has(const Text& text, StringView part)
{
    return text.View().Find(part) != text.Length();
}

}  // namespace

TEST_CASE("the paths table: one entry a line, a name once, a kind it knows, and what may follow",
          "[rules][build_paths]")
{
    List<vsebuild::PathEntry> table;
    Text error = MakeText("");
    REQUIRE(
        vsebuild::ParsePathTable("# a comment\n\nA source a/b\nB build t/{flavor}{suffix} wide\nC program tool # note\n"
                                 "D compiler\nE source x prefix=opt=\n",
                                 &table, &error));
    REQUIRE(table.Size() == 5);
    CHECK(table[1].wide);
    CHECK(table[2].value == StringView("tool"));
    CHECK(table[4].prefix == StringView("opt="));
    for (const char* bad : {"A\n", "A source\n", "A nope x\n", "9A source x\n", "A source x\nA build y\n",
                            "A source x extra\n", "A compiler z\n"})
    {
        List<vsebuild::PathEntry> t;
        Text e = MakeText("");
        INFO(bad);
        CHECK_FALSE(vsebuild::ParsePathTable(bad, &t, &e));
        CHECK(Has(e, "line "));
    }
}

TEST_CASE("build_paths.h has a name for each path of the flavor, and leaves out a program that is not there",
          "[rules][build_paths]")
{
    List<vsebuild::PathEntry> table;
    Text error = MakeText("");
    REQUIRE(vsebuild::ParsePathTable("ROOT source .\nFONT source assets/f.ttf\nTMP build tmp/{flavor}{suffix}\n"
                                     "PROG program tool wide\nGONE program missing\nCXX compiler\nSDK sdk\n"
                                     "OPT source s.supp prefix=suppressions=\n",
                                     &table, &error));
    vsebuild::PathValues v;
    v.root = MakeText("C:\\src\\re");
    v.build = MakeText("/b");
    v.flavor = MakeText("asan");
    v.suffix = MakeText("_asan");
    v.compiler = MakeText("/usr/bin/clang++");
    v.programs.Push(MakeText("tool|/b/tools/tool"));
    const Text header = vsebuild::RenderBuildPaths(table, v);
    CHECK(Has(header, "namespace vse::build_paths"));
    CHECK(
        Has(header, "inline constexpr char ROOT[] = \"C:/src/re\";"));  // forward slashes, whatever the root's spelling
    CHECK(Has(header, "FONT[] = \"C:/src/re/assets/f.ttf\";"));
    CHECK(Has(header, "TMP[] = \"/b/tmp/asan_asan\";"));
    CHECK(Has(header, "PROG[] = \"/b/tools/tool\";"));
    CHECK(Has(header, "inline constexpr wchar_t PROG_W[] = L\"/b/tools/tool\";"));
    CHECK_FALSE(Has(header, "GONE"));
    CHECK(Has(header, "CXX[] = \"/usr/bin/clang++\";"));
    CHECK(Has(header, "SDK[] = \"\";"));
    CHECK(Has(header, "OPT[] = \"suppressions=C:/src/re/s.supp\";"));
    v.root = MakeText("/r\"q");
    CHECK(Has(vsebuild::RenderBuildPaths(table, v), "ROOT[] = \"/r\\\"q\";"));  // a quote is escaped
}

TEST_CASE("a plan writes build_paths.h for each flavor and gives it to every target but the vendored ones",
          "[rules][build_paths]")
{
    vsebuild::TargetSet set;
    vsebuild::ConfiguredTree tree;
    SmallTree(2, &set, &tree);
    vsebuild::Target vendored;
    vendored.name = MakeText("vend");
    vendored.kind = TargetKind::Library;
    vendored.dir = MakeText("third_party/vend");
    vendored.zone = Zone::Vendored;
    vendored.sources.Push(vsebuild::Source{MakeText("third_party/vend/v.c"), Language::C, false});
    vendored.flavors.Push(MakeText("plain"));
    set.targets.Push(vse::Move(vendored));
    set.targets[0].links.Push(vsebuild::Link{MakeText("vend"), MakeText("test")});  // app links vend too
    vsebuild::PlanRequest request = Request();
    request.targets.Push(MakeText("app"));
    request.build_paths_table = MakeText("FILE program app\nROOT source .\n");
    vsebuild::BuildPlan plan;
    Text error = MakeText("");
    REQUIRE(vsebuild::PlanBuild(set, tree, vsebuild::ProbeResults(), request, &plan, &error));
    const vsebuild::GeneratedFile* header = nullptr;
    for (const vsebuild::GeneratedFile& g : plan.generated)
    {
        if (g.path == StringView("/b/generated/plain/build_paths.h"))
        {
            header = &g;
        }
    }
    REQUIRE(header != nullptr);
    CHECK(Has(header->text, "FILE[] = \"/b/game/app/app\";"));
    const vsebuild::BuildNode* app = NodeNamed(plan, "compile /b/game/app/app.dir/unity_0_cxx.cxx");
    REQUIRE(app != nullptr);
    CHECK(Has(Joined(app->command), "-I/b/generated/plain"));
    const vsebuild::BuildNode* lib = NodeNamed(plan, "compile /b/engine/lib/lib.dir/unity_0_cxx.cxx");
    REQUIRE(lib != nullptr);
    CHECK(Has(Joined(lib->command), "-I/b/generated/plain"));
    for (usize i = 0; i < plan.graph.Size(); ++i)
    {
        const vsebuild::BuildNode& n = plan.graph.Node(i);
        if (n.description.View().Find("vend") != n.description.Length() && n.description.View().StartsWith("compile"))
        {
            CHECK_FALSE(Has(Joined(n.command), "generated"));
        }
    }
    // A bad table stops the plan and says which file it was.
    request.build_paths_table = MakeText("A nope x\n");
    CHECK_FALSE(vsebuild::PlanBuild(set, tree, vsebuild::ProbeResults(), request, &plan, &error));
    CHECK(Has(error, "build_paths.txt: line 1"));
    // A tree with no table has no header and no include directory.
    request.build_paths_table = MakeText("");
    vsebuild::BuildPlan none;
    REQUIRE(vsebuild::PlanBuild(set, tree, vsebuild::ProbeResults(), request, &none, &error));
    for (const vsebuild::GeneratedFile& g : none.generated)
    {
        CHECK_FALSE(Has(g.path, "build_paths.h"));
    }
}

TEST_CASE("a target that uses another waits for its file, in the flavors that name it", "[rules][build_paths]")
{
    vsebuild::TargetSet set;
    vsebuild::ConfiguredTree tree;
    SmallTree(2, &set, &tree);
    vsebuild::Target tool;
    tool.name = MakeText("tool");
    tool.kind = TargetKind::Program;
    tool.dir = MakeText("tools/tool");
    tool.sources.Push(vsebuild::Source{MakeText("tools/tool/main.cpp"), Language::Cxx, true});
    tool.flavors.Push(MakeText("plain"));
    set.targets.Push(vse::Move(tool));
    set.targets[0].uses.Push(MakeText("tool"));
    vsebuild::PlanRequest request = Request();
    request.targets.Push(MakeText("app"));
    vsebuild::BuildPlan plan;
    Text error = MakeText("");
    REQUIRE(vsebuild::PlanBuild(set, tree, vsebuild::ProbeResults(), request, &plan, &error));
    const vsebuild::BuildNode* link = NodeNamed(plan, "link tool");
    REQUIRE(link != nullptr);  // not linked in by the app: planned because the app uses it
    const vsebuild::BuildNode* app = NodeNamed(plan, "compile /b/game/app/app.dir/unity_0_cxx.cxx");
    REQUIRE(app != nullptr);
    bool waits = false;
    for (const Text& o : app->order_only)
    {
        waits = waits || o == StringView("/b/tools/tool/tool");
    }
    CHECK(waits);
    set.targets[0].uses.Push(MakeText("nothing"));
    CHECK_FALSE(vsebuild::PlanBuild(set, tree, vsebuild::ProbeResults(), request, &plan, &error));
    CHECK(Has(error, "uses nothing, which the scan does not know"));
}

TEST_CASE("a target that uses two programs waits for both and for its own steps", "[rules][build_paths]")
{
    vsebuild::TargetSet set;
    vsebuild::ConfiguredTree tree;
    SmallTree(2, &set, &tree);
    for (const char* name : {"tool_a", "tool_b"})
    {
        vsebuild::Target tool;
        tool.name = MakeText(name);
        tool.kind = TargetKind::Program;
        tool.dir = MakeText("tools/x");
        tool.sources.Push(vsebuild::Source{MakeText("tools/x/main.cpp"), Language::Cxx, true});
        tool.flavors.Push(MakeText("plain"));
        set.targets.Push(vse::Move(tool));
        set.targets[0].uses.Push(MakeText(name));
    }
    vsebuild::PlanRequest request = Request();
    request.targets.Push(MakeText("app"));
    vsebuild::BuildPlan plan;
    Text error = MakeText("");
    REQUIRE(vsebuild::PlanBuild(set, tree, vsebuild::ProbeResults(), request, &plan, &error));
    const vsebuild::BuildNode* app = NodeNamed(plan, "compile /b/game/app/app.dir/unity_0_cxx.cxx");
    REQUIRE(app != nullptr);
    int waits = 0;
    for (const Text& o : app->order_only)
    {
        waits += (o == StringView("/b/tools/x/tool_a") || o == StringView("/b/tools/x/tool_b")) ? 1 : 0;
    }
    CHECK(waits == 2);
}

TEST_CASE("a target's header checks are generated sources that include one public header each", "[rules][header_check]")
{
    vsebuild::TargetSet set;
    vsebuild::ConfiguredTree tree;
    SmallTree(2, &set, &tree);
    set.targets[0].header_check_files.Push(MakeText("engine/rhi/format.h"));
    set.targets[0].header_check_files.Push(MakeText("engine/rhi/handle_pool.h"));
    vsebuild::PlanRequest request = Request();
    request.targets.Push(MakeText("app"));
    vsebuild::BuildPlan plan;
    Text error = MakeText("");
    REQUIRE(vsebuild::PlanBuild(set, tree, vsebuild::ProbeResults(), request, &plan, &error));
    int found = 0;
    for (const vsebuild::GeneratedFile& g : plan.generated)
    {
        if (g.path == StringView("/b/game/app/header_check_format.cpp"))
        {
            CHECK(g.text == StringView("#include \"rhi/format.h\"\n"));  // the path under engine/
            ++found;
        }
        if (g.path == StringView("/b/game/app/header_check_handle_pool.cpp"))
        {
            CHECK(g.text == StringView("#include \"rhi/handle_pool.h\"\n"));
            ++found;
        }
    }
    CHECK(found == 2);
    const vsebuild::BuildNode* check = NodeNamed(plan, "compile /b/game/app/header_check_format.cpp");
    REQUIRE(check != nullptr);  // each one is a translation unit of its own, not merged into a unity batch
    CHECK(Has(Joined(check->command), "/b/game/app/header_check_format.cpp"));
}

TEST_CASE("compile-fail targets become one test per source and case, the control first", "[rules][compile_fail]")
{
    vsebuild::TargetSet set;
    vsebuild::ConfiguredTree tree;
    SmallTree(1, &set, &tree);
    vsebuild::Target& t = set.targets[0];
    t.kind = vsebuild::TargetKind::CompileFail;
    t.dir = MakeText("tests/ecs");
    t.sources.Clear();
    vsebuild::Source s;
    s.path = MakeText("tests/ecs/compile_fail/query_terms.cpp");
    s.language = vsebuild::Language::Cxx;
    s.entry = false;
    t.sources.Push(vse::Move(s));
    t.cases.Push(MakeText("0"));
    t.cases.Push(MakeText("1"));
    vsebuild::PlanRequest request = Request();
    vsebuild::CompileFailTests(tree, request, &set);
    REQUIRE(set.tests.Size() == 2);
    CHECK(set.tests[0].name.View() == StringView("ecs_query_terms_case_0"));
    CHECK(set.tests[1].name.View() == StringView("ecs_query_terms_case_1"));
    bool has_case = false;
    bool has_syntax = false;
    for (const Text& a : set.tests[1].arguments)
    {
        has_case = has_case || a.View() == StringView("-DCASE=1");
        has_syntax = has_syntax || a.View() == StringView("-fsyntax-only");
    }
    CHECK(has_case);
    CHECK(has_syntax);
    // the control must compile: only the other cases look for a diagnostic
    CHECK(set.tests[0].items.Size() == 0);
    CHECK(set.tests[1].items.Size() == 1);
}

TEST_CASE("a shared library links its libraries whole and names the export list", "[rules][shared]")
{
    vsebuild::TargetSet set;
    vsebuild::ConfiguredTree tree;
    SmallTree(2, &set, &tree);
    tree.choices.shared = true;
    set.targets[0].kind = TargetKind::Module;
    set.targets[0].whole_archive = true;
    set.targets[0].shared_only = true;
    set.targets[0].exports = MakeText("abi/engine.exports");
    vsebuild::PlanRequest request = Request();
    request.exports.Push(vsebuild::ExportList{
        MakeText("abi/engine.exports"), MakeText("# the list\nversion 2.1\nstatus unreleased\nengine_get_api\n")});
    vsebuild::BuildPlan plan;
    Text error = MakeText("");
    REQUIRE(vsebuild::PlanBuild(set, tree, vsebuild::ProbeResults(), request, &plan, &error));
    const vsebuild::BuildNode* link = NodeNamed(plan, "link app");
    REQUIRE(link != nullptr);
    const Text command = Joined(link->command);
    CHECK(Has(command, "-shared"));
    CHECK(Has(command, "-Xlinker --version-script=/b/game/app/app.dir/exports.map"));
    CHECK(Has(command, "-Xlinker --push-state -Xlinker --whole-archive /b/engine/lib/liblib.a -Xlinker --pop-state"));
    bool found = false;
    for (const vsebuild::GeneratedFile& g : plan.generated)
    {
        if (g.path == StringView("/b/game/app/app.dir/exports.map"))
        {
            found = true;
            CHECK(g.text.View().Find("ENGINE_2 {") != g.text.Length());
            CHECK(g.text.View().Find("    engine_get_api;\n") != g.text.Length());
            CHECK(g.text.View().Find("local:\n    *;") != g.text.Length());
        }
    }
    CHECK(found);
    // The name the library records for itself (the soname) is a symlink beside the file: a program linked against it
    // asks the loader for that name.
    REQUIRE(link->post_commands.Size() == 1);
    CHECK(Joined(link->post_commands[0]) == StringView("/bin/ln -sfn libapp.so /b/game/app/libapp.so.2"));
    // The other platforms' forms: the .def of Windows, the symbol list of macOS, and their whole-archive options.
    tree.toolchain = WindowsMsvc();
    vsebuild::BuildPlan windows;
    REQUIRE(vsebuild::PlanBuild(set, tree, vsebuild::ProbeResults(), request, &windows, &error));
    bool def = false;
    for (const vsebuild::GeneratedFile& g : windows.generated)
    {
        if (g.path.View().EndsWith("exports.def"))
        {
            def = true;
            CHECK(g.text.View().StartsWith("; Generated"));
            CHECK(g.text.View().Find("EXPORTS\nengine_get_api\n") != g.text.Length());
        }
    }
    CHECK(def);
    const vsebuild::BuildNode* wlink = NodeNamed(windows, "link app");
    REQUIRE(wlink != nullptr);
    CHECK(Has(Joined(wlink->command), "/DEF:"));
    CHECK(Has(Joined(wlink->command), "/WHOLEARCHIVE:"));
    tree.toolchain = MacosClang();
    vsebuild::BuildPlan mac;
    REQUIRE(vsebuild::PlanBuild(set, tree, vsebuild::ProbeResults(), request, &mac, &error));
    const vsebuild::BuildNode* mlink = NodeNamed(mac, "link app");
    REQUIRE(mlink != nullptr);
    CHECK(Has(Joined(mlink->command), "-dynamiclib"));
    CHECK(Has(Joined(mlink->command), "-Wl,-exported_symbols_list,/b/game/app/app.dir/exports.exported_symbols"));
    CHECK(Has(Joined(mlink->command), "-Wl,-force_load,/b/engine/lib/liblib.a"));
    bool list = false;
    for (const vsebuild::GeneratedFile& g : mac.generated)
    {
        if (g.path.View().EndsWith(".exported_symbols"))
        {
            list = true;
            CHECK(g.text == StringView("_engine_get_api\n"));
        }
    }
    CHECK(list);
    tree.toolchain = LinuxClang();
    // A tree that is not shared has no such target: building it by name is refused, and a build of everything leaves it
    // out.
    tree.choices.shared = false;
    request.targets.Push(MakeText("app"));
    vsebuild::BuildPlan refused;
    CHECK_FALSE(vsebuild::PlanBuild(set, tree, vsebuild::ProbeResults(), request, &refused, &error));
}

TEST_CASE("a define names the file of another target, and a program links a shared library by file", "[rules][shared]")
{
    vsebuild::TargetSet set;
    vsebuild::ConfiguredTree tree;
    SmallTree(2, &set, &tree);
    tree.choices.shared = true;
    vsebuild::Target plugin;
    plugin.name = MakeText("plug");
    plugin.kind = TargetKind::Module;
    plugin.dir = MakeText("engine/plug");
    plugin.module = MakeText("plug");
    plugin.sources.Push(vsebuild::Source{MakeText("engine/plug/plug.cpp"), Language::Cxx, false});
    plugin.flavors.Push(MakeText("plain"));
    set.targets.Push(vse::Move(plugin));
    set.targets[0].defines.Push(MakeText("PLUGIN_PATH=\"${file:plug}\""));
    set.targets[0].defines.Push(MakeText("PLUGIN_NAME=\"${filename:plug}\""));
    set.targets[0].shared_links.Push(MakeText("plug"));
    tree.flavors.Push(Flavor::Asan);
    vsebuild::PlanRequest request = Request();
    request.targets.Push(MakeText("app"));
    vsebuild::BuildPlan plan;
    Text error = MakeText("");
    REQUIRE(vsebuild::PlanBuild(set, tree, vsebuild::ProbeResults(), request, &plan, &error));
    const vsebuild::BuildNode* compile = nullptr;
    for (usize i = 0; i < plan.graph.Size(); ++i)
    {
        if (plan.graph.Node(i).description.View().StartsWith("compile") &&
            plan.graph.Node(i).outputs[0].View().Contains("/app.dir/"))
        {
            compile = &plan.graph.Node(i);
        }
    }
    REQUIRE(compile != nullptr);
    // The plugin has no asan build: the plain file is named, in whatever flavor the host compiles.
    CHECK(Has(Joined(compile->command), "PLUGIN_PATH=\"/b/engine/plug/libplug.so\""));
    CHECK(Has(Joined(compile->command), "PLUGIN_NAME=\"libplug.so\""));
    // The host's compile waits for the file its define names.
    bool ordered = false;
    for (const Text& o : compile->order_only)
    {
        ordered = ordered || o.View() == StringView("/b/engine/plug/libplug.so");
    }
    CHECK(ordered);
    const vsebuild::BuildNode* link = NodeNamed(plan, "link app");
    REQUIRE(link != nullptr);
    CHECK(Has(Joined(link->command), "/b/engine/plug/libplug.so -Wl,-rpath,/b/engine/plug"));
    bool waits = false;
    for (const Text& in : link->inputs)
    {
        waits = waits || in.View() == StringView("/b/engine/plug/libplug.so");
    }
    CHECK(waits);
    // Only a module target can be linked this way.
    set.targets[0].shared_links.Clear();
    set.targets[0].shared_links.Push(MakeText("lib"));
    vsebuild::BuildPlan refused;
    CHECK_FALSE(vsebuild::PlanBuild(set, tree, vsebuild::ProbeResults(), request, &refused, &error));
    CHECK(Has(error, "which is not a module target"));
}

TEST_CASE("a test argument asks for the compile flags and the link line of a program", "[rules]")
{
    vsebuild::TargetSet set;
    vsebuild::ConfiguredTree tree;
    SmallTree(2, &set, &tree);
    vsebuild::TestSpec spec;
    spec.name = MakeText("uses_settings");
    spec.dir = MakeText("game/app");
    spec.program = MakeText("tool");
    spec.arguments.Push(MakeText("first"));
    spec.arguments.Push(MakeText("${compile_flags:app}"));
    spec.arguments.Push(MakeText("${link_args:app}"));
    set.tests.Push(vse::Move(spec));
    Text error = MakeText("");
    REQUIRE(vsebuild::ExpandPlanArguments(tree, vsebuild::ProbeResults(), Request(), &set, &error));
    bool define = false;
    bool library = false;
    bool group = false;
    for (usize i = 0; i + 1 < set.tests[0].arguments.Size(); ++i)
    {
        const StringView flag = set.tests[0].arguments[i].View();
        const StringView value = set.tests[0].arguments[i + 1].View();
        define = define || (flag == StringView("--flag") && value == StringView("-DLIB_STATIC=1"));
        library = library || (flag == StringView("--link") && value == StringView("/b/engine/lib/liblib.a"));
        group = group || (flag == StringView("--link") && value == StringView("-Wl,--start-group"));
    }
    CHECK(set.tests[0].arguments[0] == StringView("first"));
    CHECK(define);
    CHECK(library);
    CHECK(group);  // a Linux link line puts the archives in one group
    // The source file, the object and the depfile are not flags.
    for (const Text& a : set.tests[0].arguments)
    {
        CHECK_FALSE(a.View().EndsWith(".o"));
        CHECK_FALSE(a.View() == StringView("-MD"));
    }
    set.tests[0].arguments.Push(MakeText("${link_args:nothing}"));
    CHECK_FALSE(vsebuild::ExpandPlanArguments(tree, vsebuild::ProbeResults(), Request(), &set, &error));
    CHECK(Has(error, "names no program target"));
}

TEST_CASE("Every output a build plans is a known output, the copied ASan runtimes too", "[rules]")
{
    // A build forgets the records of outputs that are not known: one left out runs its command again every time.
    vsebuild::TargetSet set;
    vsebuild::ConfiguredTree tree;
    SmallTree(2, &set, &tree);
    tree.toolchain = WindowsMsvc();
    tree.flavors.Push(Flavor::Asan);
    for (vsebuild::Target& t : set.targets)
    {
        t.flavors.Push(MakeText("asan"));
    }
    vsebuild::PlanRequest request = Request();
    request.flavors.Push(Flavor::Asan);
    vsebuild::BuildPlan plan;
    Text error = MakeText("");
    REQUIRE(vsebuild::PlanBuild(set, tree, vsebuild::ProbeResults(), request, &plan, &error));
    vsebuild::List<Text> known;
    vsebuild::KnownOutputs(set, tree, request, &known);
    usize runtimes = 0;
    for (usize i = 0; i < plan.graph.Size(); ++i)
    {
        const vsebuild::BuildNode& n = plan.graph.Node(i);
        if (n.outputs.Size() == 0)
        {
            continue;
        }
        runtimes += n.outputs[0].View().EndsWith(".dll") && n.outputs[0].View().Contains("clang_rt") ? 1 : 0;
        bool found = false;
        for (const Text& o : known)
        {
            found = found || o.View() == n.outputs[0].View();
        }
        INFO(n.outputs[0].CStr());
        CHECK(found);
    }
    CHECK(runtimes == 2);
}

TEST_CASE("clean takes the files MSVC leaves beside an object and a program", "[rules]")
{
    vsebuild::TargetSet set;
    vsebuild::ConfiguredTree tree;
    SmallTree(2, &set, &tree);
    tree.toolchain = WindowsMsvc();
    vsebuild::PlanRequest request = Request();
    vsebuild::BuildPlan plan;
    Text error = MakeText("");
    REQUIRE(vsebuild::PlanBuild(set, tree, vsebuild::ProbeResults(), request, &plan, &error));
    vsebuild::List<Text> candidates;
    vsebuild::CleanCandidates(plan, &candidates);
    auto listed = [&candidates](StringView path, StringView extension)
    {
        Text wanted = MakeText(path);
        wanted.Append(extension);
        for (const Text& c : candidates)
        {
            if (c.View() == wanted.View())
            {
                return true;
            }
        }
        return false;
    };
    usize objects = 0;
    usize programs = 0;
    for (usize i = 0; i < plan.graph.Size(); ++i)
    {
        for (const Text& o : plan.graph.Node(i).outputs)
        {
            const StringView path = o.View();
            if (path.EndsWith(".obj"))
            {
                ++objects;
                CHECK(listed(path, ".pdb"));  // the compile's /Fd file
            }
            if (path.EndsWith(".exe"))
            {
                ++programs;
                for (const char* extension : {".pdb", ".ilk", ".exp", ".lib"})
                {
                    CHECK(listed(path.Substring(0, path.Length() - 4), extension));
                }
            }
        }
    }
    CHECK(objects > 0);
    CHECK(programs > 0);
}
