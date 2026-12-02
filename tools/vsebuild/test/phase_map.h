#pragma once
// `tests/phases.txt`, the one place a test's phase is decided: the rules of cmake/EnginePhaseMap.cmake. A line is
// `<pattern>  <phase>`; `#` starts a comment. A pattern is a source path relative to the root (`*` matches within one
// path segment, a trailing `/` means every file below the directory), or `test:<glob>` (`testopt:<glob>`) for the name
// of a test that is not a Catch2 case (`*` matches any characters). `flavors <phase> <list>` lines state which flavors
// have tests of a phase; the runner does not need them.
#include "common.h"

namespace vsebuild
{

/// What the phase map says about a test or a source file.
enum class PhaseLookup : vse::u8
{
    Found,     ///< Exactly one phase.
    Missing,   ///< No pattern matches.
    Conflict,  ///< Patterns with different phases match.
};

/// The parsed phase map.
class PhaseMap
{
public:
    /// Parses the text of the file.
    ///
    /// - Returns: false with `error` (`<line>: ...`) when a line cannot be read.
    bool Parse(vse::StringView text, Text* error);

    /// Looks up the phase of a source file (a path relative to the root).
    PhaseLookup LookupFile(vse::StringView path, vse::u32* phase) const;

    /// Looks up the phase of a test that is not a Catch2 case, by its name.
    PhaseLookup LookupTest(vse::StringView name, vse::u32* phase) const;

private:
    struct Entry
    {
        bool test = false;
        Text pattern = MakeText("");
        vse::u32 phase = 0;
    };

    PhaseLookup Lookup(bool test, vse::StringView subject, vse::u32* phase) const;

    List<Entry> entries_;
};

/// Whether `text` matches `pattern`, where `*` matches any characters, or any but `/` when `stop_at_slash`.
bool GlobMatches(vse::StringView pattern, vse::StringView text, bool stop_at_slash);

}  // namespace vsebuild
