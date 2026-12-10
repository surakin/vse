// The probes of `vsebuild configure` (tools/vsebuild/probe): the `.pc` reader, the system libraries, frameworks and
// programs found on recorded machines (fixtures/toolchain, fake_host.h), the feature defines, and the configure cache.
#include "configurations.h"
#include "fake_host.h"
#include "probe/cache.h"
#include "probe/pc_file.h"
#include "probe/probes.h"
#include "probe/syslib_names.h"
#include "toolchain/toolchain.h"

#include <catch2/catch_test_macros.hpp>

namespace
{

using vse::StringView;
using vse::usize;
using vsebuild::LibraryProbe;
using vsebuild::List;
using vsebuild::MakeText;
using vsebuild::PcFile;
using vsebuild::PcPackage;
using vsebuild::Platform;
using vsebuild::ProbeResults;
using vsebuild::ProgramProbe;
using vsebuild::Text;
using vsebuild::test::FakeHost;
using vsebuild::test::LoadFixture;

bool Listed(const List<Text>& list, StringView wanted)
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

bool Mentions(const Text& text, StringView part)
{
    return text.View().Contains(part);
}

const LibraryProbe* FindLibrary(const ProbeResults& r, StringView name)
{
    for (const LibraryProbe& l : r.libraries)
    {
        if (l.name == name)
        {
            return &l;
        }
    }
    return nullptr;
}

const ProgramProbe* FindProgram(const ProbeResults& r, StringView name)
{
    for (const ProgramProbe& p : r.programs)
    {
        if (p.name == name)
        {
            return &p;
        }
    }
    return nullptr;
}

bool HasDefine(const ProbeResults& r, StringView define, StringView target)
{
    for (const vsebuild::FeatureDefine& d : r.defines)
    {
        if (d.define == define && d.target == target)
        {
            return true;
        }
    }
    return false;
}

void LoadText(FakeHost* host, StringView text)
{
    Text error = MakeText("");
    INFO(error.CStr());
    REQUIRE(host->Load(text, &error));
}

vsebuild::ConfiguredTree LinuxTree()
{
    vsebuild::ConfiguredTree tree;
    vsebuild::DefaultChoices(*vsebuild::FindConfiguration("linux"), &tree.choices);
    tree.toolchain.platform = Platform::Linux;
    tree.toolchain.cxx = MakeText("/usr/bin/clang++");
    tree.flavors.Push(vsebuild::Flavor::Plain);
    tree.have_vulkan = true;
    return tree;
}

// The Windows SDK's libraries the probes look for, as fixture lines under C:/SDK/um/x64.
Text WindowsLibraryLines()
{
    Text text = MakeText("");
    for (const char* lib :
         {"wtsapi32", "user32", "bcrypt", "advapi32", "shell32", "ole32", "dbghelp", "psapi", "synchronization",
          "shlwapi", "version", "gdi32", "d3d12", "dxgi", "dxguid", "avrt", "ws2_32", "iphlpapi"})
    {
        text.Append("file C:/SDK/um/x64/");
        text.Append(lib);
        text.Append(".lib\n");
    }
    return text;
}

// Resolves a package against the search directories of a host.
bool Resolve(FakeHost* host, StringView name, PcPackage* out, Text* error, StringView minimum = StringView())
{
    List<Text> dirs;
    vsebuild::PcSearchDirectories(*host, &dirs);
    return vsebuild::ResolvePcPackage(host, dirs, name, minimum, out, error);
}

}  // namespace

TEST_CASE(".pc files: variables, ${...}, $$, fields and comments", "[vsebuild][probe]")
{
    PcFile pc;
    Text error = MakeText("");
    REQUIRE(vsebuild::ParsePcFile("# comment\nprefix=/opt/x\nlibdir=${prefix}/lib   # trailing\nprice=$$5\n"
                                  "Name: X\nVersion: 2.1\nCflags: -I${prefix}/include -DPRICE=${price} -I${pcfiledir}\n"
                                  "Libs: -L${libdir} -lx\nLibs.private: -lm\nRequires: a, b >= 1.2 c\n"
                                  "Requires.private: d<3\nDescription: ignored: yes\n",
                                  "/opt/x/lib/pkgconfig/x.pc", &pc, &error));
    CHECK(pc.version == StringView("2.1"));
    REQUIRE(pc.cflags.Size() == 3);
    CHECK(pc.cflags[0] == StringView("-I/opt/x/include"));
    CHECK(pc.cflags[1] == StringView("-DPRICE=$5"));
    CHECK(pc.cflags[2] == StringView("-I/opt/x/lib/pkgconfig"));
    REQUIRE(pc.libs.Size() == 2);
    CHECK(pc.libs[0] == StringView("-L/opt/x/lib"));
    CHECK(pc.libs_private.Size() == 1);
    REQUIRE(pc.requirements.Size() == 3);
    CHECK(pc.requirements[0].name == StringView("a"));
    CHECK(pc.requirements[0].op.Length() == 0);
    CHECK(pc.requirements[1].name == StringView("b"));
    CHECK(pc.requirements[1].op == StringView(">="));
    CHECK(pc.requirements[1].version == StringView("1.2"));
    CHECK(pc.requirements[2].name == StringView("c"));
    REQUIRE(pc.requirements_private.Size() == 1);
    CHECK(pc.requirements_private[0].op == StringView("<"));
    CHECK(pc.requirements_private[0].version == StringView("3"));
}

