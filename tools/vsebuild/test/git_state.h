#pragma once
// What `--affected` asks git: the commit to compare with, the paths that changed since, and whether a change only added
// lines. `git` is run through `os::Process` (a development prerequisite already).
#include "common.h"

namespace vsebuild
{

/// A checkout git is asked about.
struct GitCheckout
{
    Text root = MakeText("");         ///< The directory git runs in.
    Text scratch_dir = MakeText("");  ///< A directory the output files of the git runs are made in.
};

/// The commit `--affected` compares with and why.
struct DiffBase
{
    Text commit = MakeText("");
    Text why = MakeText("");
    Text note = MakeText("");  ///< Said first when not empty: a record that was ignored, a pushed HEAD.
};

/// Runs git with arguments and reads its standard output.
///
/// - Returns: false when git could not be started or exited with a failure; `out` holds what it wrote either way.
bool RunGit(const GitCheckout& git, const List<Text>& arguments, Text* out);

/// Chooses the base, in the order of the script: `since`; the day start recorded by `--start-day`, if it is an ancestor
/// of HEAD and not older than the start of the phase; the merge-base with the upstream branch under the same rule; the
/// last commit that changed `CURRENT_PHASE`; HEAD.
void ChooseDiffBase(const GitCheckout& git, vse::StringView since, DiffBase* out);

/// Lists the paths that changed since `base` (the working tree and the untracked files included), sorted.
bool ChangedPaths(const GitCheckout& git, vse::StringView base, List<Text>* out);

/// Returns whether the change to `path` since `base` only added lines (a new file counts); for the root
/// `CMakeLists.txt` the added lines must also be `add_subdirectory` calls, comments or blank.
bool OnlyAddedLines(const GitCheckout& git, vse::StringView base, vse::StringView path);

/// Records `ref` (HEAD when empty) as the day's start, in the checkout's own git directory.
///
/// - Returns: false with `error` when `ref` is not a commit or the checkout has no git directory.
bool RecordDayStart(const GitCheckout& git, vse::StringView ref, Text* commit, Text* subject, Text* record,
                    Text* error);

}  // namespace vsebuild
