#pragma once
// What `vsebuild clean` deletes: the files a plan names as outputs, and only those inside the build tree, or
// (all-files) everything in the tree but its configuration. Nothing outside the tree is touched and no link is
// followed.
#include "common.h"

namespace vsebuild
{

/// What a clean found and did.
struct CleanResult
{
    vse::usize files = 0;  ///< Files, links and directories (a dSYM counts once) removed, or that would be.
    vse::u64 bytes = 0;    ///< Their sizes (a directory counts its own entry only).
    List<Text> removed;    ///< Their paths, in the order given (the dry run's list).
    List<Text> failed;     ///< `<path>: <why>` for each that could not be removed.
    List<Text> outside;    ///< Candidates that are not under the build directory (kept).
};

/// Removes each of `candidates` (absolute paths) that exists and lies under `build_dir`; a candidate whose directory
/// leads out of the tree through a link is `outside`. Absent files are not an error. With `dry_run` nothing is removed.
///
/// - Returns: false when `build_dir` cannot be resolved.
bool CleanFiles(vse::StringView build_dir, const List<Text>& candidates, bool dry_run, CleanResult* result);

/// Removes everything directly in `build_dir` except the names in `keep` (a directory with all it holds), and the state
/// of the build (`.vsebuild/state` and its journal); the names in `keep` stay as they are.
///
/// - Returns: false when `build_dir` cannot be read.
bool CleanEverything(vse::StringView build_dir, const List<Text>& keep, bool dry_run, CleanResult* result);

}  // namespace vsebuild