TEST_CASE(".pc files: a line ending in a backslash goes on on the next", "[vsebuild][probe]")
{
    PcFile pc;
    Text error = MakeText("");
    INFO(error.CStr());
    REQUIRE(
        vsebuild::ParsePcFile("Version: 1\nCflags: -I/a \\\r\n  -I/b\nLibs: -lx \\\n-ly\n", "/p/x.pc", &pc, &error));
    REQUIRE(pc.cflags.Size() == 2);
    CHECK(pc.cflags[1] == StringView("-I/b"));
    REQUIRE(pc.libs.Size() == 2);
    CHECK(pc.libs[1] == StringView("-ly"));
}

TEST_CASE(".pc files: what is refused names the file and line", "[vsebuild][probe]")
{
    PcFile pc;
    Text error = MakeText("");
    CHECK_FALSE(vsebuild::ParsePcFile("Name: x\nVersion: 1\nCflags: -I${nowhere}\n", "/p/x.pc", &pc, &error));
    CHECK(Mentions(error, "/p/x.pc:3"));
    CHECK(Mentions(error, "nowhere"));
    CHECK_FALSE(vsebuild::ParsePcFile("Name: x\n", "/p/x.pc", &pc, &error));
    CHECK(Mentions(error, "Version"));
    CHECK_FALSE(vsebuild::ParsePcFile("Version: 1\njust words\n", "/p/x.pc", &pc, &error));
    CHECK(Mentions(error, "/p/x.pc:2"));
    CHECK_FALSE(vsebuild::ParsePcFile("Version: 1\nCflags: \"-Iopen\n", "/p/x.pc", &pc, &error));
    CHECK_FALSE(vsebuild::ParsePcFile("Version: 1\nRequires: a =< 2\n", "/p/x.pc", &pc, &error));
    CHECK_FALSE(vsebuild::ParsePcFile("Version: 1\nRequires: a >=\n", "/p/x.pc", &pc, &error));
}

TEST_CASE(".pc files: arguments split as pkg-config splits them", "[vsebuild][probe]")
{
    List<Text> args;
    REQUIRE(vsebuild::SplitPcArguments("  -I/a\t\"-I/with space\" '-DQ=\"x\"' -I/b\\ c  ", &args));
    REQUIRE(args.Size() == 4);
    CHECK(args[0] == StringView("-I/a"));
    CHECK(args[1] == StringView("-I/with space"));
    CHECK(args[2] == StringView("-DQ=\"x\""));
    CHECK(args[3] == StringView("-I/b c"));
    CHECK_FALSE(vsebuild::SplitPcArguments("'open", &args));
}

TEST_CASE(".pc files: versions compared number by number", "[vsebuild][probe]")
{
    CHECK(vsebuild::PcVersionMeets("1.10", ">=", "1.9"));
    CHECK_FALSE(vsebuild::PcVersionMeets("1.9", ">=", "1.10"));
    CHECK(vsebuild::PcVersionMeets("2.0", "=", "2.0"));
    CHECK(vsebuild::PcVersionMeets("2.0", "!=", "2.1"));
    CHECK(vsebuild::PcVersionMeets("2.0", "<", "2.0.1"));
    CHECK(vsebuild::PcVersionMeets("3", ">", "2.99"));
    CHECK(vsebuild::PcVersionMeets("3", "<=", "3"));
}

TEST_CASE(".pc search directories: PKG_CONFIG_PATH first, PKG_CONFIG_LIBDIR replaces the system's", "[vsebuild][probe]")
{
    FakeHost host;
    LoadText(&host, "dir /usr/lib/pkgconfig\ndir /usr/share/pkgconfig\ndir /usr/lib64/pkgconfig\n");
    List<Text> dirs;
    vsebuild::PcSearchDirectories(host, &dirs);
    REQUIRE(dirs.Size() == 3);
    CHECK(dirs[0] == StringView("/usr/lib64/pkgconfig"));
    CHECK(dirs[1] == StringView("/usr/lib/pkgconfig"));
    CHECK(dirs[2] == StringView("/usr/share/pkgconfig"));

    LoadText(&host, "env PKG_CONFIG_PATH=/opt/a/pkgconfig::/opt/b/\n");
    vsebuild::PcSearchDirectories(host, &dirs);
    REQUIRE(dirs.Size() == 5);
    CHECK(dirs[0] == StringView("/opt/a/pkgconfig"));
    CHECK(dirs[1] == StringView("/opt/b"));

    // Set to nothing, PKG_CONFIG_LIBDIR still replaces the system's directories: only PKG_CONFIG_PATH is left.
    FakeHost confined;
    LoadText(&confined, "dir /usr/lib/pkgconfig\nenv PKG_CONFIG_PATH=/sysroot/pc\nenv PKG_CONFIG_LIBDIR=\n");
    vsebuild::PcSearchDirectories(confined, &dirs);
    REQUIRE(dirs.Size() == 1);
    CHECK(dirs[0] == StringView("/sysroot/pc"));

    LoadText(&host, "env PKG_CONFIG_LIBDIR=/sysroot/pc\n");
    vsebuild::PcSearchDirectories(host, &dirs);
    REQUIRE(dirs.Size() == 3);
    CHECK(dirs[2] == StringView("/sysroot/pc"));
}

