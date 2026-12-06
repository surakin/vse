#pragma once
// What a build runs: nodes, each a command with the files it reads and writes, joined into a graph by the files (a node
// that reads a file another node writes waits for it). The executor (executor.h) runs it.
#include "common.h"

namespace vsebuild
{

/// Where a command reports the headers it read.
enum class DepsKind : vse::u8
{
    None,          ///< It does not: only the listed inputs count.
    Depfile,       ///< A Make-syntax depfile it writes (`-MD -MF`; `BuildNode::depfile`).
    ShowIncludes,  ///< Lines of its output (`/showIncludes`, with `BuildNode::show_includes_prefix`), not printed.
};

/// A node whose command is `{kCopyCommand, from, to}` copies `from` to `to` itself, without running a program (the ASan
/// runtime DLLs put beside the Windows programs).
constexpr const char* kCopyCommand = "vsebuild:copy";

/// One command of a build.
struct BuildNode
{
    Text description = MakeText("");  ///< What it does, as progress and errors show it (`compile engine/x.cpp`).
    /// The program and its arguments, run without a shell. Empty: a group, which runs nothing and only joins its inputs
    /// (its outputs are names, not files).
    List<Text> command;
    List<Text> inputs;      ///< Files it reads; a change to one reruns it.
    List<Text> order_only;  ///< Files that must be built before it runs, whose changes do not rerun it.
    List<Text> outputs;     ///< Files it writes; the first names its record in the build state.
    DepsKind deps = DepsKind::None;
    Text depfile = MakeText("");               ///< `Depfile`: the file the command writes (deleted once read).
    Text show_includes_prefix = MakeText("");  ///< `ShowIncludes`: the localized prefix of the header lines.
    /// Pairs: a temporary file the command writes, then the output it becomes when the command succeeds (renamed, so a
    /// failed or killed command never leaves a half-written output under the real name).
    List<Text> renames;
    /// Commands run one after the other once the command succeeded and its renames are done (embedding a manifest,
    /// splitting debug information out of a program); a failed one fails the node. Part of the hash.
    List<List<Text>> post_commands;
    /// Whatever else shapes what the command does (the environment variables the toolchain reads, a response file's
    /// content): part of the command's hash.
    Text hash_extra = MakeText("");
};

/// The nodes and their links.
///
/// - Thread-safety: thread-compatible; once finalized, read-only and safe to read from any thread.
class BuildGraph
{
public:
    /// Adds a node; returns its index. Not after `Finalize`.
    vse::usize Add(BuildNode node);

    /// Links each input and order-only input to the node that writes it, and orders the nodes.
    ///
    /// - Returns: false with `error` for a file two nodes write (both named) or a cycle (its nodes named in order).
    bool Finalize(Text* error);

    /// Whether `Finalize` succeeded.
    bool Finalized() const { return finalized_; }
    /// The number of nodes.
    vse::usize Size() const { return nodes_.Size(); }
    /// A node.
    const BuildNode& Node(vse::usize index) const { return nodes_[index]; }
    /// Whether a node is a group (no command).
    bool IsGroup(vse::usize index) const { return nodes_[index].command.Size() == 0; }
    /// The nodes that wait for `index` (each once).
    const List<vse::usize>& Dependents(vse::usize index) const { return dependents_[index]; }
    /// How many distinct nodes `index` waits for.
    vse::usize DependencyCount(vse::usize index) const { return dependency_count_[index]; }
    /// The nodes in an order where each comes after those it waits for.
    const List<vse::usize>& Order() const { return order_; }
    /// The node that writes `path`, or `kNoNode`.
    vse::usize Producer(vse::StringView path) const;

    /// What `Producer` returns for a file no node writes.
    static constexpr vse::usize kNoNode = ~vse::usize{0};

private:
    struct OutputEntry
    {
        Text path = MakeText("");
        vse::usize node = 0;
    };
    vse::usize FindOutput(vse::StringView path) const;

    List<BuildNode> nodes_;
    List<List<vse::usize>> dependents_;
    List<vse::usize> dependency_count_;
    List<vse::usize> order_;
    // An open-addressed table of every output path (hashed), so linking 10,000 nodes stays linear.
    List<OutputEntry> outputs_;
    List<vse::usize> slots_;  // index into outputs_ + 1, 0 for empty
    bool finalized_ = false;
};

}  // namespace vsebuild
