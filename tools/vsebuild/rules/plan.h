#pragma once
// From what the scan decided and what configure found to the commands of a build: one compile per translation unit
// (unity batches of 16 sources per language, or one per source), one archive per static library, one link per program,
// test program and module, in every flavor asked; and the entries of compile_commands.json.
//
// Layout of a build tree (`<build>` is build/vse-<configuration>):
//
// - `<build>/<target dir>/<file>`: a library, program or module (`libio.a`, `vsebuild`, `vsebuild_asan`).
// - `<build>/<target dir>/<name>.dir/`: its objects (`<source path>.o`, `.obj` on Windows), their depfiles (`.d`), its
//   unity files (`unity_<n>_<cxx|c|mm|m>.<ext>`) and response files (`.rsp`).
#include "probe/probes.h"
#include "rules/commands.h"
#include "scan/target.h"

namespace vsebuild
{

/// What to plan.
/// One export list file of a target.
struct ExportList
{
    Text path = MakeText("");
    Text text = MakeText("");
};

struct PlanRequest
{
    Text root = MakeText("");       ///< The tree's root, absolute.
    Text build_dir = MakeText("");  ///< The build tree, absolute.
    /// Target names to build, a flavor suffix allowed (`vsebuild`, `io_tests_asan`), with what they link; empty for
    /// every target of the flavors below (compile-fail targets excepted).
    List<Text> targets;
    /// The flavors of the targets named without a suffix (and of every target when none is named).
    List<Flavor> flavors;
    /// The flavors are "every flavor the tree builds" (`--flavor all`): a target named without a suffix is built in
    /// those it has and the others are skipped, where a flavor asked by name that a named target lacks is refused.
    bool all_flavors = false;
    /// The text of `tools/vsebuild/build_paths.txt`, empty when the tree has none: the plan then writes
    /// `<build>/generated/<flavor>/build_paths.h` for each flavor it plans and gives the targets of ours that directory
    /// as an include directory.
    Text build_paths_table = MakeText("");
    /// The export lists the targets name (`exports =`): the path as the build file wrote it and the file's text (empty
    /// when it could not be read).
    List<ExportList> exports;
};

/// A file the plan needs written before the build (a unity file, a response file): written only when its contents
/// differ, so an unchanged one keeps its time and compiles nothing.
struct GeneratedFile
{
    Text path = MakeText("");
    Text text = MakeText("");
};

/// A target the plan builds, with its flavor and its file.
struct PlannedOutput
{
    Text name = MakeText("");  ///< With its flavor suffix.
    TargetKind kind = TargetKind::Library;
    Flavor flavor = Flavor::Plain;
    Text file = MakeText("");  ///< Absolute.
};

/// One entry of compile_commands.json.
struct CompdbEntry
{
    Text file = MakeText("");    ///< The source, absolute.
    Text output = MakeText("");  ///< The object its command writes.
    List<Text> arguments;        ///< The command, as if the source were compiled alone with its unity file's flags.
};

/// A build's commands.
struct BuildPlan
{
    BuildGraph graph;               ///< Finalized.
    List<GeneratedFile> generated;  ///< To write (when changed) before running the graph.
    List<PlannedOutput> outputs;    ///< What the targets produce, in plan order.
};

/// Plans a build.
///
/// - Returns: false with `error` when a target named is unknown or not built in a flavor asked, a target links one the
///   scan does not know (its build file comes later), or (macOS) two sources of one library share a file name.
bool PlanBuild(const TargetSet& set, const ConfiguredTree& tree, const ProbeResults& probes, const PlanRequest& request,
               BuildPlan* out, Text* error);

/// The compile_commands.json entries of every target of the scan in the plain flavor (also those that cannot link
/// yet: an editor needs their flags), one per source.
void CompdbEntries(const TargetSet& set, const ConfiguredTree& tree, const ProbeResults& probes,
                   const PlanRequest& request, List<CompdbEntry>* out);

/// Every file a build of the tree can produce, in every flavor it builds, whoever asks (`object`, library, program
/// paths): the build state keeps the records of these and drops the rest.
void KnownOutputs(const TargetSet& set, const ConfiguredTree& tree, const PlanRequest& request, List<Text>* out);

/// The files `vsebuild clean` removes for a plan: what its commands write, their depfiles, temporary names and links,
/// the generated files, and the debug files and import library the Windows and macOS tools leave beside them.
void CleanCandidates(const BuildPlan& plan, List<Text>* out);

/// The list of every program and test program of the tree in every flavor it builds, one `<flavor>|<name>|<file>` line
/// each (the test runner finds a flavor's programs in it), sorted.
void FlavorTargets(const TargetSet& set, const ConfiguredTree& tree, const PlanRequest& request, Text* out);

/// The tests of the `compile_fail` targets: one for each source and case, named `<directory>_<source>_case_<n>`, that
/// runs the compiler on the source with `CASE=<n>` and only the syntax check. Case 0 is the control and must compile;
/// the others must be refused, with an error in the output. Appended to `set->tests`; labelled `compile_fail`.
void CompileFailTests(const ConfiguredTree& tree, const PlanRequest& request, TargetSet* set);

/// Expands the test arguments that ask for a program's own settings: `${compile_flags:<target>}` becomes `--flag X` for
/// each option, define and include directory of the compile of the target's first source, and `${link_args:<target>}`
/// `--link X` for each library and system item of the program's link line (a test that compiles code against the
/// libraries of a program, as `docgen samples` does). The argument is one whole argument of a `[test.*]` section.
///
/// - Returns: false with `error` when the target is not a program of the tree or its build cannot be planned.
bool ExpandPlanArguments(const ConfiguredTree& tree, const ProbeResults& probes, const PlanRequest& request,
                         TargetSet* set, Text* error);

/// The text of compile_commands.json for the entries (the build directory as each entry's directory).
void WriteCompdb(const List<CompdbEntry>& entries, vse::StringView build_dir, Text* out);

/// A hash of every command of a plan, in order (the self-hosting check compares two tools' plans with it): 16 hex
/// digits.
Text PlanDigest(const BuildPlan& plan);

/// The unity batches of a target's sources in one language: sorted by path, 16 to a batch.
void UnityBatches(const List<Text>& sorted_sources, List<List<Text>>* out);

/// The size of a unity batch, .
inline constexpr vse::usize kUnityBatchSize = 16;

}  // namespace vsebuild
