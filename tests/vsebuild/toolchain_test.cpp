// The compiler discovery (tools/vsebuild/toolchain) against recorded machines (fixtures/toolchain, fake_host.h), and
// the configurations, choices and sanitizer probes of `vsebuild configure` (configurations.h).
#include "configurations.h"
#include "fake_host.h"
#include "toolchain/toolchain.h"

#include <catch2/catch_test_macros.hpp>

namespace
{

using vse::StringView;
using vsebuild::CompilerFamily;
using vsebuild::List;
using vsebuild::MakeText;
using vsebuild::Platform;
using vsebuild::Text;
using vsebuild::Toolchain;
using vsebuild::ToolchainRequest;
using vsebuild::test::FakeHost;
using vsebuild::test::LoadFixture;

const StringView
    kMsvcBin = "C:/Program Files (x86)/Microsoft Visual Studio/18/BuildTools/VC/Tools/MSVC/14.51.36231/bin/Hostx64/x64";

bool Has(const List<Text>& list, StringView wanted)
{
    for (const Text& t : list)
    {
        if (t == wanted)
        {
            return true;
        }
    }
    return false;
}

bool Says(const Text& text, StringView part)
{
    return text.View().Contains(part);
}

ToolchainRequest Request(Platform platform)
{
    ToolchainRequest r;
    r.platform = platform;
    return r;
}

ToolchainRequest Request(Platform platform, CompilerFamily family)
{
    ToolchainRequest r;
    r.platform = platform;
    r.family = family;
    r.family_given = true;
    return r;
}

}  // namespace

TEST_CASE("Versions: parsed from compiler output, compared as numbers", "[vsebuild][toolchain]")
{
    vsebuild::Version v;
    REQUIRE(vsebuild::ParseVersion("23.1.5 (tags)", &v));
    CHECK((v.major == 23 && v.minor == 1 && v.patch == 5));
    REQUIRE(vsebuild::ParseVersion("19", &v));
    CHECK((v.major == 19 && v.minor == 0 && v.patch == 0));
    CHECK_FALSE(vsebuild::ParseVersion("v1", &v));
    CHECK(vsebuild::CompareDottedVersions("10.0.26100.0", "10.0.9200.0") > 0);
    CHECK(vsebuild::CompareDottedVersions("23", "9") > 0);
    CHECK(vsebuild::CompareDottedVersions("1.4.363.0", "1.4.99.0") > 0);
    CHECK(vsebuild::CompareDottedVersions("1.4", "1.4.0") < 0);
    CHECK(vsebuild::CompareDottedVersions("1.4.0", "1.4.0") == 0);
}

TEST_CASE("Linux: Clang when installed, with LLVM's archiver beside it", "[vsebuild][toolchain]")
{
    FakeHost host;
    LoadFixture("linux.txt", &host);
    Toolchain t;
    Text error = MakeText("");
    REQUIRE(vsebuild::DiscoverToolchain(Request(Platform::Linux), &host, &t, &error));
    CHECK(t.family == CompilerFamily::Clang);
    CHECK((t.version.major == 23 && t.version.minor == 1 && t.version.patch == 5));
    CHECK(t.cxx == "/usr/bin/clang++");
    CHECK(t.cc == "/usr/bin/clang");
    CHECK(t.archiver == "/usr/bin/llvm-ar");
    CHECK(t.linker == "/usr/bin/clang++");
    CHECK(t.can_run);
}

TEST_CASE("Linux: --compiler=gcc picks GCC, its version from -dumpfullversion, the system ar", "[vsebuild][toolchain]")
{
    FakeHost host;
    LoadFixture("linux.txt", &host);
    Toolchain t;
    Text error = MakeText("");
    REQUIRE(vsebuild::DiscoverToolchain(Request(Platform::Linux, CompilerFamily::Gcc), &host, &t, &error));
    CHECK(t.family == CompilerFamily::Gcc);
    CHECK((t.version.major == 16 && t.version.minor == 2 && t.version.patch == 1));
    CHECK(t.cxx == "/usr/bin/g++");
    CHECK(t.cc == "/usr/bin/gcc");
    CHECK(t.archiver == "/usr/bin/ar");
}

