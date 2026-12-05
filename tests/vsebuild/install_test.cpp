// `vsebuild install`: the package files it writes and what it installs, from a scratch source tree and a scratch build
// tree that hold a stand-in library file.
#include "exec/files.h"
#include "install/install.h"
#include "io/directory.h"
#include "toolchain/host.h"

#include <catch2/catch_test_macros.hpp>
#include "build_paths.h"

namespace
{

using vsebuild::Concat;
using vsebuild::MakeText;
using vsebuild::Platform;
using vsebuild::Text;

bool InstallHas(const Text& text, const char* needle)
{
    const vse::StringView view = text.View();
    return view.Find(vse::StringView(needle)) != view.Length();
}

struct Scratch
{
    Text dir = MakeText("");
    Text root = MakeText("");
    Text build = MakeText("");
    Text prefix = MakeText("");

    explicit Scratch(const char* name)
    {
        dir = Concat({vse::build_paths::INSTALL_TEST_TMP_DIR, "/", name});
        root = Concat({dir.View(), "/src"});
        build = Concat({dir.View(), "/build"});
        prefix = Concat({dir.View(), "/prefix"});
        Remove();
        REQUIRE(vsebuild::MakeDirectories(Concat({root.View(), "/include/engine"}).View()));
        REQUIRE(vsebuild::MakeDirectories(Concat({build.View(), "/include/engine"}).View()));
        Write("src/include/engine/engine_abi_version.h",
              "#ifndef X\n#define ENGINE_ABI_VERSION_MAJOR 3\n#define ENGINE_ABI_VERSION_MINOR 2\n#endif\n");
        Write("src/include/engine/engine_c.h", "/* c */\n");
        Write("src/include/engine/engine.h", "/* hpp */\n");
        Write("src/include/engine/build.conf", "defines = X\n");  // not a header: not installed
        Write("build/include/engine/libengine.so", "ELF stand-in\n");
    }

    ~Scratch() { Remove(); }

    void Remove()
    {
        vse::io::Path path;
        if (vse::io::Path::Parse(dir.View(), vse::io::NativePathStyle(), &path))
        {
            vse::io::Directory::RemoveAll(path);
        }
    }

    void Write(const char* relative, const char* text)
    {
        const Text path = Concat({dir.View(), "/", relative});
        REQUIRE(vsebuild::MakeParentDirectories(path.View()));
        REQUIRE(vsebuild::WriteFileReplacing(path.View(), text));
    }

    vsebuild::InstallRequest Request(Platform platform) const
    {
        vsebuild::InstallRequest request;
        request.root = MakeText(root.View());
        request.build_dir = MakeText(build.View());
        request.prefix = MakeText(prefix.View());
        request.platform = platform;
        return request;
    }
};

}  // namespace

TEST_CASE("install: the ABI version comes from the header's two defines", "[vsebuild][install]")
{
    vse::u32 major = 0;
    vse::u32 minor = 0;
    Text error = MakeText("");
    CHECK(vsebuild::ReadAbiVersion(
        MakeText("#define ENGINE_ABI_VERSION_MAJOR 12\n  #define ENGINE_ABI_VERSION_MINOR   7 // x\n"), &major, &minor,
        &error));
    CHECK(major == 12);
    CHECK(minor == 7);
    CHECK_FALSE(vsebuild::ReadAbiVersion(MakeText("#define ENGINE_ABI_VERSION_MAJOR 1\n"), &major, &minor, &error));
    CHECK(InstallHas(error, "ENGINE_ABI_VERSION_MAJOR"));
    CHECK_FALSE(vsebuild::ReadAbiVersion(
        MakeText("#define ENGINE_ABI_VERSION_MAJORX 1\n#define ENGINE_ABI_VERSION_MINOR 0\n"), &major, &minor, &error));
}

TEST_CASE("install: engine.pc names the headers, the library file and the run path", "[vsebuild][install]")
{
    const Text linux_pc = vsebuild::PkgConfigText(MakeText("/opt/e"), Platform::Linux, 3, 2);
    CHECK(InstallHas(linux_pc, "prefix=/opt/e\n"));
    CHECK(InstallHas(vsebuild::PkgConfigText(MakeText("/my sdk/e"), Platform::Linux, 3, 2), "prefix=/my\\ sdk/e\n"));
    CHECK(InstallHas(linux_pc, "Version: 3.2.0\n"));
    CHECK(InstallHas(linux_pc, "Cflags: -I${includedir}\n"));
    CHECK(InstallHas(linux_pc, "Libs: ${libdir}/libengine.so.3 -Wl,-rpath,${libdir}\n"));
    CHECK(InstallHas(vsebuild::PkgConfigText(MakeText("/p"), Platform::Macos, 1, 0),
                     "Libs: ${libdir}/libengine.1.dylib -Wl,-rpath,${libdir}\n"));
    CHECK(
        InstallHas(vsebuild::PkgConfigText(MakeText("C:/p"), Platform::Windows, 1, 0), "Libs: ${libdir}/engine.lib\n"));
}

