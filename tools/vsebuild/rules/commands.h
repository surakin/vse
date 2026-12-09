#pragma once
// The command lines of a build, per compiler family: compiling one translation unit, archiving a static library,
// linking a program or a loadable module. The options are the CMake build's (cmake/EngineCompilerOptions.cmake, the
// root CMakeLists.txt, the toolchain files), so the two builds compile alike; the comparison checks it.
#include "configurations.h"
#include "exec/build_graph.h"

namespace vsebuild
{

/// What one compile needs besides the toolchain.
struct CompileSpec
{
    Language language = Language::Cxx;
    Zone zone = Zone::Production;
    Flavor flavor = Flavor::Plain;
    List<Text> defines;            ///< `NAME` or `NAME=value`: the tree's, the target's, those of what it links.
    List<Text> include_dirs;       ///< Absolute, in search order.
    List<Text> options;            ///< The target's own extra options (vendored code), before the sanitizer's.
    List<Text> flavor_options;     ///< Its extra options for this flavor, after the sanitizer's.
    Text sanitize = MakeText("");  ///< `address` or `thread`: the target's sanitizer whatever the flavor.
    Text source = MakeText("");    ///< Absolute.
    Text object = MakeText("");    ///< Absolute.
    Text depfile = MakeText("");   ///< Absolute; the Make depfile (GCC-like families).
    bool pic = false;              ///< Position-independent code (a shared build, a module's sources).
    bool hidden = false;           ///< Hidden symbols by default (the shared engine build).
    bool universal = false;        ///< macOS: both `-arch x86_64` and `-arch arm64` (a universal program).
};

/// The compile command of one translation unit.
///
/// - Param deps: receives how the compiler reports the headers it read (`Depfile` or `ShowIncludes`).
void CompileCommand(const Toolchain& toolchain, const Choices& choices, const CompileSpec& spec, List<Text>* out,
                    DepsKind* deps);

/// The archive command of a static library: writes `output` whole from `objects` (the GNU-like archivers append, so
/// `output` must be a fresh name: the executor renames it over the library when the command succeeds).
void ArchiveCommand(const Toolchain& toolchain, const List<Text>& objects, vse::StringView output, List<Text>* out);

/// What one link needs besides the toolchain.
struct LinkSpec
{
    TargetKind kind = TargetKind::Program;  ///< `Program`, `Test` or `Module`.
    Flavor flavor = Flavor::Plain;
    Text sanitize = MakeText("");  ///< As `CompileSpec::sanitize`.
    List<Text> objects;            ///< Absolute.
    List<Text> libraries;          ///< Static libraries, absolute, each before the libraries it uses.
    List<Text> extra_inputs;     ///< Files the link reads that no flag shows (an export list): the node waits for them.
    List<Text> whole_libraries;  ///< Those of `libraries` linked whole (nothing dropped for being unreferenced).
    List<Text> system_items;     ///< From the probes: library files, `-ldl`, `d3d12.lib`, `-framework AppKit`.
    List<Text> options;      ///< The target's own linker options (dashes for the GNU-style linkers, slashes for link).
    bool c_only = false;     ///< Everything linked is C: the C compiler links (CMake's C linker language).
    bool group = false;      ///< The libraries need each other (a cycle): GNU `--start-group` on Linux.
    bool universal = false;  ///< macOS: linked for x86-64 and arm64 at once.
    Text alias = MakeText(
        "");  ///< A shared library's soname when it differs from `output`'s file name (a symlink is made).
    Text output = MakeText("");  ///< Absolute.
};

/// The link command of a program, a test program or a loadable module.
void LinkCommand(const Toolchain& toolchain, const Choices& choices, const LinkSpec& spec, List<Text>* out);

/// The file name of a static library, a program or a module named `name` on the toolchain's platform (`libx.a`,
/// `x.lib`, `x`, `x.exe`, `libx.so`, `x.dll`, `libx.dylib`).
Text OutputFileName(const Toolchain& toolchain, TargetKind kind, vse::StringView name);

/// The suffix a flavor adds to a target's name: empty, `_asan` or `_tsan`.
vse::StringView FlavorSuffix(Flavor flavor);

/// The longest command line written out in full; a longer one passes its arguments in a response file (`@file`).
vse::usize ResponseFileLimit(const Toolchain& toolchain);

/// Moves the arguments of a command after the program into a response file when the line is longer than
/// [[ResponseFileLimit]]: `out` keeps the program and gets `@<rsp_path>`, `rsp_text` the file's contents (one argument
/// a line, quoted as the program reads them back). Returns whether it did.
bool UseResponseFile(const Toolchain& toolchain, List<Text>* command, vse::StringView rsp_path, Text* rsp_text);

}  // namespace vsebuild