TEST_CASE("Linux: GCC when no Clang is installed; an error when neither is", "[vsebuild][toolchain]")
{
    {
        FakeHost host;
        LoadFixture("linux.txt", &host, "nofile /usr/bin/clang++\n");
        Toolchain t;
        Text error = MakeText("");
        REQUIRE(vsebuild::DiscoverToolchain(Request(Platform::Linux), &host, &t, &error));
        CHECK(t.family == CompilerFamily::Gcc);
    }
    {
        FakeHost host;
        LoadFixture("linux.txt", &host, "nofile /usr/bin/clang++\nnofile /usr/bin/g++\n");
        Toolchain t;
        Text error = MakeText("");
        CHECK_FALSE(vsebuild::DiscoverToolchain(Request(Platform::Linux), &host, &t, &error));
        CHECK(Says(error, "no C++ compiler on PATH"));
    }
    {
        // Asked for Clang, which is missing: no fallback.
        FakeHost host;
        LoadFixture("linux.txt", &host, "nofile /usr/bin/clang\n");
        Toolchain t;
        Text error = MakeText("");
        CHECK_FALSE(vsebuild::DiscoverToolchain(Request(Platform::Linux, CompilerFamily::Clang), &host, &t, &error));
        CHECK(Says(error, "no clang++ and clang"));
    }
}

TEST_CASE("Linux: a compiler older than BUILD.md's minimum is refused with both versions", "[vsebuild][toolchain]")
{
    FakeHost host;
    LoadFixture("linux.txt", &host, "run /usr/bin/clang++ | --version => 0 | clang version 15.0.7\n");
    Toolchain t;
    Text error = MakeText("");
    CHECK_FALSE(vsebuild::DiscoverToolchain(Request(Platform::Linux), &host, &t, &error));
    INFO(error.CStr());
    CHECK(Says(error, "15.0.7"));
    CHECK(Says(error, "18.0.0 or newer"));
}

TEST_CASE("Linux: CXX and CC name the compilers when set; relative PATH entries are skipped", "[vsebuild][toolchain]")
{
    FakeHost host;
    LoadFixture("linux.txt", &host,
                "env CXX=g++\nfile relative/bin/g++\nfile /usr/local/bin/gcc-16\nenv CC=/usr/local/bin/gcc-16\n");
    Toolchain t;
    Text error = MakeText("");
    REQUIRE(vsebuild::DiscoverToolchain(Request(Platform::Linux), &host, &t, &error));
    CHECK(t.family == CompilerFamily::Gcc);
    CHECK(t.cxx == "/usr/bin/g++");  // not relative/bin/g++
    CHECK(t.cc == "/usr/local/bin/gcc-16");
}

TEST_CASE("Linux: a relative CXX is refused (the tree would depend on where configure ran)", "[vsebuild][toolchain]")
{
    FakeHost host;
    LoadFixture("linux.txt", &host, "env CXX=tc/clang++\nfile tc/clang++\n");
    Toolchain t;
    Text error = MakeText("");
    CHECK_FALSE(vsebuild::DiscoverToolchain(Request(Platform::Linux), &host, &t, &error));
    CHECK(Says(error, "give an absolute path"));
}

