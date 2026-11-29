#pragma once
// vsebuild's command layer: which command a command line names, whether it is written yet, and the text of the commands
// that need nothing else (`version`, `help`). main.cpp turns these into output and an exit status; the tests call them
// directly.
#include "mem/heap_allocator.h"
#include "string/string.h"
#include "string_view.h"
#include "types.h"

namespace vsebuild
{

/// The tool's strings: heap-allocated.
using Text = vse::String<vse::HeapAllocator>;

/// The tool's version: `<major>.<minor>.<patch>`. A change that makes the state of an older build tree unusable raises
/// it.
inline constexpr const char* kToolVersion = "0.1.0";

/// Exit status of a command that ran and succeeded.
inline constexpr int kExitOk = 0;
/// Exit status of a command line the tool cannot read: an unknown command or option, a missing value (sysexits'
/// EX_USAGE).
inline constexpr int kExitUsage = 64;
/// Exit status of a command that exists but is not written yet (sysexits' EX_UNAVAILABLE).
inline constexpr int kExitUnavailable = 69;

/// The commands of the tool, in the order `help` lists them.
enum class Command : vse::u8
{
    Configure,
    Build,
    Test,
    Clean,
    Install,
    Compdb,
    Explain,
    CompareCmake,
    Version,
    Help,
    Unknown,
};

/// Returns the command a command name names, or `Command::Unknown`.
Command ParseCommand(vse::StringView name);

/// Returns the name of a command as it is typed (`compare-cmake`); `"unknown"` for `Command::Unknown`.
const char* CommandName(Command command);

/// Returns a one-line description of a command for `help`.
const char* CommandSummary(Command command);

/// Returns whether the command is written in this version of the tool.
bool IsAvailable(Command command);

/// Appends what `vsebuild version` prints: the tool version and the compiler it was built with, one line each.
void AppendVersionText(Text* out);

/// Appends what `vsebuild help` prints: the usage line and every command with its summary and whether it is available.
void AppendHelpText(Text* out);

}  // namespace vsebuild
