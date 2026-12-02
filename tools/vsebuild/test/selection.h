#pragma once
// Which tests a run takes: the rules of scripts/test-phase.sh, ported. A run is the current phase, one phase, the
// phases of the modules a diff touched (`--affected`) or everything; the window tests, the crash tests and the long
// tests are left out unless asked for. The choice is made from plain values (the map of `tests/module_map.txt`, the
// paths that changed), so it is tested without git.
#include "common.h"

namespace vsebuild
{

/// What a run is made of.
enum class SelectMode : vse::u8
{
    Current,   ///< The phase in `CURRENT_PHASE`.
    Phase,     ///< One phase given by number.
    Affected,  ///< The current phase and the phases of what changed.
    All,       ///< Every test.
};

/// A yes, a no or the rule's own answer.
enum class Choice : vse::u8
{
    Auto,
    Yes,
    No,
};

/// `tests/module_map.txt`: a path (a file or a directory) and the phases whose tests exercise it.
class TestModuleMap
{
public:
    /// What the map says about a path.
    enum class Result : vse::u8
    {
        Phases,    ///< A list of phases.
        Nothing,   ///< `-`: no test depends on it.
        Unmapped,  ///< No line covers it.
    };

    /// Parses the file's text (`#` starts a comment).
    ///
    /// - Returns: false with `error` when a line has a path and no phases.
    bool Parse(vse::StringView text, Text* error);

    /// Looks a path up: the line with the longest path that is the path itself or a directory above it wins.
    Result Lookup(vse::StringView path, List<vse::u32>* phases) const;

private:
    struct Entry
    {
        Text path = MakeText("");
        List<vse::u32> phases;
        bool nothing = false;
    };

    List<Entry> entries_;
};

/// What a changed path does to the selection.
enum class Widening : vse::u8
{
    Never,
    Always,               ///< The run takes every test.
    UnlessOnlyAdditions,  ///< Every test, unless the change only added lines.
};

/// Returns the widening rule of a changed path (the CMake files of today and the build files and tool of `vsebuild`).
Widening WideningOf(vse::StringView path);

/// Reads `CURRENT_PHASE` (`#` comments): one whole number.
bool ParsePhaseNumber(vse::StringView text, vse::u32* phase, Text* error);

/// Reads `SIDE_PHASES`: one phase per line (`#` comments).
bool ParsePhaseList(vse::StringView text, List<vse::u32>* out, Text* error);

/// The phases `tests/phases.txt` gives a test or a source (sorted, without duplicates).
void KnownPhases(vse::StringView phases_text, List<vse::u32>* out);

/// What the choice of phases is made from.
struct SelectionInput
{
    SelectMode mode = SelectMode::Current;
    vse::u32 phase_arg = 0;      ///< `Phase`: the phase.
    vse::u32 current_phase = 0;  ///< `Current` and `Affected`.
    const TestModuleMap* modules = nullptr;
    const List<vse::u32>* known = nullptr;  ///< `Phase` must be one of these.
    List<Text> changed;                     ///< `Affected`: the paths that changed.
    /// Whether the change to a path only added lines (called for paths that widen unless so).
    bool (*only_additions)(void* user, vse::StringView path) = nullptr;
    void* user = nullptr;
};

/// What was chosen.
struct SelectionOutput
{
    List<vse::u32> phases;          ///< Sorted, without duplicates; empty with `full`.
    bool full = false;              ///< Every phase.
    List<Text> reasons;             ///< Why `full` (the paths that widened it, or `--all`).
    List<Text> unmapped;            ///< Changed paths no line of the map covers.
    bool platform_touched = false;  ///< Something under `engine/foundation` or `tests/foundation` changed.
};

/// Chooses the phases.
///
/// - Returns: false with `error` when `Phase` names an unknown phase.
bool SelectPhases(const SelectionInput& input, SelectionOutput* out, Text* error);

/// Which kinds of tests a run includes.
struct KindChoice
{
    bool display = true;
    bool crashes = true;
    bool soak = true;
};

/// Decides the window, crash and long tests: left out of every run but `--all` unless asked for; the window tests are
/// also in a scoped `--current`/`--affected` run that has phase 1 or touched the foundation.
KindChoice ChooseKinds(SelectMode mode, const SelectionOutput& selection, Choice display, Choice crashes, Choice soak);

/// The label filter the kinds ask for: `^(display|crash|soak)$` of those left out, empty when none.
Text ExcludedKindsPattern(const KindChoice& kinds);

/// The text in the parentheses of the last line and of the dry run: `phases: ...; flavors: ...; display: ...; ...`.
Text SummaryText(const SelectionOutput& selection, const List<vse::u32>& side_added, vse::StringView flavors,
                 const KindChoice& kinds);

}  // namespace vsebuild
