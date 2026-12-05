#pragma once
// `vsebuild vscode`: the entries of `.vscode/tasks.json` (build, test the current phase, test what changed) and of
// `.vscode/launch.json` (one per program and test program), written between two comment lines of the person's own file
// so that what they wrote stays. Both files are JSON with comments, the form VS Code reads.
#include "common.h"
#include "scan/target.h"

namespace vsebuild
{

/// A program the debugger can launch.
struct VscodeProgram
{
    Text name = MakeText("");       ///< The target's name.
    Text path = MakeText("");       ///< Its file in the build tree (absolute).
    Text directory = MakeText("");  ///< The directory to run it in (absolute).
};

struct VscodeRequest
{
    Text root = MakeText("");  ///< The source tree (absolute); paths under it are written `${workspaceFolder}/...`.
    Text build_dir = MakeText("");  ///< The build tree (absolute).
    Text tool = MakeText("");       ///< The vsebuild executable the tasks run (absolute).
    Platform platform = Platform::Linux;
    List<VscodeProgram> programs;  ///< In the order they are written (sorted by name).
};

/// The first and the last line of the block a tool writes into the person's file.
extern const char* const kVscodeBegin;
extern const char* const kVscodeEnd;

/// The task entries: build, test the current phase, test what changed. Each ends with a comma.
Text VscodeTaskEntries(const VscodeRequest& request);

/// The launch entries, one per program: `cppdbg` with gdb (Linux) or lldb (macOS), `cppvsdbg` (Windows). Each ends
/// with a comma.
Text VscodeLaunchEntries(const VscodeRequest& request);

/// The file text with the block of `entries` in the array `array_name` (`tasks`, `configurations`). `existing` empty
/// makes a whole file; a block already there (between the two marker lines) is replaced; otherwise the block goes first
/// in the array, before the person's own entries. False (with `error`) when the array cannot be found, or when only one
/// marker line is there; `existing` is then left alone.
bool MergeVscodeFile(const Text& existing, vse::StringView array_name, const Text& entries, Text* merged, Text* error);

}  // namespace vsebuild