TEST_CASE("Packages: public requirements give link items, private ones only include directories", "[vsebuild][probe]")
{
    FakeHost host;
    LoadFixture("probes-linux.txt", &host);
    PcPackage p;
    Text error = MakeText("");
    REQUIRE(Resolve(&host, "wayland-client", &p, &error));
    CHECK(p.version == StringView("1.26.0"));
    REQUIRE(p.link_items.Size() == 2);  // -lffi of the private libffi is not linked, as pkg-config --libs leaves it
    CHECK(p.link_items[0] == StringView("/usr/lib/libwayland-client.so"));
    CHECK(p.link_items[1] == StringView("/usr/lib/libm.so"));
    REQUIRE(p.include_dirs.Size() == 1);
    CHECK(p.include_dirs[0] == StringView("/usr/include"));

    REQUIRE(Resolve(&host, "xi", &p, &error));
    REQUIRE(p.link_items.Size() == 1);
    CHECK(p.link_items[0] == StringView("/usr/lib/libXi.so"));
    CHECK(Listed(p.include_dirs, "/usr/include"));
}

TEST_CASE("Packages: diamonds, cycles, -L directories and duplicates", "[vsebuild][probe]")
{
    FakeHost host;
    LoadText(&host,
             "env PKG_CONFIG_PATH=/pc\n"
             "file /pc/top.pc = Version: 1\\nRequires: left right\\nLibs: -ltop\n"
             "file /pc/left.pc = Version: 1\\nRequires: base\\nLibs: -L/opt/l -lleft -lbase\n"
             "file /pc/right.pc = Version: 1\\nRequires: base top\\nLibs: -lright -pthread\\nCflags: -I/r -DR\n"
             "file /pc/base.pc = Version: 1\\nLibs: -lbase\n"
             "file /opt/l/libleft.a\nfile /opt/l/libbase.so\nfile /usr/lib/libbase.so\nfile /usr/lib/libtop.so\n");
    PcPackage p;
    Text error = MakeText("");
    REQUIRE(Resolve(&host, "top", &p, &error));
    // Each package before the ones it requires (base after both left and right, which use it), each library once in
    // its last place; -L directories before the system's; a name found nowhere stays -l.
    REQUIRE(p.link_items.Size() == 5);
    CHECK(p.link_items[0] == StringView("/usr/lib/libtop.so"));
    CHECK(p.link_items[1] == StringView("-lright"));
    CHECK(p.link_items[2] == StringView("-pthread"));
    CHECK(p.link_items[3] == StringView("/opt/l/libleft.a"));
    CHECK(p.link_items[4] == StringView("/opt/l/libbase.so"));
    CHECK(Listed(p.include_dirs, "/r"));
    CHECK(Listed(p.other_cflags, "-DR"));
}

TEST_CASE("Packages: a missing requirement and a version too old are named", "[vsebuild][probe]")
{
    FakeHost host;
    LoadText(&host, "env PKG_CONFIG_PATH=/pc\n"
                    "file /pc/a.pc = Version: 1\\nRequires: b >= 2.0\n"
                    "file /pc/b.pc = Version: 1.9.9\n"
                    "file /pc/c.pc = Version: 1\\nRequires.private: gone\n"
                    "file /pc/d.pc = Version: 1\\nRequires: b e\n"
                    "file /pc/e.pc = Version: 1\\nRequires: b > 1.9.9\n");
    PcPackage p;
    Text error = MakeText("");
    CHECK_FALSE(Resolve(&host, "a", &p, &error));
    CHECK(Mentions(error, "b 1.9.9"));
    CHECK(Mentions(error, "a's requirement >= 2.0"));
    CHECK_FALSE(Resolve(&host, "c", &p, &error));
    CHECK(Mentions(error, "c requires no gone.pc in /pc"));
    CHECK_FALSE(Resolve(&host, "b", &p, &error, "2"));
    CHECK(Mentions(error, ">= 2"));
    // A version asked by a second requirement of a package already read is checked too.
    CHECK_FALSE(Resolve(&host, "d", &p, &error));
    CHECK(Mentions(error, "b 1.9.9 (an earlier requirement) does not meet e's requirement > 1.9.9"));
    CHECK_FALSE(Resolve(&host, "nothing", &p, &error));
    CHECK(Mentions(error, "no nothing.pc"));
}

