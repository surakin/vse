#pragma once
// What a configured tree needs from the machine beyond the compilers: the system libraries the CMake build links (no
// more: one CMake only takes headers from, or that is loaded at run time, is not linked), the PipeWire headers, the
// Windows SDK's libraries, Apple's frameworks, the programs the tests run, `slangc`, and the feature defines that
// follow.
#include "configurations.h"

namespace vsebuild
{

/// A system library, a set of headers or a framework a tree uses.
struct LibraryProbe
{
    Text name = MakeText("");  ///< The probe's name: `wayland-client`, `dl`, `pipewire`, `d3d12`, `AppKit`.
    Text cmake_name = MakeText(
        "");               ///< What the CMake build calls it: `PkgConfig::WaylandClient`, `d3d12`, `-framework AppKit`.
    List<Text> targets;    ///< The modules that link it (or take its headers).
    bool required = true;  ///< Whether configure stops without it (the PipeWire headers are optional).
    bool found = false;
    Text version = MakeText("");  ///< From its `.pc` file, when it has one.
    Text source = MakeText(
        "");  ///< How it was found: `pkg-config file`, `library search`, `C library`, `Windows SDK`, ...
    Text note = MakeText("");  ///< Why it is missing, or how it was found when that matters.
    List<Text> include_dirs;   ///< The directories its headers need.
    List<Text> link_items;     ///< What a link adds: library files, `-ldl`, `d3d12.lib`, `-framework AppKit`.
};

/// A program the build or the tests run.
struct ProgramProbe
{
    Text name = MakeText("");     ///< `bash`, `git`, `slangc`, ...
    bool required = false;        ///< Whether configure stops without it.
    Text path = MakeText("");     ///< Where it is (empty when not found).
    Text version = MakeText("");  ///< `slangc` only: what `-v` said.
    Text note = MakeText("");     ///< What it is for, or why it was refused.
};

/// A define the probes decide, and the target it applies to.
struct FeatureDefine
{
    Text define = MakeText("");  ///< `ENGINE_RHI_HAVE_VULKAN=1`.
    Text target = MakeText("");  ///< The CMake target it is set on (each of its flavors too): `rhi_vulkan`.
    bool exported = false;       ///< Whether the target passes it on to what links it (CMake's PUBLIC).
};

/// Everything the probes found.
struct ProbeResults
{
    List<LibraryProbe> libraries;        ///< Libraries, header sets and frameworks.
    List<ProgramProbe> programs;         ///< Programs, `slangc` among them.
    List<FeatureDefine> defines;         ///< The feature defines.
    bool have_pipewire = false;          ///< Linux: the PipeWire and SPA headers were found.
    bool have_slangc = false;            ///< A Slang compiler was found: shaders can be minted again.
    Text slangc = MakeText("");          ///< Its path.
    Text vulkan_headers = MakeText("");  ///< Windows: the build tree's copy of the Vulkan SDK's headers.
};

/// The `slangc` version `BUILD.md` pins: another one mints other bytes.
inline constexpr const char* kPinnedSlangVersion = "2026.18.2";

/// Runs every probe of a configured tree. `build_dir` receives the Windows copy of the Vulkan headers.
///
/// - Returns: false with `error` naming every required library or program that is missing and what to install.
bool RunProbes(const ConfiguredTree& tree, DiscoveryHost* host, vse::StringView build_dir, ProbeResults* out,
               Text* error);

/// Appends what `vsebuild configure` prints about the probes.
void DescribeProbes(const ProbeResults& results, Text* out);

/// Returns whether a `slangc -v` answer is a Slang version (`v2026.18.2`, `2026.18.2`, `2026.18`).
bool IsSlangVersion(vse::StringView text);

}  // namespace vsebuild
