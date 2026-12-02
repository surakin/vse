#pragma once
// The generated header `build_paths.h`: one `inline constexpr char` name per path a program or a test needs from the
// source tree or the build tree, so no target passes a path as a compile definition. Both build systems write it from
// one table (`tools/vsebuild/build_paths.txt`), one header per flavor (`<build>/generated/<flavor>/build_paths.h`),
// found through an include directory.
//
// The table has one entry per line (`#` starts a comment, blank lines are ignored):
//
//     NAME  kind  value  [wide]
//
// - `source <path>`: `<source root>/<path>` (`.` is the root itself).
// - `build <path>`: `<build tree>/<path>`; `{flavor}` is `plain`, `asan` or `tsan` and `{suffix}` is empty, `_asan` or
//   `_tsan`.
// - `program <target>`: the file the target's plain build produces (a program a test starts is not sanitized, so every
//   flavor's header names the same file); the entry is left out when no such target exists on the platform.
// - `compiler`: the configured C++ compiler's path; `sdk`: the macOS SDK path (empty elsewhere).
// - `wide`: also write `NAME_W`, a `wchar_t` string of the same path; `prefix=<text>` (no spaces) writes the text
// before the
//   path, for a string a sanitizer reads before any code can join two (`suppressions=<file>`).
#include "common.h"

namespace vsebuild
{

/// One line of the table.
struct PathEntry
{
    Text name = MakeText("");
    Text kind = MakeText("");
    Text value = MakeText("");
    bool wide = false;
    Text prefix = MakeText("");  ///< Text written before the path (`prefix=suppressions=`).
};

/// What the entries are resolved against, for one flavor.
struct PathValues
{
    Text root = MakeText("");      ///< The source root, absolute.
    Text build = MakeText("");     ///< The build tree, absolute.
    Text flavor = MakeText("");    ///< `plain`, `asan` or `tsan`.
    Text suffix = MakeText("");    ///< The flavor's file suffix (empty, `_asan`, `_tsan`).
    Text compiler = MakeText("");  ///< The C++ compiler.
    Text sdk = MakeText("");       ///< The macOS SDK path, else empty.
    /// `<target>|<file>` for each target that has a plain build: what `program` entries use.
    List<Text> programs;
};

/// Reads the table.
///
/// - Returns: false with `error` (`line N: ...`) for a line with too few words, an unknown kind, a name that is not an
///   identifier, or a name used twice.
bool ParsePathTable(vse::StringView text, List<PathEntry>* out, Text* error);

/// The names of the `program` entries (the targets the table needs a path of).
void PathTablePrograms(const List<PathEntry>& table, List<Text>* out);

/// The header's text for one flavor; a `program` entry with no file in `values.programs` is left out.
Text RenderBuildPaths(const List<PathEntry>& table, const PathValues& values);

}  // namespace vsebuild