TEST_CASE("Linux probes: the libraries CMake links, PipeWire, programs and defines", "[vsebuild][probe]")
{
    FakeHost host;
    LoadFixture("probes-linux.txt", &host);
    ProbeResults r;
    Text error = MakeText("");
    INFO(error.CStr());
    REQUIRE(vsebuild::RunProbes(LinuxTree(), &host, "/b", &r, &error));
    for (const char* name :
         {"wayland-client", "xkbcommon", "x11", "xcursor", "xi", "xfixes", "dl", "m", "rt", "pthread"})
    {
        const LibraryProbe* l = FindLibrary(r, name);
        INFO(name);
        REQUIRE(l != nullptr);
        CHECK(l->found);
    }
    CHECK(FindLibrary(r, "x11")->cmake_name == StringView("PkgConfig::X11Client"));
    CHECK(FindLibrary(r, "x11")->version == StringView("1.8.14"));
    CHECK(Listed(FindLibrary(r, "dl")->link_items, "-ldl"));
    CHECK(Listed(FindLibrary(r, "dl")->targets, "audio"));
    CHECK(Listed(FindLibrary(r, "m")->link_items, "-lm"));
    CHECK(Listed(FindLibrary(r, "rt")->link_items, "-lrt"));
    CHECK(Listed(FindLibrary(r, "pthread")->link_items, "-lpthread"));
    CHECK(Listed(FindLibrary(r, "pipewire")->include_dirs, "/usr/include/pipewire-0.3"));
    CHECK(Listed(FindLibrary(r, "spa")->include_dirs, "/usr/include/spa-0.2"));
    CHECK(r.have_pipewire);
    CHECK(HasDefine(r, "ENGINE_AUDIO_HAVE_PIPEWIRE=1", "audio"));
    CHECK(HasDefine(r, "ENGINE_RHI_VULKAN_IN_BUILD=1", "rhi"));
    CHECK(HasDefine(r, "ENGINE_RHI_HAVE_VULKAN=1", "rhi_vulkan"));
    CHECK(HasDefine(r, "ASSET_MINT_HAVE_LUAJIT=1", "asset_mint"));
    CHECK_FALSE(HasDefine(r, "ENGINE_RHI_HAVE_DX12=1", "rhi_backends"));
    CHECK(FindProgram(r, "bash")->path == StringView("/usr/bin/bash"));
    CHECK(FindProgram(r, "nawk")->path == StringView("/usr/bin/nawk"));
    CHECK(FindProgram(r, "readobj")->path == StringView("/usr/bin/readelf"));
    CHECK(FindProgram(r, "spirv-val")->path.Length() == 0);
    CHECK(r.have_slangc);
    CHECK(FindProgram(r, "slangc")->version == StringView("2026.18.2"));
    CHECK(host.LastTimeoutMs() == 10000);
}

TEST_CASE("Linux probes: no .pc file falls back to a library search; what is missing is named", "[vsebuild][probe]")
{
    FakeHost host;
    LoadFixture("probes-linux.txt", &host,
                "nofile /usr/lib/pkgconfig/x11.pc\nnofile /usr/lib/pkgconfig/xi.pc\nnofile /usr/lib/libXi.so\n"
                "nofile /usr/include/pipewire-0.3/pipewire/pipewire.h\n");
    ProbeResults r;
    Text error = MakeText("");
    CHECK_FALSE(vsebuild::RunProbes(LinuxTree(), &host, "/b", &r, &error));
    CHECK(Mentions(error, "xi: no xi.pc in /usr/lib/pkgconfig, /usr/share/pkgconfig; nor libXi.so"));
    CHECK_FALSE(Mentions(error, "x11"));       // found by the search
    CHECK_FALSE(Mentions(error, "pipewire"));  // optional

    FakeHost fallback;
    LoadFixture("probes-linux.txt", &fallback,
                "nofile /usr/lib/pkgconfig/x11.pc\nnofile /usr/include/pipewire-0.3/pipewire/pipewire.h\n");
    REQUIRE(vsebuild::RunProbes(LinuxTree(), &fallback, "/b", &r, &error));
    const LibraryProbe* x11 = FindLibrary(r, "x11");
    CHECK(x11->source == StringView("library search"));
    CHECK(Listed(x11->link_items, "/usr/lib/libX11.so"));
    // xcursor, xi and xfixes need x11.pc too (a private requirement, whose headers pkg-config also wants): they fall
    // back as well.
    for (const char* name : {"xcursor", "xi", "xfixes"})
    {
        INFO(name);
        CHECK(FindLibrary(r, name)->source == StringView("library search"));
    }
    CHECK(FindLibrary(r, "xkbcommon")->source == StringView("pkg-config file"));
    CHECK_FALSE(r.have_pipewire);
    CHECK(HasDefine(r, "ENGINE_AUDIO_HAVE_PIPEWIRE=0", "audio"));
}