TEST_CASE("Windows: cl's version is read from a translated banner", "[vsebuild][toolchain]")
{
    const vse::Array<const char*, 2> banners = {{
        "Compilateur d'optimisation Microsoft (R) C/C++ version 19.51.36231 pour x64",
        "\xe7\x94\xa8\xe4\xba\x8e x64 \xe7\x9a\x84 Microsoft (R) C/C++ \xe4\xbc\x98\xe5\x8c\x96\xe7\xbc\x96\xe8\xaf\x91\xe5\x99\xa8 "
        "19.51.36231 \xe7\x89\x88",
    }};
    for (const char* banner : banners)
    {
        Text line = MakeText("run ");
        line.Append(kMsvcBin);
        line.Append("/cl.exe => 2 | ");
        line.Append(banner);
        line.Append("\n");
        FakeHost host;
        LoadFixture("windows.txt", &host, line);
        Toolchain t;
        Text error = MakeText("");
        REQUIRE(vsebuild::DiscoverToolchain(Request(Platform::Windows, CompilerFamily::Msvc), &host, &t, &error));
        CHECK((t.version.major == 19 && t.version.minor == 51 && t.version.patch == 36231));
    }
}

TEST_CASE("A configuration for another system is refused", "[vsebuild][toolchain]")
{
    FakeHost host;
    LoadFixture("linux.txt", &host);
    Toolchain t;
    Text error = MakeText("");
    CHECK_FALSE(vsebuild::DiscoverToolchain(Request(Platform::Windows), &host, &t, &error));
    CHECK(Says(error, "cannot configure a windows configuration on this linux machine"));
}

TEST_CASE("Windows: MSVC through vswhere, the newest complete SDK, include and library directories as flags",
          "[vsebuild][toolchain]")
{
    FakeHost host;
    LoadFixture("windows.txt", &host);
    Toolchain t;
    Text error = MakeText("");
    REQUIRE(vsebuild::DiscoverToolchain(Request(Platform::Windows, CompilerFamily::Msvc), &host, &t, &error));
    INFO(error.CStr());
    Text cl = MakeText(kMsvcBin);
    cl.Append("/cl.exe");
    CHECK(t.cxx == cl.View());
    CHECK((t.version.major == 19 && t.version.minor == 51 && t.version.patch == 36231));
    CHECK(t.windows_sdk_version == "10.0.26100.0");  // 10.0.99999.0 has no libraries
    CHECK(t.windows_sdk_dir == "C:/Program Files (x86)/Windows Kits/10");
    CHECK(Has(t.compile_flags, "/external:IC:/Program Files (x86)/Microsoft Visual Studio/18/BuildTools/VC/Tools/MSVC/"
                               "14.51.36231/include"));
    CHECK(Has(t.compile_flags, "/external:IC:/Program Files (x86)/Windows Kits/10/Include/10.0.26100.0/ucrt"));
    CHECK(Has(t.compile_flags, "/external:IC:/Program Files (x86)/Windows Kits/10/Include/10.0.26100.0/winrt"));
    CHECK(Has(t.compile_flags, "/external:W0"));
    CHECK(Has(t.link_flags, "/LIBPATH:C:/Program Files (x86)/Windows Kits/10/Lib/10.0.26100.0/um/x64"));
    CHECK(Has(t.resource_flags, "/IC:/Program Files (x86)/Windows Kits/10/Include/10.0.26100.0/shared"));
    CHECK(t.resource_compiler == "C:/Program Files (x86)/Windows Kits/10/bin/10.0.26100.0/x64/rc.exe");
    CHECK(Has(t.runtime_dirs, kMsvcBin));
    CHECK(t.vulkan_sdk == "C:/VulkanSDK/1.4.363.0");  // the newest by number, not by text
}

TEST_CASE("Windows: clang-cl from Program Files, compiler-rt of the newest LLVM, /imsvc", "[vsebuild][toolchain]")
{
    FakeHost host;
    LoadFixture("windows.txt", &host);
    Toolchain t;
    Text error = MakeText("");
    REQUIRE(vsebuild::DiscoverToolchain(Request(Platform::Windows, CompilerFamily::ClangCl), &host, &t, &error));
    CHECK(t.family == CompilerFamily::ClangCl);
    CHECK(t.cxx == "C:/Program Files/LLVM/bin/clang-cl.exe");
    CHECK(t.linker == "C:/Program Files/LLVM/bin/lld-link.exe");
    CHECK(t.archiver == "C:/Program Files/LLVM/bin/llvm-lib.exe");
    CHECK(Has(t.link_libraries, "C:/Program Files/LLVM/lib/clang/23/lib/windows/clang_rt.builtins-x86_64.lib"));
    CHECK(Has(t.compile_flags, "/imsvcC:/Program Files (x86)/Windows Kits/10/Include/10.0.26100.0/um"));
    CHECK_FALSE(Has(t.compile_flags, "/external:W0"));
}

