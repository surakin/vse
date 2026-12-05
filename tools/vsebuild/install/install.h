#pragma once
// `vsebuild install <prefix>`: the engine's shared library, the public headers and the files a host finds them by,
// written under a prefix and nothing outside it.
#include "common.h"
#include "scan/target.h"

namespace vsebuild
{

/// What an install reads and where it writes. Paths are the tool's text paths (forward slashes).
struct InstallRequest
{
    Text root = MakeText("");  ///< The source tree: `include/engine/*.h` and `abi/engine.exports` are read from it.
    Text build_dir = MakeText(
        "");  ///< The shared tree, its plain flavor built (`include/engine/libengine.so` and its siblings).
    Text prefix = MakeText("");  ///< Where to install: made when it is not there.
    Platform platform = Platform::Linux;
};

/// The ABI version of the library, read from `include/engine/engine_abi_version.h`; false (with `error`) when the
/// header has no `ENGINE_ABI_VERSION_MAJOR` and `_MINOR`.
bool ReadAbiVersion(const Text& header_text, vse::u32* major, vse::u32* minor, Text* error);

/// The text of `lib/pkgconfig/engine.pc`: `Cflags` for the headers and `Libs` naming the library file itself (no
/// development symbolic link is installed, the file layer makes none), with the prefix's `lib` directory as the run
/// path.
Text PkgConfigText(const Text& prefix, Platform platform, vse::u32 major, vse::u32 minor);

/// The text of `lib/cmake/Engine/EngineConfig.cmake`: the imported target `engine::engine` and its properties.
Text CMakeConfigText(Platform platform, vse::u32 major);

/// The text of `lib/cmake/Engine/EngineConfigVersion.cmake`: version `major.minor.0`, compatible within a major
/// version.
Text CMakeVersionText(vse::u32 major, vse::u32 minor);

/// The file of the library as it is installed, relative to the prefix (`lib/libengine.so.1`, `lib/libengine.1.dylib`,
/// `bin/engine.dll`).
Text InstalledLibrary(Platform platform, vse::u32 major);

/// Installs. `manifest` receives the installed files, one prefix-relative path per line in sorted order (the manifest
/// file itself, `share/engine/manifest.txt`, is not among them). Fails (with `error`) when the library is not built
/// (the tree is not a shared one, or `vsebuild build engine` has not run), when a source file cannot be read or a
/// target file cannot be written.
bool Install(const InstallRequest& request, Text* manifest, Text* error);

}  // namespace vsebuild
