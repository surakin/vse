// vsebuild: the engine's build tool. It scans the source tree, decides what to build, runs the build and the tests.
//
//   vsebuild <command> [options]      `vsebuild help` lists the commands
//   vsebuild configure <configuration> [options] [--root DIR] [--build-dir DIR]
//                                     find the compilers and keep the choices of build/vse-<configuration>/
//   vsebuild explain <query> [--root DIR] [--platform linux|windows|macos]
//                                     what the scan decided about a target, a source or a directory, and why
//
// Exit status: 0 done; 64 the command line cannot be read (an unknown command or option, a missing value); 69 the
// command is not written yet; 1 `explain` found nothing for the query; 2 the tree or the module map cannot be read, or
// `configure` cannot find what the configuration needs.
//
// Built two ways: by bootstrap.sh / bootstrap.ps1 from bootstrap.cpp in one compiler command (no other build tool), and
// by itself, like any program of the tree.
#include "cli.h"
#include "configurations.h"
#include "probe/cache.h"
#include "probe/probes.h"
#include "graph/module_map.h"
#include "scan/scan.h"

#include "log/output.h"
#include "mem/heap_allocator.h"
#include "io/file.h"
#include "io/file_system.h"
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

using Line = vse::os::CommandLine<HeapAllocator>;

void ListConfigurations(vsebuild::Text* text)
{
    text->Append("configurations:\n");
    for (const vsebuild::Configuration& c : vsebuild::Configurations())
    {
        text->Append("  ");
        text->Append(c.name);
        for (vse::usize pad = StringView(c.name).Length(); pad < 20; ++pad)
        {
            text->Append(' ');
        }
        text->Append(c.summary);
        text->Append('\n');
    }
}