TEST_CASE("Windows: the LLVM installer's registry key comes before Program Files", "[vsebuild][toolchain]")
{
    FakeHost host;
    LoadFixture("windows.txt", &host,
                "registry HKLM\\SOFTWARE\\LLVM\\LLVM | = D:\\LLVM\n"
                "file D:/LLVM/bin/clang-cl.exe\nfile D:/LLVM/bin/lld-link.exe\n"
                "file D:/LLVM/lib/clang/24/lib/windows/clang_rt.builtins-x86_64.lib\n"
                "run D:/LLVM/bin/clang-cl.exe | --version => 0 | clang version 24.0.1\n");
    Toolchain t;
    Text error = MakeText("");
    REQUIRE(vsebuild::DiscoverToolchain(Request(Platform::Windows, CompilerFamily::ClangCl), &host, &t, &error));
    CHECK(t.cxx == "D:/LLVM/bin/clang-cl.exe");
    CHECK(t.version.major == 24);
}

TEST_CASE("Windows: no Visual Studio, no SDK, no clang-cl: each says what to install or set", "[vsebuild][toolchain]")
{
    struct Case
    {
        const char* lines;
        CompilerFamily family;
        const char* message;
    };
    const vse::Array<Case, 5> cases = {{
        {"nofile C:/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe\n", CompilerFamily::Msvc,
         "ENGINE_VS_INSTALL_DIR"},
        {"run C:/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe | -latest => 0 | \n",
         CompilerFamily::Msvc, "found no Visual Studio with the C++ x64 tools"},
        {"registry HKLM\\SOFTWARE\\Microsoft\\Windows Kits\\Installed Roots | KitsRoot10 = D:\\Nothing\n",
         CompilerFamily::Msvc, "ENGINE_WINDOWS_SDK_DIR"},
        {"nofile C:/Program Files (x86)/Windows Kits/10/bin/10.0.26100.0/x64/rc.exe\n", CompilerFamily::Msvc,
         "rc.exe not found"},
        {"nofile C:/Program Files/LLVM/bin/clang-cl.exe\n", CompilerFamily::ClangCl, "ENGINE_LLVM_DIR"},
    }};
    for (const Case& c : cases)
    {
        FakeHost host;
        LoadFixture("windows.txt", &host, c.lines);
        Toolchain t;
        Text error = MakeText("");
        CHECK_FALSE(vsebuild::DiscoverToolchain(Request(Platform::Windows, c.family), &host, &t, &error));
        INFO(error.CStr());
        CHECK(Says(error, c.message));
    }
}

TEST_CASE("Windows: the overrides replace the search; ENGINE_VULKAN_SDK beats VULKAN_SDK", "[vsebuild][toolchain]")
{
    FakeHost host;
    LoadFixture("windows.txt", &host,
                "env ENGINE_WINDOWS_SDK_VERSION=10.0.22621.0\nenv VULKAN_SDK=C:\\VulkanSDK\\1.3.290.0\n");
    ToolchainRequest request = Request(Platform::Windows, CompilerFamily::Msvc);
    request.vs_install_dir = MakeText("C:\\Program Files (x86)\\Microsoft Visual Studio\\18\\BuildTools\\");
    request.vulkan_sdk = MakeText("C:/VulkanSDK/1.4.99.0");
    Toolchain t;
    Text error = MakeText("");
    REQUIRE(vsebuild::DiscoverToolchain(request, &host, &t, &error));
    CHECK(t.windows_sdk_version == "10.0.22621.0");
    CHECK(t.vulkan_sdk == "C:/VulkanSDK/1.4.99.0");
    for (const Text& call : host.Calls())
    {
        CHECK_FALSE(Says(call, "vswhere"));  // the installation was given
    }
}