TEST_CASE("Probes: slangc refused when -v is not Slang's, noted when not the pinned version", "[vsebuild][probe]")
{
    CHECK(vsebuild::IsSlangVersion("v2026.18.2"));
    CHECK(vsebuild::IsSlangVersion("2026.18"));
    CHECK_FALSE(vsebuild::IsSlangVersion("kitty 0.3"));
    CHECK_FALSE(vsebuild::IsSlangVersion("2026"));
    CHECK_FALSE(vsebuild::IsSlangVersion("1999.1.1"));
    CHECK_FALSE(vsebuild::IsSlangVersion("2026.18."));
    CHECK_FALSE(vsebuild::IsSlangVersion("2026.1.2.3"));

    FakeHost host;
    LoadFixture("probes-linux.txt", &host, "run /usr/bin/slangc | -v => 0 | slangc (kitty) 0.3\n");
    ProbeResults r;
    Text error = MakeText("");
    REQUIRE(vsebuild::RunProbes(LinuxTree(), &host, "/b", &r, &error));
    CHECK_FALSE(r.have_slangc);
    CHECK(Mentions(FindProgram(r, "slangc")->note, "is not the Slang compiler"));

    FakeHost other;
    LoadFixture("probes-linux.txt", &other,
                "env ENGINE_SLANGC=/opt/s/slangc\nfile /opt/s/slangc\nrun /opt/s/slangc | -v => 0 | 2026.20.0\n");
    REQUIRE(vsebuild::RunProbes(LinuxTree(), &other, "/b", &r, &error));
    CHECK(r.slangc == StringView("/opt/s/slangc"));
    CHECK(Mentions(FindProgram(r, "slangc")->note, "not the version BUILD.md pins"));

    vsebuild::ConfiguredTree compile_only = LinuxTree();
    compile_only.compile_only = true;
    REQUIRE(vsebuild::RunProbes(compile_only, &host, "/b", &r, &error));
    CHECK_FALSE(r.have_slangc);
}

TEST_CASE("Windows probes: the SDK's libraries, Git's bash and the filtered Vulkan headers", "[vsebuild][probe]")
{
    FakeHost host;
    Text text = MakeText("host windows\nenv PATH=C:/Program Files/Git/cmd\nfile C:/Program Files/Git/cmd/git.exe\n"
                         "file C:/Program Files/Git/bin/bash.exe\nfile C:/MSVC/bin/link.exe\n"
                         "file C:/V/Include/vulkan/vulkan.h = vk\nfile C:/V/Include/vulkan/vulkan.hpp\n"
                         "file C:/V/Include/vk_video/vulkan_video_codec_h264std.h\nfile C:/V/Include/slang/slang.h\n");
    for (const char* lib :
         {"wtsapi32", "user32", "bcrypt", "advapi32", "shell32", "ole32", "dbghelp", "psapi", "synchronization",
          "shlwapi", "version", "gdi32", "d3d12", "dxgi", "dxguid", "avrt", "ws2_32"})
    {
        text.Append("file C:/SDK/um/x64/");
        text.Append(lib);
        text.Append(".lib\n");
    }
    LoadText(&host, text);
    vsebuild::ConfiguredTree tree = LinuxTree();
    tree.toolchain.platform = Platform::Windows;
    tree.toolchain.link_flags.Push(MakeText("/LIBPATH:C:/MSVC/lib/x64"));
    tree.toolchain.link_flags.Push(MakeText("/LIBPATH:C:/SDK/um/x64"));
    tree.toolchain.vulkan_sdk = MakeText("C:/V");
    tree.toolchain.family = vsebuild::CompilerFamily::Msvc;
    tree.toolchain.linker = MakeText("C:/MSVC/bin/link.exe");
    ProbeResults r;
    Text error = MakeText("");
    CHECK_FALSE(vsebuild::RunProbes(tree, &host, "C:/b", &r, &error));
    CHECK(Mentions(error, "iphlpapi"));

    LoadText(&host, "file C:/MSVC/lib/x64/iphlpapi.lib\n");
    REQUIRE(vsebuild::RunProbes(tree, &host, "C:/b", &r, &error));
    CHECK(Listed(FindLibrary(r, "d3d12")->link_items, "d3d12.lib"));
    CHECK(Listed(FindLibrary(r, "ole32")->targets, "audio"));
    // dl is there to name on every platform; only Linux links something for it.
    REQUIRE(FindLibrary(r, "dl") != nullptr);
    CHECK(FindLibrary(r, "dl")->found);
    CHECK(FindLibrary(r, "dl")->link_items.Size() == 0);
    REQUIRE(FindLibrary(r, "m") != nullptr);
    CHECK(FindLibrary(r, "m")->link_items.Size() == 0);
    REQUIRE(FindLibrary(r, "rt") != nullptr);
    CHECK(FindLibrary(r, "rt")->link_items.Size() == 0);
    CHECK(FindLibrary(r, "pthread")->link_items.Size() == 0);
    CHECK(FindProgram(r, "bash")->path == StringView("C:/Program Files/Git/bin/bash.exe"));
    CHECK(FindProgram(r, "strip") == nullptr);
    CHECK(FindProgram(r, "readobj")->path == StringView("C:/MSVC/bin/link.exe"));
    CHECK(HasDefine(r, "ENGINE_RHI_HAVE_DX12=1", "rhi_backends"));
    CHECK(r.vulkan_headers == StringView("C:/b/vulkan_headers"));
    Text copied = MakeText("");
    CHECK(host.ReadTextFile("C:/b/vulkan_headers/vulkan/vulkan.h", &copied));
    CHECK(copied == StringView("vk"));
    CHECK(host.FileExists("C:/b/vulkan_headers/vk_video/vulkan_video_codec_h264std.h"));
    CHECK_FALSE(host.FileExists("C:/b/vulkan_headers/vulkan/vulkan.hpp"));
    CHECK_FALSE(host.DirectoryExists("C:/b/vulkan_headers/slang"));
    // Probing again with the same SDK writes nothing: a rewritten header would be newer than every object built from
    // it, and the next build would compile all of them again.
    const vse::usize writes = host.Writes();
    REQUIRE(vsebuild::RunProbes(tree, &host, "C:/b", &r, &error));
    CHECK(host.Writes() == writes);
    // A changed header is the one written.
    LoadText(&host, "file C:/V/Include/vulkan/vulkan.h = vk2\n");
    REQUIRE(vsebuild::RunProbes(tree, &host, "C:/b", &r, &error));
    CHECK(host.Writes() == writes + 1);
    CHECK(host.ReadTextFile("C:/b/vulkan_headers/vulkan/vulkan.h", &copied));
    CHECK(copied == StringView("vk2"));
    // After an SDK update the copy is made again from nothing: a header the SDK dropped goes.
    LoadText(&host, "nofile C:/V/Include/vk_video/vulkan_video_codec_h264std.h\nfile C:/V/Include/vk_video/new.h\n");
    REQUIRE(vsebuild::RunProbes(tree, &host, "C:/b", &r, &error));
    CHECK(host.FileExists("C:/b/vulkan_headers/vk_video/new.h"));
    CHECK_FALSE(host.FileExists("C:/b/vulkan_headers/vk_video/vulkan_video_codec_h264std.h"));
}

