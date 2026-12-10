#pragma once
// Runs a build graph (build_graph.h) on the job scheduler: each command in its own process, at most `jobs` at once, the
// longest remaining path first; a command whose hash, inputs, headers and outputs are as the build state recorded them
// is not run again. Each command's output is printed whole when it ends. A stop request (Ctrl-C) ends the running
// commands and starts no more; the state keeps every command that finished.
#include "exec/build_graph.h"

#include "sync/atomic.h"

namespace vsebuild
{

/// How a build runs.
struct ExecOptions
{
    vse::usize jobs = 0;               ///< Commands at once; 0 for the number of processors.
    vse::usize keep_going = 1;         ///< Stop starting commands after this many failures; 0 never stops.
    bool verbose = false;              ///< Print each command line before it runs.
    bool progress = false;             ///< A one-line counter, rewritten in place (for a terminal).
    Text state_dir = MakeText("");     ///< Where the build state and the commands' output files are kept.
    Text tool_version = MakeText("");  ///< Part of every command's hash: another tool version reruns everything.
    /// Read while the build runs: a value above 0 stops it (running commands are killed, none is started).
    const vse::Atomic<int>* stop = nullptr;
    /// Where printed text goes (each piece whole); null for the program's standard output.
    void (*print)(void* user, vse::StringView text) = nullptr;
    void* print_user = nullptr;
    /// Every output the tree can produce (its full graph, every flavor), when the caller knows it: at the end the build
    /// state drops the records of any other output, so it does not grow with outputs that went away. Null keeps every
    /// record (a graph that is part of a tree).
    const List<Text>* known_outputs = nullptr;
    /// Called after each node ends, from the thread that ran it (tests use it to stop a build part way).
    void (*node_done)(void* user, vse::usize node) = nullptr;
    void* node_done_user = nullptr;
};

/// What a build did.
struct BuildResult
{
    vse::usize ran = 0;              ///< Commands run that succeeded.
    vse::usize up_to_date = 0;       ///< Commands not run: nothing they depend on changed.
    vse::usize failed = 0;           ///< Commands that failed (or whose inputs were missing).
    vse::usize skipped = 0;          ///< Commands not run because something they wait for failed, or the build stopped.
    bool interrupted = false;        ///< A stop request ended the build.
    Text state_note = MakeText("");  ///< Why the build state was dropped, when it was.
    List<Text> failures;             ///< The description of each failed command.
    vse::u64 state_load_ms = 0;      ///< Time spent reading the build state.
    vse::u64 commands_ms = 0;        ///< Time from the first command's check to the last command's end.
    vse::u64 state_write_ms = 0;     ///< Time spent writing the build state at the end.

    /// Whether everything that had to run ran and succeeded.
    bool Succeeded() const { return failed == 0 && skipped == 0 && !interrupted; }
};

/// Runs a finalized graph.
///
/// - Returns: false with `error` when the build could not start (a graph not finalized, a command without an output, a
///   state directory that cannot be written); a build that ran and failed returns true with the failures in `result`.
bool RunBuild(const BuildGraph& graph, const ExecOptions& options, BuildResult* result, Text* error);

/// The 128-bit hash of everything that shapes a node's command (the tool version, the command line, the files listed,
/// the dependency style and `hash_extra`).
void HashNode(const BuildNode& node, vse::StringView tool_version, vse::u64* low, vse::u64* high);

/// Installs handlers for Ctrl-C and `SIGTERM`: the first sets the returned flag (give it to `ExecOptions::stop`), a
/// second ends the program at once with status 130.
const vse::Atomic<int>* InstallInterruptHandlers();

/// Writes a command line as a shell would read it back (arguments with blanks or quotes quoted).
void AppendCommandLine(const List<Text>& command, Text* out);

}  // namespace vsebuild