TEST_CASE("Windows: a Developer Command Prompt for another toolset stops the configure, unless overridden",
          "[vsebuild][toolchain]")
{
    {
        FakeHost host;
        LoadFixture(
            "windows.txt", &host,
            "env VCToolsInstallDir=C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Tools\\MSVC\\"
            "14.40.33807\\\n");
        Toolchain t;
        Text error = MakeText("");
        CHECK_FALSE(vsebuild::DiscoverToolchain(Request(Platform::Windows, CompilerFamily::Msvc), &host, &t, &error));
        CHECK(Says(error, "Configure from a plain shell"));
    }
    {
        // The prompt of the same toolset (other case, backslashes, a trailing one) is fine.
        FakeHost host;
        LoadFixture(
            "windows.txt", &host,
            "env VCToolsInstallDir=c:\\program files (x86)\\Microsoft Visual Studio\\18\\BuildTools\\VC\\Tools\\"
            "MSVC\\14.51.36231\\\nenv WindowsSDKVersion=10.0.26100.0\\\n");
        Toolchain t;
        Text error = MakeText("");
        CHECK(vsebuild::DiscoverToolchain(Request(Platform::Windows, CompilerFamily::Msvc), &host, &t, &error));
    }
    {
        FakeHost host;
        LoadFixture("windows.txt", &host, "env WindowsSDKVersion=10.0.22621.0\\\n");
        ToolchainRequest request = Request(Platform::Windows, CompilerFamily::Msvc);
        request.windows_sdk_version = MakeText("10.0.26100.0");
        Toolchain t;
        Text error = MakeText("");
        REQUIRE(vsebuild::DiscoverToolchain(request, &host, &t, &error));
        REQUIRE(t.notes.Size() == 1);
        CHECK(Says(t.notes[0], "the override selects 10.0.26100.0"));
    }
}

TEST_CASE("macOS: Apple clang through xcrun, the SDK, -arch and the deployment target", "[vsebuild][toolchain]")
{
    FakeHost host;
    LoadFixture("macos.txt", &host);
    ToolchainRequest request = Request(Platform::Macos, CompilerFamily::AppleClang);
    request.arch = vsebuild::Arch::X64;
    Toolchain t;
    Text error = MakeText("");
    REQUIRE(vsebuild::DiscoverToolchain(request, &host, &t, &error));
    CHECK(t.family == CompilerFamily::AppleClang);
    CHECK(t.version.major == 17);
    CHECK(t.cxx == "/Library/Developer/CommandLineTools/usr/bin/clang++");  // not MacPorts' clang first on PATH
    CHECK(t.sysroot == "/Library/Developer/CommandLineTools/SDKs/MacOSX15.5.sdk");
    CHECK(t.dsymutil == "/Library/Developer/CommandLineTools/usr/bin/dsymutil");
    CHECK(Has(t.compile_flags, "x86_64"));
    CHECK(Has(t.compile_flags, "-mmacosx-version-min=13.3"));
    CHECK(Has(t.link_flags, "-isysroot"));
    CHECK(t.can_run);
}

TEST_CASE("macOS: arm64 is compile-only on an Intel Mac and runs on Apple silicon", "[vsebuild][toolchain]")
{
    ToolchainRequest request = Request(Platform::Macos, CompilerFamily::AppleClang);
    request.arch = vsebuild::Arch::Arm64;
    {
        FakeHost host;
        LoadFixture("macos.txt", &host);
        Toolchain t;
        Text error = MakeText("");
        REQUIRE(vsebuild::DiscoverToolchain(request, &host, &t, &error));
        CHECK(Has(t.compile_flags, "arm64"));
        CHECK_FALSE(t.can_run);
    }
    {
        FakeHost host;
        LoadFixture("macos.txt", &host, "arm64\n");
        Toolchain t;
        Text error = MakeText("");
        REQUIRE(vsebuild::DiscoverToolchain(request, &host, &t, &error));
        CHECK(t.can_run);
    }
}

