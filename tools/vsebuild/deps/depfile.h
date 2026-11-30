#pragma once
// The headers a compile used, as the compilers report them: a Make-syntax depfile (`-MD -MF <file>` on Clang and GCC)
// and MSVC's `/showIncludes` lines (cl and clang-cl).
#include "common.h"

namespace vsebuild
{

/// Parses a Make-syntax depfile: `<targets>: <dependencies>` rules, a backslash before a line end continuing the line,
/// `\ ` and `\#` an escaped blank and `#`, `$$` a `$`, any other backslash literal (Windows paths, `C:\x\y.h`). The
/// dependencies of every rule are collected in order, each once; a name that is the target of a rule with
/// dependencies is never a dependency, and the empty phony rules `-MP` adds (`a.h:`) add nothing. The lists are
/// appended to only when the whole file parses.
///
/// - Param text: the file's contents.
/// - Param targets: receives the targets of the rules that have dependencies.
/// - Param dependencies: receives the dependencies.
/// - Param error: receives what is wrong.
/// - Returns: false when a non-empty line has no `:` separating targets from dependencies.
/// - Fails: returns false.
bool ParseDepfile(vse::StringView text, List<Text>* targets, List<Text>* dependencies, Text* error);

/// Finds the localized prefix of `/showIncludes` lines from the output of a probe compile that includes one known
/// header: the text before the header's path on the line that names it, without its trailing blanks (`Note: including
/// file:` in English, `Hinweis: Einlesen der Datei:` in German).
///
/// - Param output: what the probe compile printed.
/// - Param header: the known header's path as the compiler prints it.
/// - Param prefix: receives the prefix.
/// - Returns: false when no line names the header.
/// - Fails: returns false.
bool DetectShowIncludesPrefix(vse::StringView output, vse::StringView header, Text* prefix);

/// Splits a compile's output into the headers `/showIncludes` reported (the lines starting with `prefix`, the path
/// after the prefix and the blanks that show the nesting) and everything else (the diagnostics, to print), each header
/// once.
///
/// - Param output: what the compile printed.
/// - Param prefix: the prefix from [[DetectShowIncludesPrefix]].
/// - Param headers: receives the headers, in the order first reported.
/// - Param rest: receives the other lines, each with its line end.
void ParseShowIncludes(vse::StringView output, vse::StringView prefix, List<Text>* headers, Text* rest);

}  // namespace vsebuild