TEST_CASE("install: EngineConfig.cmake defines engine::engine for each platform", "[vsebuild][install]")
{
    const Text linux_config = vsebuild::CMakeConfigText(Platform::Linux, 3);
    CHECK(InstallHas(linux_config, "add_library(engine::engine SHARED IMPORTED)"));
    CHECK(InstallHas(linux_config, "IMPORTED_LOCATION \"${_engine_prefix}/lib/libengine.so.3\""));
    CHECK(InstallHas(linux_config, "IMPORTED_SONAME \"libengine.so.3\""));
    CHECK(InstallHas(linux_config, "INTERFACE_INCLUDE_DIRECTORIES \"${_engine_prefix}/include\""));
    CHECK(InstallHas(vsebuild::CMakeConfigText(Platform::Macos, 3), "IMPORTED_SONAME \"@rpath/libengine.3.dylib\""));
    const Text windows_config = vsebuild::CMakeConfigText(Platform::Windows, 3);
    CHECK(InstallHas(windows_config, "IMPORTED_LOCATION \"${_engine_prefix}/bin/engine.dll\""));
    CHECK(InstallHas(windows_config, "IMPORTED_IMPLIB \"${_engine_prefix}/lib/engine.lib\""));
    const Text version = vsebuild::CMakeVersionText(3, 2);
    CHECK(InstallHas(version, "set(PACKAGE_VERSION \"3.2.0\")"));
    CHECK(InstallHas(version, "NOT PACKAGE_FIND_VERSION_MAJOR STREQUAL \"3\""));
}

TEST_CASE("install: the headers, the library and the package files go under the prefix and are listed",
          "[vsebuild][install]")
{
    Scratch s("files");
    Text manifest = MakeText("");
    Text error = MakeText("");
    REQUIRE(vsebuild::Install(s.Request(Platform::Linux), &manifest, &error));
    INFO(error.CStr());
    CHECK(manifest.View() == vse::StringView("include/engine/engine.h\n"
                                             "include/engine/engine_abi_version.h\n"
                                             "include/engine/engine_c.h\n"
                                             "lib/cmake/Engine/EngineConfig.cmake\n"
                                             "lib/cmake/Engine/EngineConfigVersion.cmake\n"
                                             "lib/libengine.so.3\n"
                                             "lib/pkgconfig/engine.pc\n"));
    Text file = MakeText("");
    REQUIRE(vsebuild::ReadWholeFile(Concat({s.prefix.View(), "/lib/libengine.so.3"}).View(), &file));
    CHECK(file.View() == vse::StringView("ELF stand-in\n"));
    CHECK_FALSE(vsebuild::PathExists(Concat({s.prefix.View(), "/include/engine/build.conf"}).View()));
    Text recorded = MakeText("");
    REQUIRE(vsebuild::ReadWholeFile(Concat({s.prefix.View(), "/share/engine/manifest.txt"}).View(), &recorded));
    CHECK(recorded.View() == manifest.View());
    Text pc = MakeText("");
    REQUIRE(vsebuild::ReadWholeFile(Concat({s.prefix.View(), "/lib/pkgconfig/engine.pc"}).View(), &pc));
    CHECK(InstallHas(pc, s.prefix.CStr()));
    // Installing again over the same prefix gives the same result.
    Text again = MakeText("");
    REQUIRE(vsebuild::Install(s.Request(Platform::Linux), &again, &error));
    CHECK(again.View() == manifest.View());
}

TEST_CASE("install: a library that is not built, and a prefix that is the root, are refused", "[vsebuild][install]")
{
    Scratch s("refused");
    Text manifest = MakeText("");
    Text error = MakeText("");
    vsebuild::InstallRequest missing = s.Request(Platform::Linux);
    missing.build_dir = Concat({s.dir.View(), "/nowhere"});
    CHECK_FALSE(vsebuild::Install(missing, &manifest, &error));
    CHECK(InstallHas(error, "is not built"));
    CHECK(InstallHas(error, "--shared"));
    CHECK_FALSE(vsebuild::PathExists(Concat({s.prefix.View(), "/include"}).View()));
    vsebuild::InstallRequest root_prefix = s.Request(Platform::Linux);
    root_prefix.prefix = MakeText("/");
    CHECK_FALSE(vsebuild::Install(root_prefix, &manifest, &error));
    CHECK(InstallHas(error, "prefix"));
}

TEST_CASE("install: a file an earlier install wrote and this one does not is removed, a file of the person's is kept",
          "[vsebuild][install]")
{
    Scratch s("stale");
    Text manifest = MakeText("");
    Text error = MakeText("");
    REQUIRE(vsebuild::Install(s.Request(Platform::Linux), &manifest, &error));
    s.Write("prefix/lib/libother.so", "not ours\n");
    // The ABI major version moves on: the library has another name, and a header is gone.
    s.Write("src/include/engine/engine_abi_version.h",
            "#define ENGINE_ABI_VERSION_MAJOR 4\n#define ENGINE_ABI_VERSION_MINOR 0\n");
    REQUIRE(vsebuild::RemoveFile(Concat({s.root.View(), "/include/engine/engine.h"}).View()));
    REQUIRE(vsebuild::Install(s.Request(Platform::Linux), &manifest, &error));
    CHECK(vsebuild::PathExists(Concat({s.prefix.View(), "/lib/libengine.so.4"}).View()));
    CHECK_FALSE(vsebuild::PathExists(Concat({s.prefix.View(), "/lib/libengine.so.3"}).View()));
    CHECK_FALSE(vsebuild::PathExists(Concat({s.prefix.View(), "/include/engine/engine.h"}).View()));
    CHECK(vsebuild::PathExists(Concat({s.prefix.View(), "/lib/libother.so"}).View()));
    CHECK_FALSE(InstallHas(manifest, "libengine.so.3"));
}
