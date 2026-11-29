// vsebuild: the engine's build tool. It scans the source tree, decides what to build, runs the build and the tests.
//
//   vsebuild <command> [options]      `vsebuild help` lists the commands
//
// Exit status: 0 done; 64 the command line cannot be read (an unknown command or option, a missing value); 69 the
// command is not written yet. A command's own failures have their own codes, listed with the command.
//
// Built two ways: by bootstrap.sh / bootstrap.ps1 from bootstrap.cpp in one compiler command (no other build tool), and
// by itself, like any program of the tree.
#include "cli.h"

#include "log/output.h"
#include "mem/heap_allocator.h"
#include "os/command_line.h"

int main(int argc, char** argv)
{
    using vse::HeapAllocator;
    // No option is declared yet: every command so far takes none, so any `--flag` is an error.
    const vse::os::CommandLine<HeapAllocator> line(HeapAllocator::Default(), argc, argv,
                                                   vse::Span<const vse::os::CommandLineOption>());
    if (!line.Ok())
    {
        vse::out::PrintError("vsebuild: %.*s\n(vsebuild help lists the commands)\n",
                             static_cast<int>(line.Error().Length()), line.Error().Data());
        return vsebuild::kExitUsage;
    }
    if (line.ArgCount() == 0)
    {
        vsebuild::Text text(HeapAllocator::Default());
        vsebuild::AppendHelpText(&text);
        vse::out::PrintErrorText(text.CStr());
        return vsebuild::kExitUsage;
    }
    const vse::StringView name = line.Arg(0);
    const vsebuild::Command command = vsebuild::ParseCommand(name);
    if (command == vsebuild::Command::Unknown)
    {
        vse::out::PrintError("vsebuild: unknown command '%.*s' (vsebuild help lists the commands)\n",
                             static_cast<int>(name.Length()), name.Data());
        return vsebuild::kExitUsage;
    }
    if (line.ArgCount() > 1)
    {
        vse::out::PrintError("vsebuild %s: unexpected argument '%.*s'\n", vsebuild::CommandName(command),
                             static_cast<int>(line.Arg(1).Length()), line.Arg(1).Data());
        return vsebuild::kExitUsage;
    }
    if (!vsebuild::IsAvailable(command))
    {
        vse::out::PrintError("vsebuild %s: not yet available in this version (%s)\n", vsebuild::CommandName(command),
                             vsebuild::kToolVersion);
        return vsebuild::kExitUnavailable;
    }
    vsebuild::Text text(HeapAllocator::Default());
    if (command == vsebuild::Command::Version)
    {
        vsebuild::AppendVersionText(&text);
    }
    else
    {
        vsebuild::AppendHelpText(&text);
    }
    vse::out::PrintText(text.CStr());
    return vsebuild::kExitOk;
}