TEST_CASE("macOS: without the Command Line Tools xcrun finds nothing", "[vsebuild][toolchain]")
{
    FakeHost host;
    LoadFixture("macos.txt", &host,
                "run /usr/bin/xcrun | --find | clang++ => 1 | xcrun: error: invalid active developer path\n");
    Toolchain t;
    Text error = MakeText("");
    CHECK_FALSE(vsebuild::DiscoverToolchain(Request(Platform::Macos, CompilerFamily::AppleClang), &host, &t, &error));
    CHECK(Says(error, "xcode-select --install"));
}

TEST_CASE("Configurations: the six presets as data", "[vsebuild][configure]")
{
    const vse::Span<const vsebuild::Configuration> all = vsebuild::Configurations();
    REQUIRE(all.Size() == 6);
    const vsebuild::Configuration* nojit = vsebuild::FindConfiguration("linux-nojit");
    REQUIRE(nojit != nullptr);
    CHECK_FALSE(nojit->jit);
    CHECK(vsebuild::FindConfiguration("linux")->jit);
    CHECK(vsebuild::FindConfiguration("windows-clang-cl")->compiler == CompilerFamily::ClangCl);
    CHECK(vsebuild::FindConfiguration("macos-clang-arm64")->arch == vsebuild::Arch::Arm64);
    // As the preset: LuaJIT's JIT is off by default on Apple silicon (third_party/luajit/CMakeLists.txt).
    CHECK_FALSE(vsebuild::FindConfiguration("macos-clang-arm64")->jit);
    CHECK(vsebuild::FindConfiguration("macos-clang-x86_64")->jit);
    CHECK(vsebuild::FindConfiguration("linux-arm64") == nullptr);
}

TEST_CASE("Choices: options change them, the file keeps them, a bad line is refused with its number",
          "[vsebuild][configure]")
{
    vsebuild::Choices c;
    vsebuild::DefaultChoices(*vsebuild::FindConfiguration("linux-nojit"), &c);
    CHECK_FALSE(c.jit);
    CHECK(c.unity);
    CHECK(c.build_type == vsebuild::BuildType::Debug);
    Text error = MakeText("");
    REQUIRE(vsebuild::ApplyOption("build-type", "RelWithDebInfo", &c, &error));
    REQUIRE(vsebuild::ApplyOption("unity", "off", &c, &error));
    REQUIRE(vsebuild::ApplyOption("shared", "", &c, &error));
    REQUIRE(vsebuild::ApplyOption("no-dsym", "", &c, &error));
    REQUIRE(vsebuild::ApplyOption("compiler", "gcc", &c, &error));
    REQUIRE(vsebuild::ApplyOption("windows-vulkan", "off", &c, &error));
    REQUIRE(vsebuild::ApplyOption("llvm-dir", "D:\\LLVM\\", &c, &error));
    // The options of the command, not of the tree, change no choice.
    for (const char* not_a_choice : {"root", "build-dir", "fresh", "link-root"})
    {
        INFO(not_a_choice);
        CHECK(vsebuild::ApplyOption(not_a_choice, "", &c, &error));
    }
    CHECK_FALSE(vsebuild::ApplyOption("unity", "maybe", &c, &error));
    CHECK_FALSE(vsebuild::ApplyOption("compiler", "msvc", &c, &error));
    CHECK_FALSE(vsebuild::ApplyOption("build-type", "fast", &c, &error));

    Text text = MakeText("");
    vsebuild::WriteChoices(c, &text);
    vsebuild::Choices back;
    REQUIRE(vsebuild::ReadChoices(text, &back, &error));
    CHECK(back.configuration == "linux-nojit");
    CHECK(back.build_type == vsebuild::BuildType::RelWithDebInfo);
    CHECK_FALSE(back.unity);
    CHECK(back.shared);
    CHECK_FALSE(back.dsym);
    CHECK_FALSE(back.jit);
    CHECK(back.compiler == "gcc");
    CHECK(back.windows_vulkan == vsebuild::AutoSwitch::Off);
    CHECK(back.llvm_dir == "D:/LLVM");
    Text again = MakeText("");
    vsebuild::WriteChoices(back, &again);
    CHECK(again == text.View());

    CHECK_FALSE(vsebuild::ReadChoices("configuration = linux\nspeed = fast\n", &back, &error));
    CHECK(Says(error, "line 2"));
    CHECK(Says(error, "speed"));
    CHECK_FALSE(vsebuild::ReadChoices("build_type = debug\n", &back, &error));
    CHECK(Says(error, "names no configuration"));
    CHECK_FALSE(vsebuild::ReadChoices("configuration = solaris\n", &back, &error));

    // A key the file leaves out keeps the configuration's default, not the generic one.
    REQUIRE(vsebuild::ReadChoices("configuration = linux-nojit\nunity = off\n", &back, &error));
    CHECK_FALSE(back.jit);
    CHECK_FALSE(back.unity);
}

