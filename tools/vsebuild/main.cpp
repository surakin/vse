// vsebuild: the engine's build tool. It scans the source tree, decides what to build, runs the build and the tests.
//
//   vsebuild <command> [options]      `vsebuild help` lists the commands
//   vsebuild explain <query> [--root DIR] [--platform linux|windows|macos]
//                                     what the scan decided about a target, a source or a directory, and why
//
// Exit status: 0 done; 64 the command line cannot be read (an unknown command or option, a missing value); 69 the
// command is not written yet; 1 `explain` found nothing for the query; 2 the tree or the module map cannot be read.
//
// Built two ways: by bootstrap.sh / bootstrap.ps1 from bootstrap.cpp in one compiler command (no other build tool), and
// by itself, like any program of the tree.
#include "cli.h"
#include "graph/module_map.h"
#include "scan/scan.h"

#include "log/output.h"
#include "mem/heap_allocator.h"
#include "io/file.h"
#include "io/path.h"
#include "os/command_line.h"

namespace
{

using vse::HeapAllocator;
using vse::StringView;

int Explain(StringView query, StringView root_text, StringView platform_text)
{
    vsebuild::Platform platform = vsebuild::Platform::Linux;
#if ENGINE_PLATFORM_WINDOWS
    platform = vsebuild::Platform::Windows;
#elif ENGINE_PLATFORM_MACOS
    platform = vsebuild::Platform::Macos;
#endif
    if (platform_text.Length() > 0 && !vsebuild::ParsePlatform(platform_text, &platform))
    {
        vse::out::PrintError("vsebuild explain: --platform is linux, windows or macos\n");
        return vsebuild::kExitUsage;
    }
    vse::io::Path root;
    if (!vse::io::Path::Parse(root_text.Length() > 0 ? root_text : StringView("."), vse::io::NativePathStyle(), &root))
    {
        vse::out::PrintError("vsebuild explain: --root is not a path\n");
        return vsebuild::kExitUsage;
    }
    vsebuild::List<vse::u8> bytes;
    if (!vse::io::ReadFile(root.Join("tools/module_deps_check/modules.txt"), &bytes).Ok())
    {
        vse::out::PrintError(
            "vsebuild explain: cannot read tools/module_deps_check/modules.txt under the root (run from "
            "the repository's root or give --root)\n");
        return 2;
    }
    vsebuild::ModuleMap map;
    map.Parse(StringView(reinterpret_cast<const char*>(bytes.Data()), bytes.Size()), "modules.txt");
    if (map.Errors().Size() > 0)
    {
        for (const vsebuild::Text& e : map.Errors())
        {
            vse::out::PrintError("vsebuild explain: %s\n", e.CStr());
        }
        return 2;  // a scan over a map with unreadable lines would put files in the wrong modules
    }
    vsebuild::TargetSet set;
    vsebuild::Text error(HeapAllocator::Default());
    if (!vsebuild::ScanTree(root, map, platform, &set, &error))
    {
        vse::out::PrintError("vsebuild explain: %s\n", error.CStr());
        return 2;
    }
    vsebuild::Text text(HeapAllocator::Default());
    const bool found = vsebuild::Explain(set, query, &text);
    vse::out::PrintText(text.CStr());
    // What the scan found wrong, whatever the query: a build that would use this scan fails on an error.
    for (const vsebuild::ScanProblem& problem : set.problems)
    {
        vse::out::PrintError("vsebuild explain: %s: %s\n", problem.error ? "error" : "warning", problem.message.CStr());
    }
    return found ? vsebuild::kExitOk : 1;
}

}  // namespace

int main(int argc, char** argv)
{
    static const vse::os::CommandLineOption options[] = {{"root", true}, {"platform", true}};
    const vse::os::CommandLine<HeapAllocator> line(HeapAllocator::Default(), argc, argv,
                                                   vse::Span<const vse::os::CommandLineOption>(options, 2));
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
    const StringView name = line.Arg(0);
    const vsebuild::Command command = vsebuild::ParseCommand(name);
    if (command == vsebuild::Command::Unknown)
    {
        vse::out::PrintError("vsebuild: unknown command '%.*s' (vsebuild help lists the commands)\n",
                             static_cast<int>(name.Length()), name.Data());
        return vsebuild::kExitUsage;
    }
    if (!vsebuild::IsAvailable(command))
    {
        vse::out::PrintError("vsebuild %s: not yet available in this version (%s)\n", vsebuild::CommandName(command),
                             vsebuild::kToolVersion);
        return vsebuild::kExitUnavailable;
    }
    const vse::usize wanted = command == vsebuild::Command::Explain ? 2 : 1;
    if (line.ArgCount() != wanted || (command != vsebuild::Command::Explain && line.FlagCount() > 0))
    {
        vse::out::PrintError(command == vsebuild::Command::Explain
                                 ? "vsebuild explain: give one target, source or directory to explain\n"
                                 : "vsebuild %s: takes no arguments\n",
                             vsebuild::CommandName(command));
        return vsebuild::kExitUsage;
    }
    if (command == vsebuild::Command::Explain)
    {
        StringView root;
        StringView platform;
        line.TryGetOption("root", root);
        line.TryGetOption("platform", platform);
        return Explain(line.Arg(1), root, platform);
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
