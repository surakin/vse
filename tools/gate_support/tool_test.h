#pragma once
// The support of the tool tests written in C++ (Phase 29 Day 528; they were scripts): run a
// program and keep its exit code and its output, expect a text in it, copy a tree, and stop with a message at the first
// failed check.
#include "gate_support.h"

namespace gates
{

/// What a program printed (standard output and standard error as one stream, except from RunToolInEnvironment) and how
/// it ended.
struct ToolRun
{
    int code = -1;  ///< The exit code; -1 when it did not start or was ended by a signal.
    Text output = vsebuild::MakeText("");
};

/// Prints `message` to standard error and exits with status 1.
[[noreturn]] void Die(StringView message);

/// Runs `program` with `arguments` (found on the PATH when `search_path`). Never fails by itself: a program that does
/// not start has code -1.
ToolRun RunTool(StringView program, const List<Text>& arguments, bool search_path = false);

/// Runs `program` with exactly the environment `environment` (`NAME=value` entries; the parent's own is not passed on)
/// and keeps standard output and standard error apart: `output` of the result is standard output, `error_output`
/// standard error.
ToolRun RunToolInEnvironment(StringView program, const List<Text>& arguments, const List<Text>& environment,
                             Text* error_output);

/// Runs it and dies unless it exits with `expected`; the message names the arguments and holds the output.
ToolRun RunExpecting(StringView program, const List<Text>& arguments, int expected);

/// Dies unless `output` contains `text`.
void ExpectText(StringView text, StringView output);

/// Removes `to` and copies the tree `from` there (`file(REMOVE_RECURSE)` then `file(COPY)`).
void CopyTree(StringView from, StringView to);

/// Removes a directory and everything in it, then creates it empty.
void ResetDirectory(StringView path);

/// Reads a whole file; dies when it cannot be read.
Text ReadOrDie(StringView path);

/// Writes a whole file; dies when it cannot be written.
void WriteOrDie(StringView path, StringView content);

/// The `.blob` files directly in a directory (names only, sorted).
List<Text> BlobsIn(StringView directory);

/// The names in a directory (sorted); empty when it cannot be listed.
List<Text> ListNames(StringView directory);

bool PathExists(StringView path);

/// The neutral foundation headers under `root`, as `#include "<path under engine/foundation>"` lines, for the header
/// checks beside a platform's own headers. Left out: the per-platform directories, generated code, the unity macro
/// pairs, the platform halves of neutral interfaces, and `os/gpu_driver_probe.h` (it includes the Vulkan headers)
/// unless `with_gpu_probe`. Empty when none is found.
Text FoundationHeaderIncludes(StringView root, bool with_gpu_probe);

}  // namespace gates
