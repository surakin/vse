#pragma once
// `vsebuild compare-cmake`: the commands of a CMake build tree (read from `ninja -t commands`) and of a vsebuild plan,
// put into one form and compared.
//
// The form (docs/superpowers/specs/2026-11-29-build-tool-design.md, "The comparison's normalization"):
//
// - Paths under either build tree become `${build}/...`, paths under the root `${source}/...`; `.` and `..` are folded;
//   the compiler is its program name without directory, version suffix or `.exe` (`clang++`).
// - Response files (`@file`) are read in place; a unity file is the sources it includes, each compiled with its flags.
// - A compile is its source, its flavor (from `-fsanitize=`), its defines and warnings (sets), its include directories
//   (in order) and its other options (in order). Dropped: the object and dependency file names (`-o`, `-MT`, `-MF`,
//   `-MQ`, `/Fo`, `/Fd`), `-c`, `-MD`, `-MMD`, `/showIncludes`, CMake's own definitions (`CMAKE_INTDIR`).
// - A link is its output's file name and flavor, the sources whose objects reach it (directly or through a library of
// the build),
//   its system libraries (in order, each once) and its other options. Dropped: `-o`, the group options, the linker's
//   dependency file. Paths inside define values and options are named the same way.
//
// What is left is a difference, of one of these kinds (the subject each names):
//
// - `only-cmake`, `only-vsebuild`: a source (or a link's output) one side builds and the other does not.
// - `flag-cmake`, `flag-vsebuild`: `<source> <flag>`, a define, warning, include directory or option of one side only.
// - `order`: `<source> include_dirs`, `<source> options`, `<link> system_libs` or `<link> link_options`: the same items
//   in another order.
// - `object-cmake`, `object-vsebuild`: `<link> <source>`, an object only one side's link takes.
// - `link-cmake`, `link-vsebuild`: `<link> <item>`, a system library or link option of one side only.
//
// `tools/vsebuild/cmake_differences.txt` lists the intended ones, one `<kind>|<pattern>|<reason>` line each (`#`
// comments); a pattern is matched against the subject with `*` and `?` ([[io::MatchesWildcard]]). An entry that matches
// nothing is stale when the part before its first blank matches a source or link the comparison looked at.
#include "common.h"
#include "rules/plan.h"
#include "toolchain/host.h"

