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

/// The directories a scan listed whole, so that a path under one of them that the listing does not hold is not there,
/// without asking the file system (every miss of the candidate directories is such a question).
///
/// The listing cannot answer for a path with a `.` or `..` part (the file system folds it), for a `fixtures` directory
/// (the listing skips them) or for a directory outside `roots`; those are asked. Where the file system ignores case
/// (Windows, macOS) `fold_case` is set and `Add` also keeps each listed path in lower case: a path whose lower-case
/// form is listed is asked as well, because the file system may say it is there.
class ListedTrees
{
public:
    explicit ListedTrees(bool fold_case) : fold_case_(fold_case) {}

    /// A directory (relative to the root, no trailing `/`) the scan listed whole.
    void AddRoot(vse::StringView dir);
    /// A file of the listing (relative to the root).
    void AddFile(vse::StringView path);
    /// True when `path` (as written, relative to the root) is certainly not there.
    bool CertainlyAbsent(vse::StringView path) const;

private:
    List<Text> roots_;
    bool fold_case_;
    vse::HashMap<Text, bool, vse::HeapAllocator> folded_{vse::HeapAllocator::Default()};
    vse::HashMap<Text, bool, vse::HeapAllocator> files_{vse::HeapAllocator::Default()};  // every listed entry
};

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
/// - Param listed: when given, a path it says is certainly absent is not asked of the file system.
/// - Returns: false when no directory has the file.
bool ResolveInclude(const vse::io::Path& root, vse::StringView including_file, vse::StringView include,
                    const List<Text>& include_dirs, Text* out, IncludeAnswers* answers = nullptr,
                    const ListedTrees* listed = nullptr);

/// Joins two `/`-separated relative paths and folds `.` and `..` (a `..` that climbs above the start is kept).
Text JoinNormalized(vse::StringView base, vse::StringView rel);

/// Returns the directory part of a `/`-separated path (empty for a bare name).
vse::StringView DirectoryOf(vse::StringView path);

}  // namespace vsebuild
