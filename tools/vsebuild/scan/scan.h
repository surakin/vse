#pragma once
// The scan: from the source tree to the targets of one platform, with no build file needed where the layout says it
// all.
//
// - Sources are the `.c`, `.cpp`, `.m` and `.mm` files under engine/, game/, demos/, benches/, tools/ and tests/ (never
// a `fixtures/`
//   directory); headers are never compiled. `.c` is C, `.cpp` C++, `.m` Objective-C and `.mm` Objective-C++ (both with
//   ARC).
// - A file is one platform's when a directory of its path is `linux`, `windows` or `macos` (`posix`: Linux and macOS;
//   `dx12`: Windows; `metal`: macOS; `vulkan`: Linux and Windows; `android`, `ios`: none yet), or when its name ends in
//   `_linux`, `_posix`, `_windows` or `_macos` before its extension or before `_test`. Other platforms' files are left
//   out.
// - A file defines an entry point when a line starts (after blanks) with `int main(`, `int wmain(`, `int WINAPI
//   wWinMain(` or `ENGINE_WINDOWED_PROGRAM(`. Windows programs link as console programs; the entry macro's own pragma
//   picks the GUI subsystem.
// - Under engine/, game/, demos/, benches/ and tools/ files belong to the module the map gives them. A module without
// an entry point is a
//   library (none when it has only headers). A module with entry points is one program per entry file, each linking a
//   library `<dir>_lib` of the module's other files (none when there are none), which tests may link too.
// - Under tests/, each first-level directory is a module `tests/<dir>`: a Catch2 test executable `<dir>_tests` of its
//   files without an entry point, and a program per file with one. tests/support is a library `test_support`. Test
//   targets include their own directory and tests/support. A test executable whose sources include
//   `debug/death_test.h` and call `RunInChild` gets tests/debug/support/death_test_child.cpp.
// - Links follow the includes: every module a target's module includes, transitively, is linked through its library;
//   a module's `syslib` lines become the system libraries of its library; a target that links `rhi` also links
//   `rhi/backends`.
// - Flavors: every flavor the platform has (Linux and macOS: plain, asan, tsan; Windows: plain, asan); vendored
//   targets plain only; a build file's `flavors` narrows it.
// - A `build.conf` in a directory adds to or overrides what the scan made there (the keys of the spec); one in a
//   directory the scan made nothing for (third_party/) makes a target of its own.
#include "graph/module_map.h"
#include "scan/target.h"

#include "io/path.h"

namespace vsebuild
{

/// Scans a tree for one platform.
///
/// - Param root: the tree's root.
/// - Param map: the parsed module map.
/// - Param platform: the platform the targets are for.
/// - Param arch: the processor; build-file keys that start `x64_` or `arm64_` (and `macos_x64_`, `macos_arm64_`) and a
///   section's `architectures` key read it.
/// - Param out: receives the targets, the declared steps and tests, and the problems (an unreadable file, a build file
///   error, a source no module owns, an unknown marker item).
/// - Param error: receives why the scan could not run at all (the root cannot be read).
/// - Returns: false when the scan could not run.
bool ScanTree(const vse::io::Path& root, const ModuleMap& map, Platform platform, TargetSet* out, Text* error,
              TargetArch arch = TargetArch::X64);

/// Returns whether a root-relative path belongs to the platform by the rules above.
bool IsForPlatform(vse::StringView path, Platform platform);

/// Returns whether a file's text defines an entry point by the rule above.
bool HasEntryPoint(vse::StringView text);

/// Parses the marker lines (`// vsebuild: <items>`) of a source's text. An unknown item is reported in `problems`.
void ParseMarkers(vse::StringView file, vse::StringView text, List<Marker>* out, List<ScanProblem>* problems);

/// Describes a target set as stable text: one block per target (kind, directory, module, zone, flavors, sources,
/// links, system libraries, defines, include directories), then the problems. The fixture tests compare it.
Text DescribeTargets(const TargetSet& set);

/// What `vsebuild explain` prints for a query: a target's name (its whole description, with the reason for each
/// link), a source file (the targets that compile it and why), or a directory (the targets that belong to it).
///
/// - Returns: false when nothing matches the query (`out` then says so).
bool Explain(const TargetSet& set, vse::StringView query, Text* out);

}  // namespace vsebuild