TEST_CASE("Windows probes: never System32's bash (WSL)", "[vsebuild][probe]")
{
    vsebuild::ConfiguredTree tree = LinuxTree();
    tree.toolchain.platform = Platform::Windows;
    tree.toolchain.link_flags.Push(MakeText("/LIBPATH:C:/SDK/um/x64"));
    tree.have_vulkan = false;
    ProbeResults r;
    Text error = MakeText("");
    FakeHost with_git;
    LoadText(&with_git, vsebuild::View(WindowsLibraryLines()));
    LoadText(&with_git, "host windows\nenv PATH=C:/WINDOWS/system32\nenv SystemRoot=C:\\Windows\n"
                        "file C:/WINDOWS/system32/bash.exe\nfile C:/Program Files/Git/bin/bash.exe\n");
    REQUIRE(vsebuild::RunProbes(tree, &with_git, "C:/b", &r, &error));
    CHECK(FindProgram(r, "bash")->path == StringView("C:/Program Files/Git/bin/bash.exe"));

    FakeHost wsl_only;
    LoadText(&wsl_only, vsebuild::View(WindowsLibraryLines()));
    LoadText(&wsl_only, "host windows\nenv PATH=C:/WINDOWS/system32\nfile C:/WINDOWS/system32/bash.exe\n");
    CHECK_FALSE(vsebuild::RunProbes(tree, &wsl_only, "C:/b", &r, &error));
    CHECK(Mentions(error, "bash: not found"));
}

