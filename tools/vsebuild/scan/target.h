#pragma once
// What the scan decides: the targets of a tree for one platform, with the reason for each decision, so `vsebuild
// explain` can say why. The rules are in scan.h.
#include "common.h"

namespace vsebuild
{

/// The platform a scan is for.
enum class Platform : vse::u8
{
    Linux,
    Windows,
    Macos,
};

/// The processor a scan is for (build files name them `x64` and `arm64`).
enum class TargetArch : vse::u8
{
    X64,
    Arm64,
};

/// Returns `linux`, `windows` or `macos`.
const char* PlatformName(Platform platform);

/// Parses `linux`, `windows` or `macos`.
bool ParsePlatform(vse::StringView name, Platform* out);

/// What a target builds.
enum class TargetKind : vse::u8
{
    Library,      ///< A static library of a module.
    Program,      ///< An executable with its own entry point.
    Test,         ///< A Catch2 test executable (its `main` comes from Catch2).
    Module,       ///< A loadable library (a plugin).
    CompileFail,  ///< Sources that must fail to compile, case by case.
};

/// Returns the kind as a build file writes it (`library`, `program`, ...).
const char* TargetKindName(TargetKind kind);

/// The language a source is compiled as.
enum class Language : vse::u8
{
    C,
    Cxx,
    ObjC,    ///< Objective-C with ARC.
    ObjCxx,  ///< Objective-C++ with ARC.
    Asm,     ///< Assembly with the C preprocessor (`.S`), compiled by the C compiler without a language standard.
};

/// Which options a target's own sources get.
enum class Zone : vse::u8
{
    Production,  ///< engine/, game/, demos/, benches/, tools/: no exceptions, no RTTI, no stack protector, warnings as
                 ///< errors.
    Test,        ///< tests/: exceptions (Catch2) and warnings as errors.
    Vendored,    ///< third_party/: only what its build file says.
};

/// Returns `production`, `test` or `vendored`.
const char* ZoneName(Zone zone);

/// One source of a target.
struct Source
{
    Text path = MakeText("");  ///< Relative to the root.
    Language language;         ///< From the extension or the build file.
    bool entry;                ///< Defines the program's entry point.
};

/// A library a target links and why.
struct Link
{
    Text target = MakeText("");   ///< The linked target's name.
    Text because = MakeText("");  ///< `<file>:<line> includes "<path>"`, `rule: ...` or `build.conf: ...`.
    bool is_private = false;      ///< A `private_links` entry: linked, but its headers and defines go no further (
                                  ///< PRIVATE).
};

/// One `// vsebuild:` marker line of a test source.
struct Marker
{
    Text file = MakeText("");  ///< The source, relative to the root.
    vse::u32 line;             ///< 1-based.
    List<Text> items;          ///< `soak`, `timeout=600`, `env=NAME=value`, ...
};

/// What a `[flavor.<name>]` section gives a target for one flavor only.
struct FlavorValues
{
    Text flavor = MakeText("");    ///< `plain`, `asan` or `tsan`.
    List<Text> defines;            ///< Extra compile definitions in that flavor.
    List<Text> options;            ///< Extra compiler options in that flavor, after the target's.
    List<Text> test_exclude_tags;  ///< Extra Catch2 tags that are not tests in that flavor.
    List<Text> uses;               ///< Targets used (read by path) in that flavor only: `plain_uses`.
};

/// A target and the reasons for it.
struct Target
{
    Text name = MakeText("");  ///< The target's name (flavor suffixes are added later).
    TargetKind kind = TargetKind::Library;
    Text dir = MakeText("");     ///< The directory it belongs to (its build file's directory).
    Text module = MakeText("");  ///< The map module (or `tests/<dir>`) it was made from.
    Zone zone = Zone::Production;
    Text why = MakeText("");         ///< Why it exists (the map line, the entry point, the build file).
    List<Source> sources;            ///< What it compiles, sorted by path.
    List<Link> links;                ///< The libraries it links, in dependency order of discovery.
    List<Text> system_libs;          ///< Probe names (`syslib` lines, `system_libs` keys).
    List<Text> flavors;              ///< `plain`, `asan`, `tsan`.
    List<Text> defines;              ///< Private compile definitions.
    List<Text> public_defines;       ///< Definitions also given to its users.
    List<Text> include_dirs;         ///< Private include directories, relative to the root.
    List<Text> public_include_dirs;  ///< Include directories also given to its users.
    /// What its compiles pass as include directories: `include_dirs`, then the map's `include-dir` lines its sources'
    /// quoted includes (and theirs, transitively) are found through, in the map's order.
    List<Text> compile_include_dirs;
    List<Text> options;        ///< Extra compiler options (vendored code, test probes).
    List<Text> link_options;   ///< Extra linker options of a program or test (`-Wl,--wrap=malloc`, `/STACK:...`).
    List<Text> nojit_defines;  ///< Definitions added when the tree builds LuaJIT without its JIT compiler.
    List<Text> nojit_public_defines;  ///< `nojit_defines`, also given to its users.
    /// Files a step writes that the target compiles (`${build}/gen/lj_vm.S`) or links as they are (`.obj`); absolute
    /// once `${build}` is replaced.
    List<Text> generated_sources;
    bool shared_only = false;    ///< Exists only in a `--shared` tree (the engine's shared library).
    bool whole_archive = false;  ///< Links every library of ours it reaches whole (the shared library: nothing is
                                 ///< dropped).
    Text exports = MakeText(
        "");            ///< The export list (`abi/engine.exports`): the version script, `.def` or symbol list.
    bool host = false;  ///< A program that runs during the build: built with the host toolchain.
    int dsym = -1;  ///< macOS: a dSYM after the link (`dsym = on|off`); -1: the default rule (the demos and benches).
    bool universal = false;    ///< macOS: built for x86-64 and arm64 at once (one fat binary), not the tree's processor
                               ///< alone.
    List<Text> unity_exclude;  ///< Sources kept out of unity batches.
    List<Text> uses;    ///< Targets whose files this one reads by path (`build_paths.h`): built first, not linked.
    bool unity = true;  ///< Whether its sources may be merged into unity batches.
    Text sanitize = MakeText("");   ///< `address` or `thread` whatever the flavor; empty normally.
    List<Text> header_check;        ///< Header globs that get one generated translation unit each.
    List<Text> header_check_files;  ///< The headers the globs name (relative to the root), sorted: the scan lists them.
    List<Text> cases;               ///< Compile-fail cases.
    List<Text> test_exclude_tags;   ///< Catch2 tags that are not tests of this executable.
    /// `NAME=value` of every test of the executable; `{build}` is the build tree, `{label}` the flavor's label of the
    /// tests.
    List<Text> test_env;
    List<Text>
        drop_links;  ///< Targets the includes would link but this one does not (it compiles their sources itself).
    List<Text>
        shared_links;  ///< Shared libraries of ours (a `module` target) the program links by file, with an rpath.
    List<Text> private_system_libs;  ///< System libraries whose include directories only this target's compiles take.
    List<Text> display_tags;  ///< Catch2 tags of the tests that open a window: labelled `display`, one at a time.
    /// The label of the executable's tests in the plain flavor; empty: its directory's name under `tests/`, `none`: no
    /// label. The other flavors are labelled with the flavor's name instead.
    Text test_label = MakeText("");
    List<Text> test_labels;  ///< Further labels of every test of the executable, in every flavor (`crash`).
    /// A word added to the name of every test of the executable (`[portable]`, `[checks off]`), before the flavor's.
    Text test_suffix = MakeText("");
    List<Marker> markers;              ///< Marker lines of its sources.
    List<FlavorValues> flavor_values;  ///< `[flavor.<name>]` values, one entry per flavor named.
    bool variant = false;              ///< Made by a `[variant.<name>]` section (never a module's library for links).
};

/// A `[step.<name>]` or `[test.<name>]` section, kept as written for the days that build steps and run tests.
struct DeclaredSection
{
    Text dir = MakeText("");   ///< The build file's directory.
    Text kind = MakeText("");  ///< `step` or `test`.
    Text name = MakeText("");  ///< The section's name.
};

/// A `[step.<name>]` section: a program run during the build to write files the target named in `target` needs.
struct Step
{
    Text name = MakeText("");
    Text dir = MakeText("");      ///< The build file's directory, relative to the root.
    Text program = MakeText("");  ///< The name of a host program target.
    Text target = MakeText("");   ///< The target whose compiles wait for the step's outputs.
    Text group = MakeText(
        "");               ///< Instead of `target`: a name a build asks for (`vsebuild build shaders`) to run the step.
    List<Text> arguments;  ///< `${source}`, `${build}`, `${dir}`, `${in}`, `${out}`, `${jit_arguments}` allowed.
    List<Text> jit_arguments;  ///< What `${jit_arguments}` stands for when the tree builds the JIT compiler.
    List<Text> inputs;         ///< Relative to `dir`, or `${source}/...`.
    List<Text> outputs;        ///< Under `${build}` (the build tree's directory of `dir`).
};

/// A `[test.<name>]` section: a test that is not a Catch2 case, run as a program with arguments.
struct TestSpec
{
    Text name = MakeText("");     ///< The test's name, .
    Text dir = MakeText("");      ///< The build file's directory, relative to the root.
    Text program = MakeText("");  ///< The name of the program target it runs.
    Text program_path = MakeText(
        "");               ///< Not empty: the program's file itself (a compile-fail case runs the compiler).
    List<Text> arguments;  ///< `${source}`, `${build}` and `${dir}` allowed.
    List<Text> labels;     ///< Besides the phase and the directory's label.
    List<Text> items;      ///< Marker items (`timeout=`, `env=`, `pass_regex=`, `stub=`, ...).
};

/// A problem the scan found: an error stops a build, a warning does not.
struct ScanProblem
{
    bool error;                   ///< Error or warning.
    Text message = MakeText("");  ///< `<file>:<line>:<column>: <what>` where a place is known.
};

/// Everything the scan decided for one platform.
struct TargetSet
{
    Platform platform = Platform::Linux;
    TargetArch arch = TargetArch::X64;  ///< The processor the targets are for.
    List<Target> targets;               ///< Sorted by name.
    List<DeclaredSection> sections;     ///< Steps and non-Catch2 tests declared by build files.
    List<Step> steps;                   ///< The steps of this platform.
    List<TestSpec> tests;               ///< The non-Catch2 tests of this platform.
    List<ScanProblem> problems;         ///< Errors and warnings, in the order found.

    /// Returns the target with this name, or null.
    const Target* Find(vse::StringView name) const;
};

}  // namespace vsebuild