int Configure(const Line& line)
{
    if (line.ArgCount() != 2)
    {
        vsebuild::Text text = vsebuild::MakeText("usage: vsebuild configure <configuration> [options]\n");
        ListConfigurations(&text);
        vse::out::PrintErrorText(text.CStr());
        return vsebuild::kExitUsage;
    }
    const StringView name = line.Arg(1);
    const vsebuild::Configuration* configuration = vsebuild::FindConfiguration(name);
    if (configuration == nullptr)
    {
        vsebuild::Text text = vsebuild::MakeText("vsebuild configure: unknown configuration '");
        text.Append(name);
        text.Append("'\n");
        ListConfigurations(&text);
        vse::out::PrintErrorText(text.CStr());
        return vsebuild::kExitUsage;
    }
    StringView root = ".";
    line.TryGetOption("root", root);
    vsebuild::Text build_dir = vsebuild::MakeText("");
    StringView given_dir;
    if (line.TryGetOption("build-dir", given_dir))
    {
        build_dir = vsebuild::NormalizePath(given_dir);
    }
    else
    {
        vsebuild::Text leaf = vsebuild::MakeText("build/vse-");
        leaf.Append(configuration->name);
        build_dir = vsebuild::JoinPath(vsebuild::NormalizePath(root), leaf);
    }
    vsebuild::SystemHost host;
    const vsebuild::Text scratch_dir = vsebuild::JoinPath(build_dir, ".vsebuild/probes");
    host.SetScratchDirectory(scratch_dir);
    const vsebuild::Text choices_path = vsebuild::JoinPath(build_dir, "vsebuild.conf");
    vsebuild::Choices choices;
    vsebuild::Text error = vsebuild::MakeText("");
    vsebuild::Text kept = vsebuild::MakeText("");
    if (host.ReadTextFile(choices_path, &kept))
    {
        // The tree's own choices stay; the options of this command line change only what they name.
        if (!vsebuild::ReadChoices(kept, &choices, &error))
        {
            vse::out::PrintError("vsebuild configure: %s: %s\n", choices_path.CStr(), error.CStr());
            return 2;
        }
        if (choices.configuration != name)
        {
            vse::out::PrintError("vsebuild configure: %s is a %s tree, not %.*s (give another --build-dir)\n",
                                 build_dir.CStr(), choices.configuration.CStr(), static_cast<int>(name.Length()),
                                 name.Data());
            return 2;
        }
    }
    else
    {
        vsebuild::DefaultChoices(*configuration, &choices);
    }
    for (vse::usize i = 0; i < line.FlagCount(); ++i)
    {
        const StringView value = line.FlagHasValue(i) ? line.FlagValue(i) : StringView();
        if (!vsebuild::ApplyOption(line.FlagName(i), value, &choices, &error))
        {
            vse::out::PrintError("vsebuild configure: %s\n", error.CStr());
            return vsebuild::kExitUsage;
        }
    }
    vsebuild::ConfiguredTree tree;
    vsebuild::ProbeResults probes;
    const vsebuild::Text cache_path = vsebuild::JoinPath(build_dir, ".vsebuild/configure-cache");
    vsebuild::Text cache_text = vsebuild::MakeText("");
    vsebuild::Text stale = vsebuild::MakeText("");
    bool cached = false;
    if (!line.HasFlag("fresh") && host.ReadTextFile(cache_path, &cache_text))
    {
        cached = vsebuild::ReadConfigureCache(cache_text, choices, &host, &tree, &probes, &stale);
    }
    cache_text.Clear();
    if (!cached)
    {
        // Every question asked of the machine is recorded, so the next configure can tell whether anything changed.
        vsebuild::RecordingHost recording(&host);
        // The tool itself is a question too: a rebuilt vsebuild (the same version, other probes) asks everything again.
        vse::io::Path self;
        vsebuild::Text self_stamp = vsebuild::MakeText("");
        if (vse::io::ExecutablePath(&self).Ok())
        {
            recording.FileStamp(self.View(), &self_stamp);
        }
        const vsebuild::Text probe_dir = vsebuild::JoinPath(build_dir, ".vsebuild/probes");
        if (!vsebuild::ResolveTree(choices, &recording, probe_dir, &tree, &error) ||
            !vsebuild::RunProbes(tree, &recording, build_dir, &probes, &error))
        {
            vse::out::PrintError("vsebuild configure %s: %s\n", configuration->name, error.CStr());
            return 2;
        }
        vsebuild::WriteConfigureCache(choices, recording, tree, probes, &cache_text);
    }
    vsebuild::Text choices_text = vsebuild::MakeText("");
    vsebuild::WriteChoices(choices, &choices_text);
    vsebuild::Text description = vsebuild::MakeText("");
    vsebuild::DescribeTree(tree, &description);
    vsebuild::DescribeProbes(probes, &description);
    const vsebuild::Text configured_path = vsebuild::JoinPath(build_dir, ".vsebuild/configured.txt");
    for (const vsebuild::Text* path : {&choices_path, &configured_path, &cache_path})
    {
        if (path == &cache_path && cached)
        {
            continue;
        }
        const StringView text = path == &choices_path      ? choices_text.View()
                                : path == &configured_path ? description.View()
                                                           : cache_text.View();
        if (!host.WriteTextFile(*path, text))
        {
            vse::out::PrintError("vsebuild configure: cannot write %s\n", path->CStr());
            return 2;
        }
    }
    if (cached)
    {
        description.Append("probes:        from the cache (nothing they asked changed; --fresh asks again)\n");
    }
    else if (line.HasFlag("fresh"))
    {
        description.Append("probes:        asked again (--fresh)\n");
    }
    else if (stale.Length() > 0)
    {
        description.Append("probes:        asked again: ");
        description.Append(stale);
        description.Append('\n');
    }
    description.Append("build tree:    ");
    description.Append(build_dir);
    description.Append('\n');
    vse::out::PrintText(description.CStr());
    return vsebuild::kExitOk;
}

// Whether a command takes an option of the shared table.
bool CommandTakes(vsebuild::Command command, StringView option)
{
    if (command == vsebuild::Command::Explain)
    {
        return option == StringView("root") || option == StringView("platform");
    }
    if (command == vsebuild::Command::Configure)
    {
        for (const vsebuild::ConfigureOption& o : vsebuild::ConfigureOptions())
        {
            if (option == StringView(o.name))
            {
                return true;
            }
        }
    }
    return false;
}

}  // namespace

int main(int argc, char** argv)
{
    // One table for every command (the command is the first argument, read after parsing); each command then refuses
    // the options that are not its own.
    vse::Vector<vse::os::CommandLineOption, HeapAllocator> options;
    options.Push({"platform", true});
    for (const vsebuild::ConfigureOption& o : vsebuild::ConfigureOptions())
    {
        options.Push({o.name, o.takes_value});
    }
    const Line line(HeapAllocator::Default(), argc, argv,
                    vse::Span<const vse::os::CommandLineOption>(options.Data(), options.Size()));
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
    for (vse::usize i = 0; i < line.FlagCount(); ++i)
    {
        if (!CommandTakes(command, line.FlagName(i)))
        {
            vse::out::PrintError("vsebuild %s: takes no option --%.*s\n", vsebuild::CommandName(command),
                                 static_cast<int>(line.FlagName(i).Length()), line.FlagName(i).Data());
            return vsebuild::kExitUsage;
        }
    }
    if (command == vsebuild::Command::Configure)
    {
        return Configure(line);
    }
    const vse::usize wanted = command == vsebuild::Command::Explain ? 2 : 1;
    if (line.ArgCount() != wanted)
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