TEST_CASE("Configure: sanitizer probes keep the flavors that build, with the reason for those left out",
          "[vsebuild][configure]")
{
    vsebuild::Choices c;
    vsebuild::DefaultChoices(*vsebuild::FindConfiguration("linux"), &c);
    Text error = MakeText("");
    {
        FakeHost host;
        LoadFixture("linux.txt", &host);
        vsebuild::ConfiguredTree tree;
        REQUIRE(vsebuild::ResolveTree(c, &host, "/build/vse-linux/.vsebuild/probes", &tree, &error));
        REQUIRE(tree.flavors.Size() == 3);
        CHECK(tree.dropped_flavors.Size() == 0);
        CHECK(host.FileExists("/build/vse-linux/.vsebuild/probes/probe.cpp"));
        CHECK(tree.have_vulkan);
        CHECK(Has(tree.defines, "ENGINE_CRASH_HANDLER_DEFAULT=1"));
        CHECK(Has(tree.defines, "ENGINE_BUILD_CONFIG=\"debug\""));
    }
    {
        FakeHost host;
        LoadFixture("linux.txt", &host,
                    "run /usr/bin/clang++ | -fsanitize=thread => 1 | ld.lld: error: cannot open libclang_rt.tsan.a\n");
        vsebuild::ConfiguredTree tree;
        REQUIRE(vsebuild::ResolveTree(c, &host, "/build/p", &tree, &error));
        REQUIRE(tree.flavors.Size() == 2);
        REQUIRE(tree.dropped_flavors.Size() == 1);
        CHECK(Says(tree.dropped_flavors[0], "tsan: "));
        CHECK(Says(tree.dropped_flavors[0], "libclang_rt.tsan.a"));
    }
    {
        vsebuild::Choices release;
        vsebuild::CopyChoices(c, &release);
        release.build_type = vsebuild::BuildType::MinSizeRel;
        FakeHost host;
        LoadFixture("linux.txt", &host);
        vsebuild::ConfiguredTree tree;
        REQUIRE(vsebuild::ResolveTree(release, &host, "/build/p", &tree, &error));
        CHECK(Has(tree.defines, "ENGINE_CRASH_HANDLER_DEFAULT=0"));
        CHECK(Has(tree.defines, "ENGINE_BUILD_CONFIG=\"minsizerel\""));
    }
}

