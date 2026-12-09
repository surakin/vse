#include "cli.h"

#include "build_defs.h"

namespace vsebuild
{
namespace
{

struct CommandInfo
{
    Command command;
    const char* name;
    const char* summary;
    bool available;
};

// The table `help` prints, in this order. A command becomes available on the day that writes it.
constexpr CommandInfo kCommands[] = {
    {Command::Configure, "configure", "choose a configuration and its options for a build tree", true},
    {Command::Build, "build", "build targets (all of them by default)", true},
    {Command::Test, "test", "build and run tests, selected by label (Catch2 cases so far)", true},
    {Command::Clean, "clean", "remove what a build tree built, keeping its configuration", true},
    {Command::Install, "install", "copy the engine library, its headers and package files to a prefix", true},
    {Command::Compdb, "compdb", "write compile_commands.json for editors and clang-tidy", true},
    {Command::Vscode, "vscode", "write the build, test and debug entries of .vscode/tasks.json and launch.json", true},
    {Command::Explain, "explain", "say what the scan decided about a file, a target or a directory, and why", true},
    {Command::CompareCmake, "compare-cmake", "compare this build's commands with a CMake build tree's", true},
    {Command::Version, "version", "print the tool's version and the compiler it was built with", true},
    {Command::Help, "help", "print this list", true},
};

const CommandInfo* Find(Command command)
{
    for (const CommandInfo& info : kCommands)
    {
        if (info.command == command)
        {
            return &info;
        }
    }
    return nullptr;
}

}  // namespace

Command ParseCommand(vse::StringView name)
{
    for (const CommandInfo& info : kCommands)
    {
        if (name == vse::StringView(info.name))
        {
            return info.command;
        }
    }
    return Command::Unknown;
}

const char* CommandName(Command command)
{
    const CommandInfo* info = Find(command);
    return info != nullptr ? info->name : "unknown";
}

const char* CommandSummary(Command command)
{
    const CommandInfo* info = Find(command);
    return info != nullptr ? info->summary : "";
}

bool IsAvailable(Command command)
{
    const CommandInfo* info = Find(command);
    return info != nullptr && info->available;
}

void AppendVersionText(Text* out)
{
    out->Append("vsebuild ");
    out->Append(kToolVersion);
    out->Append('\n');
    out->Append("compiler: ");
    out->Append(ENGINE_COMPILER_NAME);
    out->Append(" (");
    out->Append(ENGINE_COMPILER_VERSION_TEXT);
    out->Append(")\n");
}

void AppendHelpText(Text* out)
{
    out->Append("usage: vsebuild <command> [options]\n\ncommands:\n");
    for (const CommandInfo& info : kCommands)
    {
        out->Append("  ");
        out->Append(info.name);
        for (vse::usize pad = vse::StringView(info.name).Length(); pad < 15; ++pad)
        {
            out->Append(' ');
        }
        out->Append(info.summary);
        if (!info.available)
        {
            out->Append(" (not yet available)");
        }
        out->Append('\n');
    }
}

}  // namespace vsebuild
