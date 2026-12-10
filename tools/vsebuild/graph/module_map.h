#pragma once
// The module map (tools/module_deps_check/modules.txt): which module and layer every file belongs to, where the sources
// are, how quoted includes resolve, and the rules the dependency gate judges edges by. The gate and the build tool read
// the same map. The directives:
//
// - `scan <dir>`: a directory whose sources (and, while CMake exists, CMakeLists.txt files) are read.
// - `exclude <substring>`: a path containing it (with a leading `/`) is neither scanned nor mapped.
// - `include-dir <dir>`: an include directory, tried after the including file's own directory, in this order.
// - `system-include <wildcard>`: a quoted include that is not ours and need not resolve.
// - `module <path> <name> <layer>`: a file, or a directory when the path ends in `/`, belongs to the module; the
//   longest path wins.
// - `layer <module> <layer>`: the layer of a module that has no files of its own.
// - `allow <from> <to>`: a same-layer edge the map permits.
// - `same-layer-ok <layer>`: every module of the layer may use every other (cycles are still checked).
// - `forbid <from> <to>`: an edge that is wrong whatever the layers say.
// - `platform-dir <dir/> <owner/>,...`: only files under an owner directory (or the directory itself) may include its
//   files.
// - `target <cmake-target> <module>`: the module a CMake library or executable belongs to (flavor suffixes stripped).
// - `syslib <name> <module>`: a system library (a CMake imported target) only this module's targets may link.
// - `platform-header <wildcard>`: an angle-bracket header only per-platform code (under a platform-dir) may include.
//
// `#` starts a comment anywhere on a line. Wildcards are io::MatchesWildcard patterns matched against the whole include
// path (`*` matches any run of characters, `/` included; `?` one character).
#include "common.h"

namespace vsebuild
{

/// A layer number: lower layers may be used by higher ones.
using Layer = vse::i64;

/// One `module` line.
struct ModuleRule
{
    Text path;    ///< A file, or a directory when it ends in `/`, relative to the root.
    Text module;  ///< The module's name.
    Layer layer;  ///< The module's layer.
};

/// A `from -> to` pair of module names (`allow`, `forbid`).
struct ModulePair
{
    Text from;  ///< The module that includes or links.
    Text to;    ///< The module it uses.
};

/// One `platform-dir` line.
struct PlatformDir
{
    Text dir;           ///< The per-platform directory (ends in `/`).
    List<Text> owners;  ///< The directories whose files may include its files, besides the directory itself.
};

/// One `target` or `syslib` line: a name and the module that owns it.
struct OwnedName
{
    Text name;    ///< The CMake target or system library.
    Text module;  ///< The module it belongs to.
};

/// A parsed module map.
class ModuleMap
{
public:
    /// Parses the map's text. Lines that cannot be read are collected in `Errors()` (`<file>:<line>: cannot read line:
    /// <text>`), and the rest is kept.
    ///
    /// - Param text: the whole file.
    /// - Param file_name: the name errors report (`modules.txt`).
    void Parse(vse::StringView text, vse::StringView file_name);

    /// The lines that could not be read, as messages.
    const List<Text>& Errors() const { return errors_; }

    /// Finds the module of a root-relative path: the longest `module` path that is the path itself or a directory
    /// (ending in `/`) the path starts with; on a tie the earlier line wins.
    ///
    /// - Returns: the rule, or null when no line maps the path.
    const ModuleRule* MapPath(vse::StringView path) const;

    /// Finds the layer of a module, from its last `module` or `layer` line.
    ///
    /// - Returns: false when no line gives the module a layer.
    bool LayerOf(vse::StringView module, Layer* out) const;

    /// Finds the module a build file's link names: the module itself, or the target the scan makes of a module that has
    /// a layer: its name with `/` as `_` (`rhi_vulkan`), its last component for a program or tool (`rhi_demo`), either
    /// with `_lib` (`renderer_demo_lib`), or `engine` (the shared library of `engine_c`).
    ///
    /// - Returns: false when the name is no module's, such as a vendored library's.
    bool ModuleOfTarget(vse::StringView name, Text* out) const;

    /// Returns whether an unresolved quoted include matches a `system-include` wildcard.
    bool IsSystemInclude(vse::StringView include) const;

    /// Returns whether an angle-bracket include matches a `platform-header` wildcard.
    bool IsPlatformHeader(vse::StringView include) const;

    /// Returns whether a root-relative path is under a `platform-dir`.
    bool IsUnderPlatformDir(vse::StringView path) const;

    /// Returns whether `from -> to` has an `allow` line.
    bool IsAllowed(vse::StringView from, vse::StringView to) const;

    /// Returns whether `from -> to` has a `forbid` line.
    bool IsForbidden(vse::StringView from, vse::StringView to) const;

    /// Returns whether a layer has a `same-layer-ok` line.
    bool IsSameLayerOk(Layer layer) const;

    List<Text> scan_dirs;             ///< `scan` lines, in order.
    List<Text> excludes;              ///< `exclude` lines, in order.
    List<Text> include_dirs;          ///< `include-dir` lines, in order.
    List<Text> system_includes;       ///< `system-include` wildcards.
    List<ModuleRule> modules;         ///< `module` lines, in order.
    List<ModulePair> allows;          ///< `allow` lines.
    List<ModulePair> forbids;         ///< `forbid` lines.
    List<Layer> same_layer_ok;        ///< `same-layer-ok` layers.
    List<PlatformDir> platform_dirs;  ///< `platform-dir` lines, in order.
    List<OwnedName> syslibs;          ///< `syslib` lines, in order.
    List<Text> platform_headers;      ///< `platform-header` wildcards.

private:
    struct LayerLine
    {
        Text module;
        Layer layer;
    };
    List<LayerLine> layers_;  // every `module` and `layer` line's layer, in order (the last one wins)
    List<Text> errors_;
};

/// Splits a line into words separated by blanks (spaces and tabs).
void SplitWords(vse::StringView line, List<vse::StringView>* out);

/// Parses a decimal integer with an optional leading `-`.
///
/// - Returns: false when the text is empty, has another character, or overflows.
bool ParseLayer(vse::StringView text, Layer* out);

}  // namespace vsebuild
