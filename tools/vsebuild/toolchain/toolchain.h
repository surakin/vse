#pragma once
// The compilers and tools a build tree uses, found without CMake: Clang or GCC on Linux (Clang when it is installed,
// as CMake picks it), Apple clang from the Command Line Tools on macOS (through xcrun), and on Windows MSVC (through
// vswhere) or LLVM's clang-cl, with the Windows SDK from the registry and every include and library directory passed
// as a flag, so no build step reads the environment of a Developer Command Prompt. The rules are the CMake toolchain
// files' (cmake/toolchains/), the overrides keep their names.
#include "common.h"
#include "scan/target.h"
#include "toolchain/host.h"

namespace vsebuild
{

/// Which compiler a toolchain is.
enum class CompilerFamily : vse::u8
{
    Clang,       ///< LLVM's clang++ (Linux).
    Gcc,         ///< GNU g++ (Linux).
    AppleClang,  ///< Apple clang from the Command Line Tools (macOS).
    Msvc,        ///< cl.exe (Windows).
    ClangCl,     ///< LLVM's clang-cl.exe with lld-link, against MSVC's headers and libraries (Windows).
};

/// Returns `clang`, `gcc`, `apple-clang`, `msvc` or `clang-cl`.
const char* CompilerFamilyName(CompilerFamily family);

/// Whether the family takes cl.exe's options (`/W4`, `/Fo`) rather than GCC's.
bool IsMsvcLike(CompilerFamily family);

/// The processor a tree builds for.
enum class Arch : vse::u8
{
    X64,
    Arm64,
};

/// Returns `x64` or `arm64`.
const char* ArchName(Arch arch);

/// A dotted version: `23.1.5`, `19.51.36231`.
struct Version
{
    vse::u32 major = 0;
    vse::u32 minor = 0;
    vse::u32 patch = 0;
};

/// Parses the first `N[.N[.N]]` of a text; false when it does not start with a digit.
bool ParseVersion(vse::StringView text, Version* out);

/// Compares two versions: negative, zero or positive.
int CompareVersion(const Version& a, const Version& b);

/// Compares two dotted texts number by number (`10.0.26100.0` > `10.0.9200.0`, `23` > `9`); a part that is not a number
/// compares as text after the numbers. Used to pick the newest of several installed versions.
int CompareDottedVersions(vse::StringView a, vse::StringView b);

/// The oldest compiler of each family the engine builds with (`BUILD.md`).
Version MinimumVersion(CompilerFamily family);

/// What a configuration asks the discovery for.
struct ToolchainRequest
{
    Platform platform = Platform::Linux;  ///< The target platform.
    Arch arch = Arch::X64;                ///< The target processor.
    /// The compiler: on Linux `Clang` or `Gcc`, or none (`family_given` false) for Clang when it is installed, else GCC
    /// (and `CXX`/`CC` from the environment when set, as CMake reads them).
    CompilerFamily family = CompilerFamily::Clang;
    bool family_given = false;  ///< Whether `family` was chosen.
    // The overrides of the CMake toolchain files, from the command line or (empty here) the environment variable of the
    // same name: ENGINE_VS_INSTALL_DIR, ENGINE_WINDOWS_SDK_DIR, ENGINE_WINDOWS_SDK_VERSION, ENGINE_LLVM_DIR,
    // ENGINE_VULKAN_SDK.
    Text vs_install_dir = MakeText("");       ///< A Visual Studio installation.
    Text windows_sdk_dir = MakeText("");      ///< The Windows Kits 10 root.
    Text windows_sdk_version = MakeText("");  ///< A version directory under it (`10.0.26100.0`).
    Text llvm_dir = MakeText("");             ///< An LLVM installation (holding `bin/clang-cl.exe`).
    Text vulkan_sdk = MakeText("");           ///< A Vulkan SDK (holding `Include/vulkan/vulkan_core.h`).
};

/// The tools a tree builds with.
struct Toolchain
{
    CompilerFamily family = CompilerFamily::Clang;
    Version version;               ///< The compiler's version.
    Text cxx = MakeText("");       ///< The C++ compiler (also the Objective-C++ one on macOS).
    Text cc = MakeText("");        ///< The C compiler.
    Text archiver = MakeText("");  ///< `llvm-ar`/`ar`, `lib.exe`, `llvm-lib.exe`.
    Text linker = MakeText("");    ///< The program that links: the compiler driver, or `link.exe`/`lld-link.exe`.
    Text resource_compiler = MakeText("");  ///< Windows: `rc.exe` of the SDK.
    Text manifest_tool = MakeText("");      ///< Windows: `mt.exe` of the SDK.
    Text dsymutil = MakeText("");           ///< macOS: `dsymutil`, when found.
    Platform platform = Platform::Linux;    ///< The target platform.
    Arch arch = Arch::X64;                  ///< The target processor.
    bool can_run = true;                  ///< Whether the host can run what this toolchain builds (else compile-only).
    Text sysroot = MakeText("");          ///< macOS: the SDK path.
    Text msvc_dir = MakeText("");         ///< Windows: `VC/Tools/MSVC/<version>`.
    Text windows_sdk_dir = MakeText("");  ///< Windows: the Windows Kits 10 root.
    Text windows_sdk_version = MakeText("");  ///< Windows: the SDK version directory.
    Text llvm_dir = MakeText("");             ///< clang-cl: the LLVM installation.
    Text vulkan_sdk = MakeText("");           ///< Windows: the Vulkan SDK found (empty when none).
    List<Text> compile_flags;                 ///< Given to every compile (system include directories, `-arch`, ...).
    List<Text> link_flags;                    ///< Given to every link of a program or shared library.
    List<Text> resource_flags;                ///< Windows: given to every `rc.exe` run.
    List<Text> link_libraries;                ///< Linked into every program (clang-cl: compiler-rt's builtins).
    List<Text> runtime_dirs;                  ///< Directories a test needs on `PATH` (the ASan runtime beside cl.exe).
    List<Text> notes;                         ///< What `vsebuild configure` prints as warnings.
};

/// Finds the toolchain a request names on a machine.
///
/// - Returns: false with `error` set (what is missing, where it was looked for, what to install or set) when it cannot
///   be found or is older than [[MinimumVersion]].
bool DiscoverToolchain(const ToolchainRequest& request, DiscoveryHost* host, Toolchain* out, Text* error);

}  // namespace vsebuild
