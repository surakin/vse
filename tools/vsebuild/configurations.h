#pragma once
// The named configurations (the six CMake presets), a person's choices for one build tree, and `vsebuild configure`:
// choices in, a toolchain, the sanitizer flavors it can build and the build-wide defines out.
//
// A build tree is `build/vse-<configuration>/`. Its `vsebuild.conf` keeps the choices (config text: `key = value`), so
// a later `vsebuild configure` with no options keeps them and one with options changes only those; every command run
// on the tree reads it.
#include "common.h"
#include "toolchain/toolchain.h"

#include "containers/span.h"

namespace vsebuild
{

/// The build types of CMake, under the same meaning.
enum class BuildType : vse::u8
{
    Debug,           ///< No optimization, debug information (the default).
    Release,         ///< Optimized, no debug information, `NDEBUG`.
    RelWithDebInfo,  ///< Optimized with debug information, `NDEBUG`.
    MinSizeRel,      ///< Optimized for size, `NDEBUG`.
};

/// Returns `debug`, `release`, `relwithdebinfo` or `minsizerel` (also the value of `ENGINE_BUILD_CONFIG`).
const char* BuildTypeName(BuildType type);

/// Parses a build type name, any case.
bool ParseBuildType(vse::StringView name, BuildType* out);

/// A three-way switch: `auto`, `on`, `off`.
enum class AutoSwitch : vse::u8
{
    Auto,
    On,
    Off,
};

/// The sanitizer flavors a tree builds its tests in.
enum class Flavor : vse::u8
{
    Plain,
    Asan,  ///< AddressSanitizer (with UndefinedBehaviorSanitizer on Clang and GCC).
    Tsan,  ///< ThreadSanitizer.
};

/// Returns `plain`, `asan` or `tsan`.
const char* FlavorName(Flavor flavor);

/// One named configuration: what the tool ships with, one per CMake preset.
struct Configuration
{
    const char* name;         ///< `linux`, `windows-msvc`, ...
    const char* summary;      ///< One line for `vsebuild configure` with no configuration.
    Platform platform;        ///< The target platform.
    Arch arch;                ///< The target processor.
    bool compiler_fixed;      ///< Whether the compiler is the configuration's (else `--compiler` picks, Linux).
    CompilerFamily compiler;  ///< The compiler when fixed.
    bool jit;                 ///< LuaJIT's JIT compiler by default (`linux-nojit`: off).
};

/// The configurations, in the order `vsebuild configure` lists them.
vse::Span<const Configuration> Configurations();

/// Returns the configuration of a name, or null.
const Configuration* FindConfiguration(vse::StringView name);

/// A person's choices for one build tree: the CMake options of today, under the same meaning.
struct Choices
{
    Text configuration = MakeText("");  ///< The configuration's name.
    BuildType build_type = BuildType::Debug;
    Text compiler = MakeText("");     ///< Linux: `clang` or `gcc`; empty for Clang when installed, else GCC.
    bool unity = true;                ///< Unity builds (`ENGINE_UNITY_BUILD`).
    bool shared = false;              ///< The engine as one shared library (`ENGINE_BUILD_SHARED`).
    bool compile_only = false;        ///< Build and run nothing (`ENGINE_COMPILE_ONLY`).
    bool split_debug_info = false;    ///< Linux: `-g` and split debug files (`ENGINE_SPLIT_DEBUG_INFO`).
    bool dsym = true;                 ///< macOS: dSYM bundles (`ENGINE_DSYM`).
    bool force_debug_checks = false;  ///< `ENGINE_FORCE_DEBUG_CHECKS`.
    bool force_slow_checks = false;   ///< `ENGINE_FORCE_SLOW_CHECKS`.
    bool jit = true;                  ///< LuaJIT's JIT compiler (`ENGINE_LUAJIT_JIT`).
    AutoSwitch windows_vulkan = AutoSwitch::Auto;  ///< Windows: the Vulkan backend (`ENGINE_WINDOWS_VULKAN`).
    Text vs_install_dir = MakeText("");            ///< `ENGINE_VS_INSTALL_DIR`.
    Text windows_sdk_dir = MakeText("");           ///< `ENGINE_WINDOWS_SDK_DIR`.
    Text windows_sdk_version = MakeText("");       ///< `ENGINE_WINDOWS_SDK_VERSION`.
    Text llvm_dir = MakeText("");                  ///< `ENGINE_LLVM_DIR`.
    Text vulkan_sdk = MakeText("");                ///< `ENGINE_VULKAN_SDK`.
};

/// Copies choices (they hold texts, which do not copy implicitly).
void CopyChoices(const Choices& from, Choices* to);

/// Sets the choices a configuration starts with: debug, unity on, its JIT default.
void DefaultChoices(const Configuration& configuration, Choices* out);

/// One option of `vsebuild configure`, as the command line declares it.
struct ConfigureOption
{
    const char* name;  ///< Without `--`.
    bool takes_value;  ///< `--name value`; otherwise a bare flag.
};

/// The options `vsebuild configure` takes (also `--root`, `--build-dir` and `--fresh`, which are not choices).
vse::Span<const ConfigureOption> ConfigureOptions();

/// Applies one option of the command line to the choices.
///
/// - Returns: false with `error` set for an unknown option or a value it does not take.
bool ApplyOption(vse::StringView name, vse::StringView value, Choices* choices, Text* error);

/// Appends the choices as the text of `vsebuild.conf`.
void WriteChoices(const Choices& choices, Text* out);

/// Reads the text of `vsebuild.conf`.
///
/// - Returns: false with `error` set (the line and what is wrong) when a line cannot be read, a key is unknown, or a
///   value is not one the key takes.
bool ReadChoices(vse::StringView text, Choices* out, Text* error);

/// The options of a sanitizer flavor for a compiler: what a compile and a link of that flavor add. Empty for `Plain`.
void SanitizerOptions(CompilerFamily family, Flavor flavor, List<Text>* compile, List<Text>* link);

/// A configured build tree: the choices, the toolchain, what follows from them.
struct ConfiguredTree
{
    Choices choices;
    Toolchain toolchain;
    /// The toolchain that builds the programs that run during the build (`host = on` targets, the steps' programs),
    /// where it is not the target's own (a cross build sets it and `has_host_toolchain`).
    Toolchain host_toolchain;
    bool has_host_toolchain = false;
    List<Flavor> flavors;        ///< The flavors it builds, `Plain` first.
    List<Text> dropped_flavors;  ///< `asan: <why>` for each flavor left out.
    /// How many of `dropped_flavors` the compiler never has (not probed): these alone do not make a cached configure
    /// ask again.
    vse::usize dropped_for_good = 0;
    bool compile_only = false;  ///< The choice, or forced when the host cannot run the target.
    bool have_vulkan = false;   ///< Whether the Vulkan backend is built.
    List<Text> defines;         ///< The build-wide defines (`ENGINE_BUILD_CONFIG="debug"`, ...).
};

/// Finds the toolchain for the choices, probes the sanitizer flavors by compiling and linking a one-line program in
/// `probe_dir`, and works out what follows (compile-only, Vulkan, defines).
///
/// - Returns: false with `error` set when the configuration is unknown, the toolchain is missing, or a choice cannot be
///   met (`--windows-vulkan=on` without a Vulkan SDK).
bool ResolveTree(const Choices& choices, DiscoveryHost* host, vse::StringView probe_dir, ConfiguredTree* out,
                 Text* error);

/// Appends what `vsebuild configure` prints about a configured tree.
void DescribeTree(const ConfiguredTree& tree, Text* out);

}  // namespace vsebuild
