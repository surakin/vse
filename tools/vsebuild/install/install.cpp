#include "install/install.h"

#include "algorithm.h"
#include "cstr/format.h"
#include "exec/files.h"
#include "io/directory.h"
#include "io/file_system.h"
#include "io/path.h"
#include "toolchain/host.h"

namespace vsebuild
{
namespace
{

using vse::StringView;
using vse::u32;
using vse::usize;

bool Native(StringView text, vse::io::Path* out)
{
    return text.Length() > 0 && vse::io::Path::Parse(text, vse::io::NativePathStyle(), out);
}

// The number after `name` in a `#define name 1` line; false when there is none.
bool DefinedNumber(StringView text, StringView name, u32* out)
{
    for (usize at = 0; at < text.Length();)
    {
        const usize end = text.Substring(at).IndexOf('\n');
        const StringView line = end == text.Length() - at ? text.Substring(at) : text.Substring(at, end);
        at += end + 1;
        usize i = 0;
        while (i < line.Length() && (line[i] == ' ' || line[i] == '\t'))
        {
            ++i;
        }
        const StringView rest = line.Substring(i);
        if (!rest.StartsWith("#define "))
        {
            continue;
        }
        StringView tail = rest.Substring(8);
        while (tail.Length() > 0 && tail[0] == ' ')
        {
            tail = tail.Substring(1);
        }
        if (!tail.StartsWith(name) || tail.Length() <= name.Length() || tail[name.Length()] != ' ')
        {
            continue;
        }
        tail = tail.Substring(name.Length());
        u32 value = 0;
        usize digits = 0;
        for (usize k = 0; k < tail.Length(); ++k)
        {
            if (tail[k] == ' ' && digits == 0)
            {
                continue;
            }
            if (tail[k] < '0' || tail[k] > '9')
            {
                break;
            }
            value = value * 10 + static_cast<u32>(tail[k] - '0');
            ++digits;
        }
        if (digits > 0)
        {
            *out = value;
            return true;
        }
    }
    return false;
}

Text Number(u32 value)
{
    char buffer[16];
    vse::FormatTo(buffer, sizeof(buffer), "%u", static_cast<unsigned>(value));
    return MakeText(buffer);
}

StringView LibraryExtension(Platform platform)
{
    return platform == Platform::Windows ? ".dll" : platform == Platform::Macos ? ".dylib" : ".so";
}

// Copies a file, making its directory first; the installed copy is read and write for its owner and read for the rest.
bool CopyInto(StringView from, StringView to, List<Text>* installed, StringView prefix, Text* error)
{
    vse::io::Path source;
    vse::io::Path target;
    if (!Native(from, &source) || !Native(to, &target) || !MakeParentDirectories(to))
    {
        *error = Concat({"cannot make the directory of ", to});
        return false;
    }
    if (!vse::io::Copy(source, target, true).Ok())
    {
        *error = Concat({"cannot copy ", from, " to ", to});
        return false;
    }
    installed->Push(MakeText(to.Substring(prefix.Length() + 1)));
    return true;
}

bool WriteInto(StringView to, StringView text, List<Text>* installed, StringView prefix, Text* error)
{
    if (!MakeParentDirectories(to) || !WriteFileReplacing(to, text))
    {
        *error = Concat({"cannot write ", to});
        return false;
    }
    installed->Push(MakeText(to.Substring(prefix.Length() + 1)));
    return true;
}

}  // namespace

bool ReadAbiVersion(const Text& header_text, u32* major, u32* minor, Text* error)
{
    if (!DefinedNumber(header_text.View(), "ENGINE_ABI_VERSION_MAJOR", major) ||
        !DefinedNumber(header_text.View(), "ENGINE_ABI_VERSION_MINOR", minor))
    {
        *error = MakeText(
            "include/engine/engine_abi_version.h has no ENGINE_ABI_VERSION_MAJOR and ENGINE_ABI_VERSION_MINOR");
        return false;
    }
    return true;
}

Text InstalledLibrary(Platform platform, u32 major)
{
    const Text n = Number(major);
    if (platform == Platform::Windows)
    {
        return MakeText("bin/engine.dll");
    }
    if (platform == Platform::Macos)
    {
        return Concat({"lib/libengine.", n.View(), ".dylib"});
    }
    return Concat({"lib/libengine.so.", n.View()});
}

Text PkgConfigText(const Text& prefix, Platform platform, u32 major, u32 minor)
{
    const Text version = Concat({Number(major).View(), ".", Number(minor).View(), ".0"});
    Text out = MakeText("# Written by `vsebuild install`: the engine's C API as a shared library.\n");
    // A space in a path is written `\ `, as pkg-config reads it.
    Text escaped = MakeText("");
    for (usize i = 0; i < prefix.Length(); ++i)
    {
        if (prefix.View()[i] == ' ')
        {
            escaped.Append('\\');
        }
        escaped.Append(prefix.View()[i]);
    }
    out.Append(Concat({"prefix=", escaped.View(), "\n"}).View());
    out.Append("libdir=${prefix}/lib\nincludedir=${prefix}/include\n\n");
    out.Append("Name: engine\nDescription: Visual Storm Engine, the C API of the engine library\n");
    out.Append(Concat({"Version: ", version.View(), "\n"}).View());
    out.Append("Cflags: -I${includedir}\n");
    if (platform == Platform::Windows)
    {
        out.Append("Libs: ${libdir}/engine.lib\n");
    }
    else
    {
        // The file itself: the library has a version in its name and no development link beside it.
        const Text file = platform == Platform::Macos ? Concat({"libengine.", Number(major).View(), ".dylib"})
                                                      : Concat({"libengine.so.", Number(major).View()});
        out.Append(Concat({"Libs: ${libdir}/", file.View(), " -Wl,-rpath,${libdir}\n"}).View());
    }
    return out;
}

Text CMakeConfigText(Platform platform, u32 major)
{
    Text out = MakeText(
        "# Written by `vsebuild install`: find_package(Engine) gives the imported target engine::engine,\n"
        "# the engine as a shared library, whose include path is the installed public headers only.\n"
        "get_filename_component(_engine_prefix \"${CMAKE_CURRENT_LIST_DIR}/../../..\" ABSOLUTE)\n"
        "if(NOT TARGET engine::engine)\n"
        "  add_library(engine::engine SHARED IMPORTED)\n"
        "  set_target_properties(engine::engine PROPERTIES\n"
        "    INTERFACE_INCLUDE_DIRECTORIES \"${_engine_prefix}/include\"\n");
    const Text file = InstalledLibrary(platform, major);
    out.Append(Concat({"    IMPORTED_LOCATION \"${_engine_prefix}/", file.View(), "\"\n"}).View());
    if (platform == Platform::Windows)
    {
        out.Append("    IMPORTED_IMPLIB \"${_engine_prefix}/lib/engine.lib\")\n");
    }
    else if (platform == Platform::Macos)
    {
        out.Append(Concat({"    IMPORTED_SONAME \"@rpath/libengine.", Number(major).View(), ".dylib\")\n"}).View());
    }
    else
    {
        out.Append(Concat({"    IMPORTED_SONAME \"libengine.so.", Number(major).View(), "\")\n"}).View());
    }
    out.Append("endif()\nunset(_engine_prefix)\n");
    return out;
}

Text CMakeVersionText(u32 major, u32 minor)
{
    const Text m = Number(major);
    const Text version = Concat({m.View(), ".", Number(minor).View(), ".0"});
    Text out = MakeText("# Written by `vsebuild install`: the same major version is compatible.\n");
    out.Append(Concat({"set(PACKAGE_VERSION \"", version.View(), "\")\n"}).View());
    out.Append(
        Concat({"if(PACKAGE_VERSION VERSION_LESS PACKAGE_FIND_VERSION OR NOT PACKAGE_FIND_VERSION_MAJOR STREQUAL \"",
                m.View(), "\")\n"})
            .View());
    out.Append("  set(PACKAGE_VERSION_COMPATIBLE FALSE)\nelse()\n  set(PACKAGE_VERSION_COMPATIBLE TRUE)\n");
    out.Append(
        "  if(PACKAGE_FIND_VERSION STREQUAL PACKAGE_VERSION)\n    set(PACKAGE_VERSION_EXACT TRUE)\n  endif()\nendif()\n");
    return out;
}

bool Install(const InstallRequest& request, Text* manifest, Text* error)
{
    const StringView prefix = request.prefix.View();
    if (prefix.Length() == 0 || prefix == StringView("/"))
    {
        *error = MakeText("the prefix is empty or the root of the file system");
        return false;
    }
    Text abi_text = MakeText("");
    if (!ReadWholeFile(JoinPath(request.root, "include/engine/engine_abi_version.h").View(), &abi_text))
    {
        *error = MakeText("cannot read include/engine/engine_abi_version.h");
        return false;
    }
    u32 major = 0;
    u32 minor = 0;
    if (!ReadAbiVersion(abi_text, &major, &minor, error))
    {
        return false;
    }
    const bool windows = request.platform == Platform::Windows;
    const Text built_dir = JoinPath(request.build_dir, "include/engine");
    const Text built = JoinPath(built_dir, windows ? "engine.dll"
                                                   : Concat({"libengine", LibraryExtension(request.platform)}).View());
    if (!PathExists(built.View()))
    {
        *error = Concat({built.View(),
                         " is not built: install needs a shared tree (`vsebuild configure <configuration> --shared`)"
                         " with `vsebuild build engine` run"});
        return false;
    }
    // What an earlier install left (its manifest): removed below when this one does not write it again.
    List<Text> earlier;
    {
        Text old_manifest = MakeText("");
        if (ReadWholeFile(JoinPath(prefix, "share/engine/manifest.txt").View(), &old_manifest))
        {
            usize at = 0;
            const StringView text = old_manifest.View();
            while (at < text.Length())
            {
                const usize end = text.Substring(at).IndexOf('\n');
                const StringView line = text.Substring(at, end);
                at += end + 1;
                // Only a plain path under the prefix is ever removed.
                if (line.Length() > 0 && line[0] != '/' && line.Find("..") == line.Length() &&
                    line.Find(":") == line.Length())
                {
                    earlier.Push(MakeText(line));
                }
            }
        }
    }
    List<Text> installed;
    // The public headers: every .h of include/engine, the only headers a host needs.
    const Text include_dir = JoinPath(request.root, "include/engine");
    vse::io::Path include_path;
    vse::Vector<vse::io::DirectoryItem> items;
    if (!Native(include_dir.View(), &include_path) || !vse::io::ListDirectory(include_path, true, &items).Ok())
    {
        *error = Concat({"cannot list ", include_dir.View()});
        return false;
    }
    for (const vse::io::DirectoryItem& item : items)
    {
        const StringView name = item.name.View();
        if (!name.EndsWith(".h"))
        {
            continue;
        }
        if (!CopyInto(JoinPath(include_dir, name).View(),
                      JoinPath(prefix, Concat({"include/engine/", name}).View()).View(), &installed, prefix, error))
        {
            return false;
        }
    }
    if (!CopyInto(built.View(), JoinPath(prefix, InstalledLibrary(request.platform, major).View()).View(), &installed,
                  prefix, error))
    {
        return false;
    }
    if (windows)
    {
        // The import library, and the symbols when they were written beside the library.
        if (!CopyInto(JoinPath(built_dir, "engine.lib").View(), JoinPath(prefix, "lib/engine.lib").View(), &installed,
                      prefix, error))
        {
            return false;
        }
        const Text pdb = JoinPath(built_dir, "engine.pdb");
        if (PathExists(pdb.View()) &&
            !CopyInto(pdb.View(), JoinPath(prefix, "bin/engine.pdb").View(), &installed, prefix, error))
        {
            return false;
        }
    }
    if (!WriteInto(JoinPath(prefix, "lib/pkgconfig/engine.pc").View(),
                   PkgConfigText(request.prefix, request.platform, major, minor).View(), &installed, prefix, error) ||
        !WriteInto(JoinPath(prefix, "lib/cmake/Engine/EngineConfig.cmake").View(),
                   CMakeConfigText(request.platform, major).View(), &installed, prefix, error) ||
        !WriteInto(JoinPath(prefix, "lib/cmake/Engine/EngineConfigVersion.cmake").View(),
                   CMakeVersionText(major, minor).View(), &installed, prefix, error))
    {
        return false;
    }
    vse::Sort(vse::Span<Text>(installed.Data(), installed.Size()),
              [](const Text& a, const Text& b) { return a.View() < b.View(); });
    for (const Text& file : earlier)
    {
        bool again = false;
        for (const Text& now : installed)
        {
            again = again || now.View() == file.View();
        }
        if (!again && !RemoveFile(JoinPath(prefix, file.View()).View()))
        {
            *error = Concat({"cannot remove ", file.View(), ", left by an earlier install"});
            return false;
        }
    }
    *manifest = MakeText("");
    for (const Text& file : installed)
    {
        manifest->Append(file.View());
        manifest->Append('\n');
    }
    List<Text> ignored;
    return WriteInto(JoinPath(prefix, "share/engine/manifest.txt").View(), manifest->View(), &ignored, prefix, error);
}

}  // namespace vsebuild