TEST_CASE("Configure: clang-cl never gets ASan, MSVC has no TSan, --windows-vulkan=on needs the SDK",
          "[vsebuild][configure]")
{
    Text error = MakeText("");
    {
        vsebuild::Choices c;
        vsebuild::DefaultChoices(*vsebuild::FindConfiguration("windows-clang-cl"), &c);
        FakeHost host;
        // Even a probe that would build does not turn it on.
        LoadFixture("windows.txt", &host, "run C:/Program Files/LLVM/bin/clang-cl.exe | /fsanitize=address => 0\n");
        vsebuild::ConfiguredTree tree;
        REQUIRE(vsebuild::ResolveTree(c, &host, "C:/build/p", &tree, &error));
        REQUIRE(tree.flavors.Size() == 1);
        CHECK(Says(tree.dropped_flavors[0], "asan: clang-cl"));
        CHECK(Says(tree.dropped_flavors[1], "tsan: MSVC has no ThreadSanitizer"));
        CHECK(tree.have_vulkan);
    }
    {
        vsebuild::Choices c;
        vsebuild::DefaultChoices(*vsebuild::FindConfiguration("windows-msvc"), &c);
        FakeHost host;
        LoadFixture("windows.txt", &host);
        vsebuild::ConfiguredTree tree;
        REQUIRE(vsebuild::ResolveTree(c, &host, "C:/build/p", &tree, &error));
        REQUIRE(tree.flavors.Size() == 2);
        CHECK(tree.flavors[1] == vsebuild::Flavor::Asan);
        bool probed = false;
        for (const Text& call : host.Calls())
        {
            probed = probed || (Says(call, "/fsanitize=address") && Says(call, "/D_DISABLE_STL_ANNOTATION") &&
                                Says(call, "/link") && Says(call, "/LIBPATH:"));
        }
        CHECK(probed);
    }
    {
        vsebuild::Choices c;
        vsebuild::DefaultChoices(*vsebuild::FindConfiguration("windows-msvc"), &c);
        c.windows_vulkan = vsebuild::AutoSwitch::On;
        FakeHost host;
        LoadFixture("windows.txt", &host,
                    "nofile C:/VulkanSDK/1.3.290.0/Include/vulkan/vulkan_core.h\n"
                    "nofile C:/VulkanSDK/1.4.363.0/Include/vulkan/vulkan_core.h\n"
                    "nofile C:/VulkanSDK/1.4.99.0/Include/vulkan/vulkan_core.h\n");
        vsebuild::ConfiguredTree tree;
        CHECK_FALSE(vsebuild::ResolveTree(c, &host, "C:/build/p", &tree, &error));
        CHECK(Says(error, "--windows-vulkan=on but no Vulkan SDK"));
        c.windows_vulkan = vsebuild::AutoSwitch::Auto;
        REQUIRE(vsebuild::ResolveTree(c, &host, "C:/build/p", &tree, &error));
        CHECK_FALSE(tree.have_vulkan);
    }
    {
        vsebuild::Choices c;
        vsebuild::DefaultChoices(*vsebuild::FindConfiguration("windows-msvc"), &c);
        c.compiler = MakeText("gcc");
        FakeHost host;
        LoadFixture("windows.txt", &host);
        vsebuild::ConfiguredTree tree;
        CHECK_FALSE(vsebuild::ResolveTree(c, &host, "C:/build/p", &tree, &error));
        CHECK(Says(error, "--compiler is for the Linux configurations"));
    }
}

TEST_CASE("Configure: macOS arm64 on an Intel Mac is compile-only by itself", "[vsebuild][configure]")
{
    vsebuild::Choices c;
    vsebuild::DefaultChoices(*vsebuild::FindConfiguration("macos-clang-arm64"), &c);
    FakeHost host;
    LoadFixture("macos.txt", &host);
    vsebuild::ConfiguredTree tree;
    Text error = MakeText("");
    REQUIRE(vsebuild::ResolveTree(c, &host, "/build/p", &tree, &error));
    CHECK(tree.compile_only);
    CHECK_FALSE(tree.choices.compile_only);
    CHECK_FALSE(tree.have_vulkan);
    Text text = MakeText("");
    vsebuild::DescribeTree(tree, &text);
    CHECK(Says(text, "compile-only:  on (this machine cannot run what it builds)"));
}