namespace vsebuild
{

/// How a command line quotes its words: a POSIX shell's rules (Linux, macOS) or the Windows command line's
/// (`CommandLineToArgvW`: `\` is literal except before `"`), as Ninja's and the tool's MSVC and clang-cl commands are.
enum class QuoteStyle
{
    Posix,
    Windows,
};

/// One compile as a build system runs it.
struct RawCompile
{
    List<Text> arguments;        ///< The program and its arguments, response files expanded.
    Text input = MakeText("");   ///< The file compiled (a source or a unity file), as the command names it.
    Text object = MakeText("");  ///< The object it writes, absolute.
    List<Text> sources;          ///< The sources it compiles (a unity file's includes), absolute.
};

/// One archive: a static library and its objects.
struct RawArchive
{
    Text output = MakeText("");  ///< Absolute.
    List<Text> objects;          ///< Absolute.
};

/// One link of a program, test program, module or shared library.
struct RawLink
{
    List<Text> arguments;        ///< The program and its arguments, response files expanded.
    Text output = MakeText("");  ///< Absolute.
};

/// A side's commands.
struct RawCommands
{
    List<RawCompile> compiles;
    List<RawArchive> archives;
    List<RawLink> links;
    Text directory = MakeText("");  ///< Where the commands run: relative paths in them are relative to it.
};

/// Reads the output of `ninja -t commands` in a CMake build tree: compiles, archives and links. CMake's own steps
/// (`cmake -E ...`), `:` and `cd` are skipped; a line run through `cmd /C "..."` is the commands inside the quotes, and
/// `cmake -E vs_link_exe|vs_link_dll ... -- <link>` is the link after `--`. A command that only preprocesses (`-E`,
/// `-S`,
/// `/E`, `/P`) or compiles no source the comparison knows is skipped. Unity files and response files are read through
/// `host`.
///
/// - Returns: false with `error` when a unity or response file cannot be read.
bool ReadNinjaCommands(vse::StringView text, vse::StringView cmake_build, QuoteStyle style, const DiscoveryHost& host,
                       RawCommands* out, Text* error);

/// A plan's commands: its compiles, archives and links (response files read from the plan's generated files, split
/// with `style`, the toolchain's).
///
/// - Returns: false with `error` when a command names a response file the plan does not write.
bool PlanCommands(const BuildPlan& plan, vse::StringView build_dir, QuoteStyle style, RawCommands* out, Text* error);

/// Splits a command line into commands at unquoted `&&`, each a list of words: with `Posix`, `'...'`, `"..."` with `\`
/// escapes and `\` outside quotes; with `Windows`, `"..."` (`""` inside quotes is one `"`) and `\` literal except in a
/// run before `"` (2n of them are n, 2n+1 are n and a literal `"`).
void SplitShellLine(vse::StringView line, List<List<Text>>* out, QuoteStyle style = QuoteStyle::Posix);

/// The make program a CMake tree runs (`CMAKE_MAKE_PROGRAM` in its `CMakeCache.txt`); `ninja` when the cache names
/// none.
Text MakeProgramFromCache(vse::StringView cache);

/// The directories of the comparison, absolute and `/`-separated.
struct ComparePaths
{
    Text root = MakeText("");
    Text cmake_build = MakeText("");
    Text our_build = MakeText("");
};

/// A compile in the compared form.
struct NormalCompile
{
    Text source = MakeText("");    ///< `engine/x.cpp` (relative to the root) or `${build}/...`.
    Text flavor = MakeText("");    ///< `plain`, `asan` or `tsan`.
    Text compiler = MakeText("");  ///< `clang++`, `g++`, `cl`, ...
    List<Text> defines;            ///< `-DNAME[=VALUE]`, sorted.
    List<Text> warnings;           ///< Sorted.
    List<Text> include_dirs;       ///< `-I<dir>`, `-isystem <dir>`, ..., in order.
    List<Text> options;            ///< The rest, in order.
};

/// A link in the compared form.
struct NormalLink
{
    Text name = MakeText("");      ///< The output's file name.
    Text flavor = MakeText("");    ///< `plain`, `asan` or `tsan` (from `-fsanitize=`).
    Text compiler = MakeText("");  ///< As for a compile.
    List<Text> sources;            ///< Sorted, each once.
    List<Text> system;             ///< System libraries (`-lm`, a library outside the build trees), in order.
    List<Text> options;            ///< The rest, in order.
};

/// A side in the compared form.
struct NormalCommands
{
    List<NormalCompile> compiles;
    List<NormalLink> links;
};

/// Puts a side's commands into the compared form.
void NormalizeCommands(const RawCommands& raw, const ComparePaths& paths, NormalCommands* out);

/// A difference between the sides.
struct Difference
{
    Text kind = MakeText("");     ///< As listed above (`flag-cmake`, ...).
    Text subject = MakeText("");  ///< What the pattern of an entry is matched against.
    Text detail = MakeText("");   ///< The flavors it was seen in (empty for a link).
};

/// Compares the sides: every difference once (its flavors joined in `detail`), sorted by kind and subject.
void CompareCommands(const NormalCommands& ours, const NormalCommands& cmake, List<Difference>* out);

/// An entry of the differences file. `kind[flavor]` (`only-vsebuild[asan]`) names the flavor the difference comes from:
/// in a comparison of trees that compile nothing in that flavor, the entry is not judged stale.
struct Allowance
{
    Text kind = MakeText("");
    Text flavor = MakeText("");  ///< The flavor of `kind[flavor]`, or empty.
    Text pattern = MakeText("");
    Text reason = MakeText("");
    vse::u32 line = 0;
    bool used = false;
};

/// Parses the differences file.
///
/// - Returns: false with `error` (`<line>: <what>`) for a line that is not `<kind>|<pattern>|<reason>` with a known
///   kind and a reason.
bool ParseDifferences(vse::StringView text, List<Allowance>* out, Text* error);

/// The outcome of a comparison.
struct CompareReport
{
    List<Difference> unlisted;  ///< Differences no entry matches.
    vse::usize listed = 0;      ///< Differences an entry matches.
    List<Allowance> stale;      ///< Entries that matched nothing within what was compared.
    vse::usize compiles = 0;    ///< Compiles compared (the larger side's count).
    vse::usize links = 0;       ///< Links compared (the larger side's count).
    bool Clean() const { return unlisted.Size() == 0 && stale.Size() == 0; }
};

/// Matches the differences against the entries (marking every entry that matches as used, so a narrow entry under a
/// broad one is not stale) and, when `judge_stale`, finds the stale entries (a comparison of part of the targets
/// judges none: an entry about what was left out could look stale).
void ApplyDifferences(const List<Difference>& differences, const NormalCommands& ours, const NormalCommands& cmake,
                      bool judge_stale, List<Allowance>* allowances, CompareReport* out);

/// The report as the command prints it: each unlisted difference (`<kind>|<subject>  (<detail>)`), each stale entry,
/// and a summary line.
void AppendReport(const CompareReport& report, Text* out);

}  // namespace vsebuild
