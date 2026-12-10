#pragma once
// The includes of a source file, as the dependency gate and the build tool read them: a line that starts (after blanks)
// with `#`, then blanks, then `include` or `import` (Objective-C++), then blanks, then a path in quotes or angle
// brackets. Nothing else is interpreted: a commented-out line (`// #include "x.h"`) is not an include, but an include
// inside `#if 0` or `/* ... */` still counts, and so does one inside a platform `#if`, which is what a layering gate
// wants (the edge exists on some platform). A line continuation is not followed.
#include "common.h"
#include "containers/hash_map.h"

#include "io/path.h"

namespace vsebuild
{

/// One include line of a file.
struct IncludeLine
{
    vse::u32 line;  ///< 1-based line number.
    bool angled;    ///< `<...>` rather than `"..."`.
    Text path;      ///< What is between the delimiters (never empty).
};

/// Appends the includes of a file's text to `out`, in line order.
void ScanIncludes(vse::StringView text, List<IncludeLine>* out);

/// Returns the 1-based number of the first line of `text` on which `include` or `import`, then blanks, then the include
/// written with its delimiters (`"path"` or `<path>`) appears anywhere; 0 when no line has it. This is how the gate
/// names the line of a violation.
vse::u32 FindIncludeLine(vse::StringView text, vse::StringView path, bool angled);

/// Whether a path (relative to the root, as written) is there: what the file system answered, kept for the length of
/// one scan, so each path is asked about once (on Windows every question opens the file).
using IncludeAnswers = vse::HashMap<Text, bool, vse::HeapAllocator>;

/// Resolves a quoted include the way the compiler does: the including file's directory first, then `include_dirs` in
/// order. The file system is asked about the path as written (so `ghost/..` needs `ghost`); the result is the path
/// folded (`.` and `..`), relative to the root and `/`-separated.
///
/// - Param root: the tree's root.
/// - Param including_file: the including file, relative to the root.
/// - Param include: what is between the quotes.
/// - Param include_dirs: the directories tried after the file's own, relative to the root.
/// - Param out: receives the resolved path.
/// - Param answers: when given, consulted before the file system and given its new answers.
/// - Returns: false when no directory has the file.
bool ResolveInclude(const vse::io::Path& root, vse::StringView including_file, vse::StringView include,
                    const List<Text>& include_dirs, Text* out, IncludeAnswers* answers = nullptr);

/// Joins two `/`-separated relative paths and folds `.` and `..` (a `..` that climbs above the start is kept).
Text JoinNormalized(vse::StringView base, vse::StringView rel);

/// Returns the directory part of a `/`-separated path (empty for a bare name).
vse::StringView DirectoryOf(vse::StringView path);

}  // namespace vsebuild
