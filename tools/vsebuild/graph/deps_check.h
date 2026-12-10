#pragma once
// The module dependency check: what `module_deps_check` runs on the tree (ARCHITECTURE.md). Every quoted include of a
// source under the map's `scan` directories is resolved the way the compiler does (the including file's directory, then
// the `include-dir` list in order), both ends are mapped to modules, and an edge between two modules is judged:
//
//   - forbidden: a `forbid` line names it;
//   - upward: the used module's layer is higher;
//   - same layer: equal layers without an `allow` line or a `same-layer-ok` line for the layer.
//
// Besides: a file outside a `platform-dir`'s owners may not include its files; a file under no `platform-dir` may not
// include a `platform-header`; a quoted include that resolves nowhere must be a `system-include`; every scanned file
// needs a module. The `links` keys of the build files are judged like includes (a link named like a module), and a
// `syslib` (a probe's name) may be named in `system_libs` only by its module's build files. Known, scheduled violations
// are in the allow list, one per line:
// `<kind> <from> -> <to> | <reason> | <day that removes it>` (kind edge, platform, syslib or header); an entry that
// matches nothing is stale. What the allow list covers leaves the graph, and what is left must have no cycle.
#include "common.h"
#include "graph/module_map.h"

#include "io/path.h"

namespace vsebuild
{

/// What the check found.
struct DepsReport
{
    List<Text> problems;      ///< One message per problem, in the order the check found them.
    vse::u64 edge_total = 0;  ///< Distinct module edges found from includes.
};

/// Runs the check on a tree.
///
/// - Param root: the tree's root directory.
/// - Param map: the parsed module map (its parse errors are reported as problems first).
/// - Param allowlist_text: the allow list's text.
/// - Param min_edges: a floor on `edge_total` (0: none); a gate that resolves nothing must not pass.
/// - Param out: receives the problems and the count.
/// - Param error: receives why the check could not run: the root is not a directory, or a file or directory under a
///   scan directory cannot be read (a scan directory the tree does not have holds nothing).
/// - Returns: false when the check could not run; then `out` is incomplete.
bool RunDepsCheck(const vse::io::Path& root, const ModuleMap& map, vse::StringView allowlist_text, vse::u64 min_edges,
                  DepsReport* out, Text* error);

}  // namespace vsebuild