TEST_CASE("macOS probes: the frameworks in the SDK", "[vsebuild][probe]")
{
    FakeHost host;
    Text text = MakeText("host macos\nenv PATH=/usr/bin\nfile /usr/bin/bash\n");
    for (const char* fw : {"Foundation", "CoreGraphics", "CoreServices", "CoreFoundation", "AppKit", "QuartzCore",
                           "Metal", "AudioToolbox", "CoreVideo", "Carbon"})
    {
        text.Append("dir /SDK/System/Library/Frameworks/");
        text.Append(fw);
        text.Append(".framework\n");
    }
    LoadText(&host, text);
    vsebuild::ConfiguredTree tree = LinuxTree();
    tree.toolchain.platform = Platform::Macos;
    tree.toolchain.sysroot = MakeText("/SDK");
    tree.have_vulkan = false;
    ProbeResults r;
    Text error = MakeText("");
    CHECK_FALSE(vsebuild::RunProbes(tree, &host, "/b", &r, &error));
    CHECK(Mentions(error, "CoreAudio"));
    LoadText(&host, "dir /SDK/System/Library/Frameworks/CoreAudio.framework\n");
    REQUIRE(vsebuild::RunProbes(tree, &host, "/b", &r, &error));
    CHECK(Listed(FindLibrary(r, "AppKit")->targets, "engine_c"));
    CHECK(Listed(FindLibrary(r, "Metal")->link_items, "-framework"));
    REQUIRE(FindLibrary(r, "dl") != nullptr);
    CHECK(FindLibrary(r, "dl")->link_items.Size() == 0);
    CHECK(HasDefine(r, "ENGINE_RHI_HAVE_METAL=1", "rhi_backends"));
    CHECK(HasDefine(r, "ENGINE_RHI_VULKAN_IN_BUILD=0", "rhi"));
    CHECK_FALSE(HasDefine(r, "ENGINE_RHI_HAVE_VULKAN=1", "rhi_vulkan"));
}

TEST_CASE("Syslib lines: CMake's imported targets read as probe names", "[vsebuild][probe]")
{
    CHECK(StringView(vsebuild::ProbeNameOfSyslib("PkgConfig::WaylandClient")) == StringView("wayland-client"));
    CHECK(StringView(vsebuild::ProbeNameOfSyslib("PkgConfig::XfixesClient")) == StringView("xfixes"));
    CHECK(vsebuild::ProbeNameOfSyslib("PkgConfig::Other") == nullptr);
}

namespace
{

// Configures once on `host` (probes only) and returns the cache text.
Text WriteCache(FakeHost* host, const vsebuild::ConfiguredTree& tree)
{
    vsebuild::RecordingHost recording(host);
    ProbeResults r;
    Text error = MakeText("");
    INFO(error.CStr());
    REQUIRE(vsebuild::RunProbes(tree, &recording, "/b", &r, &error));
    Text text = MakeText("");
    vsebuild::WriteConfigureCache(tree.choices, recording, tree, r, &text);
    return text;
}

}  // namespace

TEST_CASE("Configure cache: used while every answer is the same, without running anything", "[vsebuild][probe]")
{
    FakeHost host;
    LoadFixture("probes-linux.txt", &host);
    const vsebuild::ConfiguredTree tree = LinuxTree();
    const Text cache = WriteCache(&host, tree);

    FakeHost again;
    LoadFixture("probes-linux.txt", &again);
    vsebuild::ConfiguredTree read_tree;
    ProbeResults read;
    Text why = MakeText("");
    REQUIRE(vsebuild::ReadConfigureCache(cache, tree.choices, &again, &read_tree, &read, &why));
    CHECK(again.Calls().Size() == 0);
    CHECK(read_tree.toolchain.cxx == StringView("/usr/bin/clang++"));
    CHECK(read_tree.have_vulkan);
    CHECK(read.have_pipewire);
    CHECK(read.slangc == StringView("/usr/bin/slangc"));
    CHECK(Listed(FindLibrary(read, "wayland-client")->link_items, "/usr/lib/libm.so"));
    CHECK(Listed(FindLibrary(read, "pipewire")->include_dirs, "/usr/include/pipewire-0.3"));
    CHECK(HasDefine(read, "ENGINE_RHI_HAVE_VULKAN=1", "rhi_vulkan"));
    CHECK(FindProgram(read, "slangc")->version == StringView("2026.18.2"));
}

TEST_CASE("Configure cache: a tree with a flavor left out is probed again", "[vsebuild][probe]")
{
    FakeHost host;
    LoadFixture("probes-linux.txt", &host);
    vsebuild::ConfiguredTree tree = LinuxTree();
    tree.dropped_flavors.Push(MakeText("tsan: no libtsan"));
    const Text cache = WriteCache(&host, tree);
    vsebuild::ConfiguredTree read_tree;
    ProbeResults read;
    Text why = MakeText("");
    CHECK_FALSE(vsebuild::ReadConfigureCache(cache, tree.choices, &host, &read_tree, &read, &why));
    CHECK(Mentions(why, "flavor was left out"));
}

TEST_CASE("Configure cache: a flavor the compiler never has does not make it probe again", "[vsebuild][probe]")
{
    FakeHost host;
    LoadFixture("probes-linux.txt", &host);
    vsebuild::ConfiguredTree tree = LinuxTree();
    tree.dropped_flavors.Push(MakeText("tsan: MSVC has no ThreadSanitizer"));
    tree.dropped_for_good = 1;
    const Text cache = WriteCache(&host, tree);
    vsebuild::ConfiguredTree read_tree;
    ProbeResults read;
    Text why = MakeText("");
    CHECK(vsebuild::ReadConfigureCache(cache, tree.choices, &host, &read_tree, &read, &why));
    CHECK(read_tree.dropped_for_good == 1);
    // A probe that failed as well still asks again.
    tree.dropped_flavors.Push(MakeText("asan: no runtime"));
    const Text with_probe = WriteCache(&host, tree);
    CHECK_FALSE(vsebuild::ReadConfigureCache(with_probe, tree.choices, &host, &read_tree, &read, &why));
    CHECK(Mentions(why, "flavor was left out"));
}

