#pragma once
// The optional build file, `build.conf`: what a directory says about its target when the scan cannot tell. It is read
// with the settings system's config text (`#` comments, `[sections]`, `key = value`), so keys are lowercase segments of
// letters, digits and `_`, at most three. Top-level keys describe the directory's own target; `[variant.<name>]` adds a
// target built from the same sources, `[step.<name>]` a host step, `[test.<name>]` a test that is not a Catch2 case and
// `[flavor.<plain|asan|tsan>]` holds what applies to one flavor only. A list is one value, its items separated by
// blanks; a list longer than a line continues in keys with a numeric suffix (`sources_2`, `sources_3`, ...), read in
// order. The keys and their meaning are in docs/superpowers/specs/2026-11-29-build-tool-design.md ("The build file in
// full").
#include "common.h"

namespace vsebuild
{

/// One section of a build file: the top level (empty kind) or a `[kind.name]` section.
struct BuildSection
{
    Text kind = MakeText("");  ///< "", "variant", "step", "test" or "flavor".
    Text name = MakeText("");  ///< The section's name; empty at the top level.
    vse::u32 line = 0;         ///< The line of the section's first key (0 for an empty top level).

    /// One key's value: a scalar, or the items of a list (continuations already joined).
    struct Value
    {
        Text key = MakeText("");  ///< The key without its section and without a continuation suffix.
        List<Text> items;         ///< The blank-separated items (a scalar has exactly one).
        vse::u32 line;            ///< The line of the key (of its first part for a continued list).
    };
    List<Value> values;  ///< In file order.

    /// Returns the value of a key, or null.
    const Value* Find(vse::StringView key) const;
};

/// A problem in a build file: its path, a 1-based line and column, and a message.
struct BuildFileProblem
{
    Text file = MakeText("");     ///< The build file's path, relative to the root.
    vse::u32 line;                ///< 1-based (0 when the problem concerns the whole file).
    vse::u32 column;              ///< 1-based (1 when only the line is known).
    Text message = MakeText("");  ///< What is wrong.
    bool warning = false;         ///< A warning (a repeated key: the last one wins) rather than an error.
};

/// A parsed build file.
struct BuildFile
{
    Text path = MakeText("");          ///< Relative to the root, `/`-separated.
    Text dir = MakeText("");           ///< The directory it describes (the path without `/build.conf`).
    BuildSection top;                  ///< The top-level keys.
    List<BuildSection> sections;       ///< `[kind.name]` sections, in file order.
    bool starts_with_comment = false;  ///< Whether the first non-blank line is a comment.
};

/// Parses a build file's text. Every problem (a line the config parser cannot read, an unknown key or section kind, a
/// key that does not belong in its section, a scalar given several items, a bad scalar value, a continuation without
/// its first key) is appended to `problems`; the readable rest is kept.
///
/// - Param path: the file's path relative to the root (`<dir>/build.conf`).
/// - Param text: its contents.
/// - Param out: receives the parsed file.
/// - Param problems: receives the problems, in line order.
void ParseBuildFile(vse::StringView path, vse::StringView text, BuildFile* out, List<BuildFileProblem>* problems);

/// One name a build file links: an item of a `links` key (also `private_links` and the platform forms) or of a
/// `system_libs` key.
struct BuildLink
{
    vse::u32 line = 0;         ///< The line of the key.
    Text name = MakeText("");  ///< The item as written.
    bool system = false;       ///< From a `system_libs` key.
};

/// Lists what a build file links, in file order: the top level first, then each section. `drop_links` is not a link.
///
/// - Param file: the parsed file.
/// - Param out: receives the items, appended.
void BuildLinks(const BuildFile& file, List<BuildLink>* out);

/// Formats a problem as `<file>:<line>:<column>: <message>`.
Text FormatProblem(const BuildFileProblem& problem);

}  // namespace vsebuild