TEST_CASE("Configure cache: a changed answer, choice, version or a cut text asks again", "[vsebuild][probe]")
{
    FakeHost host;
    LoadFixture("probes-linux.txt", &host);
    const vsebuild::ConfiguredTree tree = LinuxTree();
    const Text cache = WriteCache(&host, tree);
    vsebuild::ConfiguredTree read_tree;
    ProbeResults read;
    Text why = MakeText("");

    struct Change
    {
        const char* lines;
        const char* why;
    };
    for (const Change& change : {
             Change{"env PKG_CONFIG_PATH=/opt/pc\n", "env PKG_CONFIG_PATH"},
             Change{"file /usr/lib/pkgconfig/xfixes.pc = Version: 6.0.3\\nLibs: -lXfixes\n", "read"},
             Change{"file /usr/bin/slangc = a newer build\n", "stamp /usr/bin/slangc"},
             Change{"nofile /usr/include/spa-0.2/spa/param/audio/format-utils.h\n", "spa"},
             Change{"file /usr/local/bin/bash\nenv PATH=/usr/local/bin:/usr/bin\n", "env PATH"},
         })
    {
        INFO(change.lines);
        FakeHost changed;
        LoadFixture("probes-linux.txt", &changed, change.lines);
        CHECK_FALSE(vsebuild::ReadConfigureCache(cache, tree.choices, &changed, &read_tree, &read, &why));
        CHECK(Mentions(why, change.why));
    }

    vsebuild::Choices other;
    vsebuild::CopyChoices(tree.choices, &other);
    other.unity = false;
    CHECK_FALSE(vsebuild::ReadConfigureCache(cache, other, &host, &read_tree, &read, &why));
    CHECK(Mentions(why, "choices"));

    const StringView whole = cache.View();
    CHECK_FALSE(vsebuild::ReadConfigureCache(whole.Substring(0, whole.Length() - 4), tree.choices, &host, &read_tree,
                                             &read, &why));
    CHECK(Mentions(why, "incomplete"));

    Text old_version = MakeText("vsebuild-configure-cache\t1\t0.0.1");
    old_version.Append(whole.Substring(whole.IndexOf('\n')));
    CHECK_FALSE(vsebuild::ReadConfigureCache(old_version, tree.choices, &host, &read_tree, &read, &why));
    CHECK(Mentions(why, "another version"));

    Text damaged = MakeText(whole.Substring(0, whole.IndexOf('\n') + 1));
    damaged.Append("nonsense\tline\n");
    damaged.Append(whole.Substring(whole.IndexOf('\n') + 1));
    CHECK_FALSE(vsebuild::ReadConfigureCache(damaged, tree.choices, &host, &read_tree, &read, &why));
    CHECK(Mentions(why, "damaged"));

    // Without its choices line a cache is not used, whatever the choices are now.
    const usize choices_at = whole.Find("\nchoices\t") + 1;
    const usize choices_end = choices_at + whole.Substring(choices_at).Find("\nq\t") + 1;
    Text no_choices = MakeText(whole.Substring(0, choices_at));
    no_choices.Append(whole.Substring(choices_end));
    CHECK_FALSE(vsebuild::ReadConfigureCache(no_choices, tree.choices, &host, &read_tree, &read, &why));
    CHECK(Mentions(why, "incomplete"));

    CHECK_FALSE(vsebuild::ReadConfigureCache("", tree.choices, &host, &read_tree, &read, &why));
    CHECK(why.Length() == 0);
}

TEST_CASE("Configure cache: what xcrun and vswhere answer from is among the questions", "[vsebuild][probe]")
{
    struct Case
    {
        const char* fixture;
        Platform platform;
        const char* question;
    };
    for (const Case& c : {Case{"macos.txt", Platform::Macos, "/var/db/xcode_select_link"},
                          Case{"macos.txt", Platform::Macos, "DEVELOPER_DIR"},
                          Case{"windows.txt", Platform::Windows, "Microsoft/VisualStudio/Packages/_Instances"}})
    {
        INFO(c.question);
        FakeHost host;
        LoadFixture(c.fixture, &host);
        vsebuild::RecordingHost recording(&host);
        vsebuild::ToolchainRequest request;
        request.platform = c.platform;
        vsebuild::Toolchain t;
        Text error = MakeText("");
        INFO(error.CStr());
        REQUIRE(vsebuild::DiscoverToolchain(request, &recording, &t, &error));
        bool asked = false;
        for (const Text& q : recording.Questions())
        {
            asked = asked || q.View().Contains(c.question);
        }
        CHECK(asked);
    }
}
