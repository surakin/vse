// vsebuild: the engine's build tool. It scans the source tree, decides what to build, runs the build and the tests.
//
//   vsebuild <command> [options]      `vsebuild help` lists the commands
//   vsebuild configure <configuration> [options] [--root DIR] [--build-dir DIR]
//                                     find the compilers and keep the choices of build/vse-<configuration>/
//   vsebuild explain <query> [--root DIR] [--platform linux|windows|macos]
//                                     what the scan decided about a target, a source or a directory, and why
//   vsebuild build [target...] [--config NAME | --build-dir DIR] [--root DIR] [--flavor plain|asan|tsan|all]...
//                  [--jobs N] [--keep-going N] [--verbose] [--dry-run] [--plan-digest]
//                                     build targets (every target of the flavors by default) in a configured tree
//   vsebuild compdb [--config NAME | --build-dir DIR] [--root DIR] [--link-root]
//                                     write the tree's compile_commands.json (configure writes it too)
//   vsebuild compare-cmake <cmake build dir> [target...] [--config NAME | --build-dir DIR] [--root DIR]
//                  [--flavor F]... [--cmake-target NAME]... [--differences FILE] [--partial]
//                                     compare the tree's commands with a CMake build tree's
//
// Exit status: 0 done; 64 the command line cannot be read (an unknown command or option, a missing value); 69 the
// command is not written yet; 1 `explain` found nothing for the query, a build failed, or
// `compare-cmake` found differences that are not listed; 2 the tree or the module map
// cannot be read, `configure` cannot find what the configuration needs, or a build cannot be planned; 130 a build was
// stopped (Ctrl-C).
//
// Built two ways: by bootstrap.sh / bootstrap.ps1 from bootstrap.cpp in one compiler command (no other build tool), and
// by itself, like any program of the tree.
#include "cli.h"
#include "compare/compare.h"
#include "configurations.h"
#include "probe/cache.h"
#include "probe/probes.h"
#include "graph/module_map.h"
#include "exec/executor.h"
#include "exec/files.h"
#include "rules/plan.h"
#include "scan/scan.h"
#include "test/catalog.h"
#include "test/phase_map.h"
#include "test/regex.h"
#include "test/runner.h"

#include "build_defs.h"
#include "log/output.h"
#include "mem/heap_allocator.h"
#include "io/file.h"
#include "io/file_system.h"
#include "io/path.h"
#include "os/command_line.h"
#include "os/terminal.h"
#include "sync/thread.h"

namespace
{

using vse::HeapAllocator;
using vse::StringView;

// Reads the module map under a root and scans the tree for a platform; prints why when it cannot.
int ScanFor(const char* who, const vse::io::Path& root, vsebuild::Platform platform, vsebuild::TargetSet* set)
{
    vsebuild::List<vse::u8> bytes;
    if (!vse::io::ReadFile(root.Join("tools/module_deps_check/modules.txt"), &bytes).Ok())
    {
        vse::out::PrintError(
            "vsebuild %s: cannot read tools/module_deps_check/modules.txt under the root (run from the repository's "
            "root or give --root)\n",
            who);
        return 2;
    }
    vsebuild::ModuleMap map;
    map.Parse(StringView(reinterpret_cast<const char*>(bytes.Data()), bytes.Size()), "modules.txt");
    if (map.Errors().Size() > 0)
    {
        for (const vsebuild::Text& e : map.Errors())
        {
            vse::out::PrintError("vsebuild %s: %s\n", who, e.CStr());
        }
        return 2;  // a scan over a map with unreadable lines would put files in the wrong modules
    }
    vsebuild::Text error(HeapAllocator::Default());
    if (!vsebuild::ScanTree(root, map, platform, set, &error))
    {
        vse::out::PrintError("vsebuild %s: %s\n", who, error.CStr());
        return 2;
    }
    return 0;
}

// An absolute, normalized path (`.` and `..` resolved lexically) from a command line's path; `.` when empty.
bool ParseAbsolute(StringView text, vse::io::Path* out)
{
    vse::io::Path given;
    vse::io::Path absolute;
    if (!vse::io::Path::Parse(text.Length() > 0 ? text : StringView("."), vse::io::NativePathStyle(), &given) ||
        !vse::io::Absolute(given, &absolute).Ok())
    {
        return false;
    }
    *out = absolute.Normalize();
    return true;
}

bool ParseRoot(StringView root_text, vse::io::Path* root)
{
    return ParseAbsolute(root_text, root);
}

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
    if (!ParseRoot(root_text, &root))
    {
        vse::out::PrintError("vsebuild explain: --root is not a path\n");
        return vsebuild::kExitUsage;
    }
    vsebuild::TargetSet set;
    if (const int status = ScanFor("explain", root, platform, &set); status != 0)
    {
        return status;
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

// The configured state of a tree for its choices: read from the configure cache while nothing it asked of the machine
// changed, else asked again (the choices, the description and the cache written). `description` receives what
// configure prints, ending in how the probes were answered.
bool ResolveConfigured(const vsebuild::Choices& choices, const vsebuild::Text& build_dir, bool fresh,
                       vsebuild::ConfiguredTree* tree, vsebuild::ProbeResults* probes, vsebuild::Text* description,
                       vsebuild::Text* error)
{
    vsebuild::SystemHost host;
    const vsebuild::Text scratch_dir = vsebuild::JoinPath(build_dir, ".vsebuild/probes");
    host.SetScratchDirectory(scratch_dir);
    const vsebuild::Text choices_path = vsebuild::JoinPath(build_dir, "vsebuild.conf");
    const vsebuild::Text cache_path = vsebuild::JoinPath(build_dir, ".vsebuild/configure-cache");
    vsebuild::Text cache_text = vsebuild::MakeText("");
    vsebuild::Text stale = vsebuild::MakeText("");
    bool cached = false;
    if (!fresh && host.ReadTextFile(cache_path, &cache_text))
    {
        cached = vsebuild::ReadConfigureCache(cache_text, choices, &host, tree, probes, &stale);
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
        if (!vsebuild::ResolveTree(choices, &recording, probe_dir, tree, error) ||
            !vsebuild::RunProbes(*tree, &recording, build_dir, probes, error))
        {
            return false;
        }
        vsebuild::WriteConfigureCache(choices, recording, *tree, *probes, &cache_text);
    }
    vsebuild::Text choices_text = vsebuild::MakeText("");
    vsebuild::WriteChoices(choices, &choices_text);
    vsebuild::DescribeTree(*tree, description);
    vsebuild::DescribeProbes(*probes, description);
    const vsebuild::Text configured_path = vsebuild::JoinPath(build_dir, ".vsebuild/configured.txt");
    for (const vsebuild::Text* path : {&choices_path, &configured_path, &cache_path})
    {
        if (path == &cache_path && cached)
        {
            continue;
        }
        const StringView text = path == &choices_path      ? choices_text.View()
                                : path == &configured_path ? description->View()
                                                           : cache_text.View();
        // Written only when changed: a build or a --plan-digest of a tree whose configuration stayed the same changes
        // nothing in it.
        vsebuild::Text existing = vsebuild::MakeText("");
        if (host.ReadTextFile(*path, &existing) && existing == text)
        {
            continue;
        }
        if (!host.WriteTextFile(*path, text))
        {
            *error = vsebuild::MakeText("cannot write ");
            error->Append(*path);
            return false;
        }
    }
    if (cached)
    {
        description->Append("probes:        from the cache (nothing they asked changed; --fresh asks again)\n");
    }
    else if (fresh)
    {
        description->Append("probes:        asked again (--fresh)\n");
    }
    else if (stale.Length() > 0)
    {
        description->Append("probes:        asked again: ");
        description->Append(stale);
        description->Append('\n');
    }
    return true;
}

// The options of `build` and `compdb` beyond the configure table's `root` and `build-dir`.
constexpr vse::Array<vse::os::CommandLineOption, 7> kBuildOptions = {{
    {"config", true},
    {"flavor", true, true},
    {"jobs", true},
    {"keep-going", true},
    {"verbose", false},
    {"dry-run", false},
    {"plan-digest", false},
}};

// The options of `compare-cmake` besides the tree's (`config`, `flavor` from the build table).
constexpr vse::Array<vse::os::CommandLineOption, 3> kCompareOptions = {{
    {"cmake-target", true, true},
    {"differences", true},
    {"partial", false},
}};

// The options of `test` besides those of `build`: the label filters (`-L` as ctest's, `--label-exclude` for its `-LE`).
constexpr vse::Array<vse::os::CommandLineOption, 5> kTestOptions = {{
    {"-L", true},
    {"label", true},
    {"label-exclude", true},
    {"list", false},
    {"no-build", false},
}};

// The configuration a tree is built in when the command line names none: the platform's first.
const char* HostConfigurationName()
{
#if ENGINE_PLATFORM_WINDOWS
    return "windows-msvc";
#elif ENGINE_PLATFORM_MACOS && ENGINE_ARCH_ARM64
    return "macos-clang-arm64";
#elif ENGINE_PLATFORM_MACOS
    return "macos-clang-x86_64";
#else
    return "linux";
#endif
}

// What `build` and `compdb` work on: a configured tree (its kept choices, configure asked again when what it found has
// changed) and the scan of the source tree for its platform.
struct OpenedTree
{
    vse::io::Path root;
    vsebuild::Text root_text = vsebuild::MakeText("");
    vsebuild::Text build_dir = vsebuild::MakeText("");
    vsebuild::Choices choices;
    vsebuild::ConfiguredTree tree;
    vsebuild::ProbeResults probes;
    vsebuild::TargetSet set;
};

int OpenTree(const char* who, const Line& line, OpenedTree* out)
{
    StringView root_text;
    line.TryGetOption("root", root_text);
    if (!ParseRoot(root_text, &out->root))
    {
        vse::out::PrintError("vsebuild %s: --root is not a path\n", who);
        return vsebuild::kExitUsage;
    }
    out->root_text = vsebuild::NormalizePath(out->root.View());
    StringView given_dir;
    StringView config;
    const bool config_given = line.TryGetOption("config", config);
    if (line.TryGetOption("build-dir", given_dir))
    {
        vse::io::Path absolute;
        if (!ParseAbsolute(given_dir, &absolute))
        {
            vse::out::PrintError("vsebuild %s: --build-dir is not a path\n", who);
            return vsebuild::kExitUsage;
        }
        out->build_dir = vsebuild::NormalizePath(absolute.View());
    }
    else
    {
        if (!config_given)
        {
            config = HostConfigurationName();
        }
        vsebuild::Text leaf = vsebuild::MakeText("build/vse-");
        leaf.Append(config);
        out->build_dir = vsebuild::JoinPath(out->root_text, leaf);
    }
    vsebuild::SystemHost host;
    vsebuild::Text kept = vsebuild::MakeText("");
    vsebuild::Text error = vsebuild::MakeText("");
    const vsebuild::Text conf_path = vsebuild::JoinPath(out->build_dir, "vsebuild.conf");
    if (!host.ReadTextFile(conf_path, &kept))
    {
        vse::out::PrintError("vsebuild %s: %s is not configured (vsebuild configure %s makes it)\n", who,
                             out->build_dir.CStr(), config.Length() > 0 ? vsebuild::MakeText(config).CStr() : "<name>");
        return 2;
    }
    if (!vsebuild::ReadChoices(kept, &out->choices, &error))
    {
        vse::out::PrintError("vsebuild %s: %s/vsebuild.conf: %s\n", who, out->build_dir.CStr(), error.CStr());
        return 2;
    }
    if (config_given && !(out->choices.configuration == config))
    {
        vse::out::PrintError("vsebuild %s: %s is a %s tree, not %.*s\n", who, out->build_dir.CStr(),
                             out->choices.configuration.CStr(), static_cast<int>(config.Length()), config.Data());
        return 2;
    }
    vsebuild::Text description = vsebuild::MakeText("");
    if (!ResolveConfigured(out->choices, out->build_dir, false, &out->tree, &out->probes, &description, &error))
    {
        vse::out::PrintError("vsebuild %s: configure: %s\n", who, error.CStr());
        return 2;
    }
    if (const int status = ScanFor(who, out->root, out->tree.toolchain.platform, &out->set); status != 0)
    {
        return status;
    }
    // A build file or a marker the scan could not read stops the command: what it built would not be what the files
    // say.
    bool errors = false;
    for (const vsebuild::ScanProblem& p : out->set.problems)
    {
        if (p.error)
        {
            vse::out::PrintError("vsebuild %s: error: %s\n", who, p.message.CStr());
            errors = true;
        }
    }
    return errors ? 2 : 0;
}

vsebuild::PlanRequest RequestFor(const OpenedTree& opened)
{
    vsebuild::PlanRequest request;
    request.root = vsebuild::MakeText(opened.root_text);
    request.build_dir = vsebuild::MakeText(opened.build_dir);
    return request;
}

// Writes the tree's compile_commands.json, and the copy at the root when one was asked for (--link-root, kept from
// then on: the file layer makes no symbolic links, so the copy is refreshed with the tree's).
bool WriteCompileCommands(const OpenedTree& opened, bool link_root, vsebuild::Text* written)
{
    vsebuild::List<vsebuild::CompdbEntry> entries;
    vsebuild::CompdbEntries(opened.set, opened.tree, opened.probes, RequestFor(opened), &entries);
    vsebuild::Text text = vsebuild::MakeText("");
    vsebuild::WriteCompdb(entries, opened.build_dir, &text);
    const vsebuild::Text path = vsebuild::JoinPath(opened.build_dir, "compile_commands.json");
    if (!vsebuild::WriteFileReplacing(path, text))
    {
        *written = vsebuild::MakeText(path);
        return false;
    }
    *written = vsebuild::MakeText(path);
    const vsebuild::Text marker = vsebuild::JoinPath(opened.build_dir, ".vsebuild/link-root");
    if (link_root && !vsebuild::WriteFileReplacing(marker, "the root's compile_commands.json is this tree's\n"))
    {
        *written = vsebuild::MakeText(marker);
        return false;
    }
    if (vsebuild::PathExists(marker))
    {
        const vsebuild::Text at_root = vsebuild::JoinPath(opened.root_text, "compile_commands.json");
        if (!vsebuild::WriteFileReplacing(at_root, text))
        {
            *written = vsebuild::MakeText(at_root);
            return false;
        }
    }
    return true;
}

int Compdb(const Line& line)
{
    if (line.ArgCount() != 1)
    {
        vse::out::PrintError("vsebuild compdb: takes no arguments\n");
        return vsebuild::kExitUsage;
    }
    OpenedTree opened;
    if (const int status = OpenTree("compdb", line, &opened); status != 0)
    {
        return status;
    }
    vsebuild::Text path = vsebuild::MakeText("");
    if (!WriteCompileCommands(opened, line.HasFlag("link-root"), &path))
    {
        vse::out::PrintError("vsebuild compdb: cannot write %s\n", path.CStr());
        return 2;
    }
    vse::out::Print("wrote %s\n", path.CStr());
    return vsebuild::kExitOk;
}

void PrintTo(void*, StringView text)
{
    vse::out::Print("%.*s", static_cast<int>(text.Length()), text.Data());
}

bool ParseCount(StringView text, vse::usize* out)
{
    if (text.Length() == 0 || text.Length() > 6)
    {
        return false;
    }
    vse::usize value = 0;
    for (vse::usize i = 0; i < text.Length(); ++i)
    {
        if (text[i] < '0' || text[i] > '9')
        {
            return false;
        }
        value = value * 10 + static_cast<vse::usize>(text[i] - '0');
    }
    *out = value;
    return true;
}

// The flavors of a plan from --flavor (repeatable; `all` is every flavor the tree builds), plain when none is given.
// Returns 0, or the exit status of a bad value.
int ParseFlavors(const char* who, const Line& line, const OpenedTree& opened, vsebuild::PlanRequest* out)
{
    vsebuild::PlanRequest& request = *out;
    for (vse::usize i = 0; i < line.OptionCount("flavor"); ++i)
    {
        const StringView name = line.OptionAt("flavor", i);
        request.all_flavors = request.all_flavors || name == StringView("all");
        bool known = false;
        for (const vsebuild::Flavor f : {vsebuild::Flavor::Plain, vsebuild::Flavor::Asan, vsebuild::Flavor::Tsan})
        {
            if (name == StringView("all") || name == StringView(vsebuild::FlavorName(f)))
            {
                known = true;
                bool present = false;
                for (const vsebuild::Flavor have : request.flavors)
                {
                    present = present || have == f;
                }
                bool built = false;
                for (const vsebuild::Flavor have : opened.tree.flavors)
                {
                    built = built || have == f;
                }
                if (!present && (name != StringView("all") || built))
                {
                    request.flavors.Push(f);
                }
            }
        }
        if (!known)
        {
            vse::out::PrintError("vsebuild %s: --flavor is plain, asan, tsan or all, not %.*s\n", who,
                                 static_cast<int>(name.Length()), name.Data());
            return vsebuild::kExitUsage;
        }
    }
    if (request.flavors.Size() == 0)
    {
        request.flavors.Push(vsebuild::Flavor::Plain);
    }
    return 0;
}

// Plans and runs the build of `request` in an opened tree (`who` names the command in messages); the options of the
// command line that shape it (--dry-run, --plan-digest, --verbose) are read from `line`.
int BuildTree(const char* who, const Line& line, const OpenedTree& opened, const vsebuild::PlanRequest& request,
              vsebuild::ExecOptions& exec)
{
    vsebuild::BuildPlan plan;
    vsebuild::Text error = vsebuild::MakeText("");
    if (!vsebuild::PlanBuild(opened.set, opened.tree, opened.probes, request, &plan, &error))
    {
        vse::out::PrintError("vsebuild %s: %s\n", who, error.CStr());
        return 2;
    }
    if (line.HasFlag("plan-digest"))
    {
        vse::out::Print("%s\n", vsebuild::PlanDigest(plan).CStr());
        return vsebuild::kExitOk;
    }
    if (line.HasFlag("dry-run"))
    {
        vsebuild::Text text = vsebuild::MakeText("");
        for (vse::usize i = 0; i < plan.graph.Size(); ++i)
        {
            const vsebuild::BuildNode& n = plan.graph.Node(i);
            if (plan.graph.IsGroup(i))
            {
                continue;
            }
            vsebuild::AppendCommandLine(n.command, &text);
            text.Append('\n');
            for (const vsebuild::List<vsebuild::Text>& post : n.post_commands)
            {
                vsebuild::AppendCommandLine(post, &text);
                text.Append('\n');
            }
        }
        vse::out::PrintText(text.CStr());
        return vsebuild::kExitOk;
    }
    // The generated files first, each written only when it changed (an unchanged unity file compiles nothing).
    for (const vsebuild::GeneratedFile& g : plan.generated)
    {
        vsebuild::Text existing = vsebuild::MakeText("");
        if (vsebuild::ReadWholeFile(g.path, &existing) && existing == g.text.View())
        {
            continue;
        }
        if (!vsebuild::WriteFileReplacing(g.path, g.text))
        {
            vse::out::PrintError("vsebuild %s: cannot write %s\n", who, g.path.CStr());
            return 2;
        }
    }
    vsebuild::Text flavor_targets = vsebuild::MakeText("");
    vsebuild::FlavorTargets(opened.set, opened.tree, request, &flavor_targets);
    const vsebuild::Text flavor_path = vsebuild::JoinPath(opened.build_dir, "flavor_targets.txt");
    vsebuild::Text existing = vsebuild::MakeText("");
    if (!(vsebuild::ReadWholeFile(flavor_path, &existing) && existing == flavor_targets.View()) &&
        !vsebuild::WriteFileReplacing(flavor_path, flavor_targets))
    {
        vse::out::PrintError("vsebuild %s: cannot write %s\n", who, flavor_path.CStr());
        return 2;
    }
    vsebuild::List<vsebuild::Text> known;
    vsebuild::KnownOutputs(opened.set, opened.tree, request, &known);
    exec.verbose = line.HasFlag("verbose");
    exec.progress = vse::os::IsTerminal(1) && !exec.verbose;
    exec.state_dir = vsebuild::JoinPath(opened.build_dir, ".vsebuild");
    exec.tool_version = vsebuild::MakeText(vsebuild::kToolVersion);
    exec.stop = vsebuild::InstallInterruptHandlers();
    exec.print = &PrintTo;
    exec.known_outputs = &known;
    vsebuild::BuildResult result;
    if (!vsebuild::RunBuild(plan.graph, exec, &result, &error))
    {
        vse::out::PrintError("vsebuild %s: %s\n", who, error.CStr());
        return 2;
    }
    if (result.state_note.Length() > 0)
    {
        vse::out::Print("vsebuild %s: %s\n", who, result.state_note.CStr());
    }
    for (const vsebuild::Text& f : result.failures)
    {
        vse::out::PrintError("FAILED: %s\n", f.CStr());
    }
    vse::out::Print("vsebuild %s: %zu ran, %zu up to date, %zu failed, %zu not run%s\n", who,
                    static_cast<vse::usize>(result.ran), static_cast<vse::usize>(result.up_to_date),
                    static_cast<vse::usize>(result.failed), static_cast<vse::usize>(result.skipped),
                    result.interrupted ? " (stopped)" : "");
    if (result.interrupted)
    {
        return 130;
    }
    return result.Succeeded() ? vsebuild::kExitOk : 1;
}

int Build(const Line& line)
{
    vsebuild::ExecOptions exec;
    StringView value;
    if (line.TryGetOption("jobs", value) && (!ParseCount(value, &exec.jobs) || exec.jobs == 0))
    {
        vse::out::PrintError("vsebuild build: --jobs takes a number above 0\n");
        return vsebuild::kExitUsage;
    }
    if (line.TryGetOption("keep-going", value) && !ParseCount(value, &exec.keep_going))
    {
        vse::out::PrintError("vsebuild build: --keep-going takes a number (0 never stops)\n");
        return vsebuild::kExitUsage;
    }
    OpenedTree opened;
    if (const int status = OpenTree("build", line, &opened); status != 0)
    {
        return status;
    }
    vsebuild::PlanRequest request = RequestFor(opened);
    for (vse::usize i = 1; i < line.ArgCount(); ++i)
    {
        request.targets.Push(vsebuild::MakeText(line.Arg(i)));
    }
    if (const int status = ParseFlavors("build", line, opened, &request); status != 0)
    {
        return status;
    }
    return BuildTree("build", line, opened, request, exec);
}

// Compiles the regular expression an option gives (none when it is not given).
bool CompileFilter(const Line& line, const char* long_name, const char* short_name, vsebuild::Regex* out, bool* given)
{
    StringView value;
    *given = line.TryGetOption(long_name, value) || (short_name != nullptr && line.TryGetOption(short_name, value));
    if (!*given)
    {
        return true;
    }
    vsebuild::Text why = vsebuild::MakeText("");
    if (!out->Compile(value, &why))
    {
        vse::out::PrintError("vsebuild test: the pattern '%.*s' is not a regular expression: %s\n",
                             static_cast<int>(value.Length()), value.Data(), why.CStr());
        return false;
    }
    return true;
}

struct TestProgress
{
    const vsebuild::List<vsebuild::TestItem>* tests;
    bool verbose;
    bool terminal;
};

void PrintProgress(void* user, vse::usize index, const vsebuild::TestResult& result, vse::usize done, vse::usize total)
{
    const TestProgress* progress = static_cast<const TestProgress*>(user);
    const vsebuild::TestItem& test = (*progress->tests)[index];
    const bool quiet = result.outcome == vsebuild::TestOutcome::Passed;
    if (quiet && !progress->verbose)
    {
        if (progress->terminal && (done % 16 == 0 || done == total))
        {
            vse::out::Print("\r%zu/%zu", static_cast<vse::usize>(done), static_cast<vse::usize>(total));
        }
        return;
    }
    vse::out::Print("%s%zu/%zu %s %s [%s]%s%s\n", progress->terminal ? "\r" : "", static_cast<vse::usize>(done),
                    static_cast<vse::usize>(total), vsebuild::TestOutcomeName(result.outcome), test.name.CStr(),
                    test.target.CStr(), result.detail.Length() > 0 ? ": " : "", result.detail.CStr());
}

// `test [target...]`: builds the test executables (those named, with --flavor the flavors asked), lists their cases the
// way ctest would and runs them, each in its own process. --list stops after the listing: one line per test, its name
// and its labels, tab-separated.
int Test(const Line& line)
{
    vsebuild::ExecOptions exec;
    vse::usize jobs = vse::Thread::HardwareConcurrency() > 0 ? vse::Thread::HardwareConcurrency() : 1;
    StringView value;
    if (line.TryGetOption("jobs", value) && (!ParseCount(value, &jobs) || jobs == 0))
    {
        vse::out::PrintError("vsebuild test: --jobs takes a number above 0\n");
        return vsebuild::kExitUsage;
    }
    exec.jobs = jobs;
    if (line.TryGetOption("keep-going", value) && !ParseCount(value, &exec.keep_going))
    {
        vse::out::PrintError("vsebuild test: --keep-going takes a number (0 never stops)\n");
        return vsebuild::kExitUsage;
    }
    vsebuild::Regex include;
    vsebuild::Regex exclude;
    bool has_include = false;
    bool has_exclude = false;
    if (!CompileFilter(line, "label", "-L", &include, &has_include) ||
        !CompileFilter(line, "label-exclude", nullptr, &exclude, &has_exclude))
    {
        return vsebuild::kExitUsage;
    }
    OpenedTree opened;
    if (const int status = OpenTree("test", line, &opened); status != 0)
    {
        return status;
    }
    vsebuild::PlanRequest request = RequestFor(opened);
    for (vse::usize i = 1; i < line.ArgCount(); ++i)
    {
        request.targets.Push(vsebuild::MakeText(line.Arg(i)));
    }
    if (const int status = ParseFlavors("test", line, opened, &request); status != 0)
    {
        return status;
    }
    if (!line.HasFlag("no-build") && !line.HasFlag("list"))
    {
        exec.stop = vsebuild::InstallInterruptHandlers();
        if (const int status = BuildTree("test", line, opened, request, exec); status != 0)
        {
            return status;
        }
    }
    vsebuild::Text phases_text = vsebuild::MakeText("");
    vsebuild::PhaseMap phases;
    vsebuild::Text error = vsebuild::MakeText("");
    const vsebuild::Text phases_path = vsebuild::JoinPath(opened.root_text, "tests/phases.txt");
    if (!vsebuild::ReadWholeFile(phases_path, &phases_text) || !phases.Parse(phases_text.View(), &error))
    {
        vse::out::PrintError("vsebuild test: tests/phases.txt: %s\n",
                             error.Length() > 0 ? error.CStr() : "cannot be read");
        return 2;
    }
    vsebuild::CatalogRequest catalog_request;
    catalog_request.set = &opened.set;
    catalog_request.root = vsebuild::MakeText(opened.root_text);
    catalog_request.build_dir = vsebuild::MakeText(opened.build_dir);
    for (const vsebuild::Flavor f : request.flavors)
    {
        catalog_request.flavors.Push(f);
    }
    catalog_request.phases = &phases;
    for (const vsebuild::Text& t : request.targets)
    {
        catalog_request.targets.Push(vsebuild::MakeText(t.View()));
    }
    vsebuild::Catalog catalog;
    if (!vsebuild::BuildCatalog(catalog_request, &catalog, &error))
    {
        vse::out::PrintError("vsebuild test: %s\n", error.CStr());
        return 2;
    }
    if (request.targets.Size() > 0 && catalog.notes.Size() > 0)
    {
        // A test executable that was asked for and is not there must not read as "no test failed".
        vse::out::PrintError("vsebuild test: %s\n", catalog.notes[0].CStr());
        return 2;
    }
    if (request.targets.Size() == 0 && catalog.notes.Size() > 8)
    {
        vse::out::PrintError("vsebuild test: %zu test executables are not built (name a target to see which)\n",
                             static_cast<vse::usize>(catalog.notes.Size()));
    }
    else
    {
        for (const vsebuild::Text& note : catalog.notes)
        {
            vse::out::PrintError("vsebuild test: %s\n", note.CStr());
        }
    }
    vsebuild::List<vse::usize> selected;
    for (vse::usize i = 0; i < catalog.tests.Size(); ++i)
    {
        if (vsebuild::LabelsSelected(catalog.tests[i].labels, has_include ? &include : nullptr,
                                     has_exclude ? &exclude : nullptr))
        {
            selected.Push(i);
        }
    }
    if (line.HasFlag("list"))
    {
        vsebuild::Text text = vsebuild::MakeText("");
        for (const vse::usize i : selected)
        {
            const vsebuild::TestItem& t = catalog.tests[i];
            text.Append(t.name.View());
            text.Append('\t');
            for (vse::usize l = 0; l < t.labels.Size(); ++l)
            {
                text.Append(l > 0 ? ";" : "");
                text.Append(t.labels[l].View());
            }
            text.Append('\n');
        }
        vse::out::PrintText(text.CStr());
        return vsebuild::kExitOk;
    }
    vsebuild::RunOptions run;
    run.jobs = jobs;
    run.build_dir = vsebuild::MakeText(opened.build_dir);
    run.stop = vsebuild::InstallInterruptHandlers();
    TestProgress progress{&catalog.tests, line.HasFlag("verbose"), vse::os::IsTerminal(1)};
    run.progress = &PrintProgress;
    run.progress_user = &progress;
    vsebuild::List<vsebuild::TestResult> results;
    if (!vsebuild::RunTests(catalog.tests, selected, run, &results, &error))
    {
        vse::out::PrintError("vsebuild test: %s\n", error.CStr());
        return 2;
    }
    vsebuild::Text log = vsebuild::MakeText("");
    for (vse::usize p = 0; p < results.Size(); ++p)
    {
        vsebuild::AppendLogEntry(catalog.tests[selected[p]], results[p], &log);
    }
    const vsebuild::Text log_path = vsebuild::JoinPath(opened.build_dir, "Testing/test-output.log");
    if (!vsebuild::WriteFileReplacing(log_path, log))
    {
        vse::out::PrintError("vsebuild test: cannot write %s\n", log_path.CStr());
        return 2;
    }
    vsebuild::Text report = vsebuild::MakeText("");
    vsebuild::AppendReport(catalog.tests, selected, results, &report);
    vse::out::PrintText(report.CStr());
    vse::out::Print("vsebuild test: the output of every test is in %s\n", log_path.CStr());
    const vsebuild::Summary summary = vsebuild::Summarize(results);
    if (summary.not_run > 0)
    {
        return 130;
    }
    return summary.Succeeded() ? vsebuild::kExitOk : 1;
}

// `compare-cmake <cmake build dir> [target...]`: the tree's plan for the targets and CMake's commands for its own
// targets (`ninja -t commands`), put into one form and compared; the differences not listed in the differences file
// and the file's stale entries are printed (none with --partial, for a comparison of part of the targets). Exit 0 when
// there are none, 1 when there are.
int CompareCmake(const Line& line)
{
    if (line.ArgCount() < 2)
    {
        vse::out::PrintError("vsebuild compare-cmake: give the CMake build tree to compare with\n");
        return vsebuild::kExitUsage;
    }
    vse::io::Path cmake_path;
    if (!ParseAbsolute(line.Arg(1), &cmake_path))
    {
        vse::out::PrintError("vsebuild compare-cmake: the CMake build tree is not a path\n");
        return vsebuild::kExitUsage;
    }
    const vsebuild::Text cmake_dir = vsebuild::NormalizePath(cmake_path.View());
    OpenedTree opened;
    if (const int status = OpenTree("compare-cmake", line, &opened); status != 0)
    {
        return status;
    }
    vsebuild::PlanRequest request = RequestFor(opened);
    for (vse::usize i = 2; i < line.ArgCount(); ++i)
    {
        request.targets.Push(vsebuild::MakeText(line.Arg(i)));
    }
    if (const int status = ParseFlavors("compare-cmake", line, opened, &request); status != 0)
    {
        return status;
    }
    vsebuild::Text differences_path = vsebuild::JoinPath(opened.root_text, "tools/vsebuild/cmake_differences.txt");
    StringView given;
    if (line.TryGetOption("differences", given))
    {
        vse::io::Path absolute;
        if (!ParseAbsolute(given, &absolute))
        {
            vse::out::PrintError("vsebuild compare-cmake: --differences is not a path\n");
            return vsebuild::kExitUsage;
        }
        differences_path = vsebuild::NormalizePath(absolute.View());
    }
    vsebuild::SystemHost host;
    vsebuild::Text differences_text = vsebuild::MakeText("");
    vsebuild::List<vsebuild::Allowance> allowances;
    vsebuild::Text error = vsebuild::MakeText("");
    if (!host.ReadTextFile(differences_path, &differences_text))
    {
        vse::out::PrintError("vsebuild compare-cmake: cannot read %s\n", differences_path.CStr());
        return 2;
    }
    if (!vsebuild::ParseDifferences(differences_text, &allowances, &error))
    {
        vse::out::PrintError("vsebuild compare-cmake: %s:%s\n", differences_path.CStr(), error.CStr());
        return 2;
    }
    vsebuild::BuildPlan plan;
    if (!vsebuild::PlanBuild(opened.set, opened.tree, opened.probes, request, &plan, &error))
    {
        vse::out::PrintError("vsebuild compare-cmake: %s\n", error.CStr());
        return 2;
    }
    // CMake's side: the commands Ninja would run for its targets (the same names unless --cmake-target gives them).
    vsebuild::List<StringView> arguments;
    arguments.Push("-C");
    arguments.Push(cmake_dir);
    arguments.Push("-t");
    arguments.Push("commands");
    if (line.OptionCount("cmake-target") > 0)
    {
        for (vse::usize i = 0; i < line.OptionCount("cmake-target"); ++i)
        {
            arguments.Push(line.OptionAt("cmake-target", i));
        }
    }
    else
    {
        for (const vsebuild::Text& t : request.targets)
        {
            arguments.Push(t);
        }
    }
    // The make program the CMake tree recorded (`ninja` when its cache names none).
    vsebuild::Text cache = vsebuild::MakeText("");
    vsebuild::Text make_program = vsebuild::MakeText("ninja");
    if (host.ReadTextFile(vsebuild::View(vsebuild::JoinPath(cmake_dir, "CMakeCache.txt")), &cache))
    {
        make_program = vsebuild::MakeProgramFromCache(cache);
    }
    vsebuild::RunResult ran;
    if (!host.Run(make_program, vse::Span<const StringView>(arguments.Data(), arguments.Size()), 0, &ran))
    {
        vse::out::PrintError("vsebuild compare-cmake: cannot run %s (it reads the CMake tree's commands)\n",
                             make_program.CStr());
        return 2;
    }
    if (ran.exit_code != 0)
    {
        vse::out::PrintError("vsebuild compare-cmake: ninja -t commands failed:\n%s", ran.output.CStr());
        return 2;
    }
    const vsebuild::QuoteStyle style = vsebuild::IsMsvcLike(opened.tree.toolchain.family)
                                           ? vsebuild::QuoteStyle::Windows
                                           : vsebuild::QuoteStyle::Posix;
    vsebuild::RawCommands cmake_raw;
    if (!vsebuild::ReadNinjaCommands(ran.output, cmake_dir, style, host, &cmake_raw, &error))
    {
        vse::out::PrintError("vsebuild compare-cmake: %s\n", error.CStr());
        return 2;
    }
    vsebuild::RawCommands our_raw;
    if (!vsebuild::PlanCommands(plan, opened.build_dir, style, &our_raw, &error))
    {
        vse::out::PrintError("vsebuild compare-cmake: %s\n", error.CStr());
        return 2;
    }
    vsebuild::ComparePaths paths;
    paths.root = vsebuild::MakeText(opened.root_text);
    paths.cmake_build = vsebuild::MakeText(cmake_dir);
    paths.our_build = vsebuild::MakeText(opened.build_dir);
    vsebuild::NormalCommands ours;
    vsebuild::NormalCommands cmake;
    vsebuild::NormalizeCommands(our_raw, paths, &ours);
    vsebuild::NormalizeCommands(cmake_raw, paths, &cmake);
    vsebuild::List<vsebuild::Difference> found;
    vsebuild::CompareCommands(ours, cmake, &found);
    vsebuild::CompareReport report;
    vsebuild::ApplyDifferences(found, ours, cmake, !line.HasFlag("partial"), &allowances, &report);
    vsebuild::Text text = vsebuild::MakeText("");
    vsebuild::AppendReport(report, &text);
    vse::out::PrintText(text.CStr());
    return report.Clean() ? vsebuild::kExitOk : 1;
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
    // Absolute paths from here on: the probes and the configure cache keep paths under the build tree, which a later
    // build from another directory must still find.
    StringView root = ".";
    line.TryGetOption("root", root);
    vse::io::Path root_path;
    if (!ParseRoot(root, &root_path))
    {
        vse::out::PrintError("vsebuild configure: --root is not a path\n");
        return vsebuild::kExitUsage;
    }
    const vsebuild::Text root_text = vsebuild::NormalizePath(root_path.View());
    vsebuild::Text build_dir = vsebuild::MakeText("");
    StringView given_dir;
    if (line.TryGetOption("build-dir", given_dir))
    {
        vse::io::Path absolute;
        if (!ParseAbsolute(given_dir, &absolute))
        {
            vse::out::PrintError("vsebuild configure: --build-dir is not a path\n");
            return vsebuild::kExitUsage;
        }
        build_dir = vsebuild::NormalizePath(absolute.View());
    }
    else
    {
        vsebuild::Text leaf = vsebuild::MakeText("build/vse-");
        leaf.Append(configuration->name);
        build_dir = vsebuild::JoinPath(root_text, leaf);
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
    vsebuild::Text description = vsebuild::MakeText("");
    if (!ResolveConfigured(choices, build_dir, line.HasFlag("fresh"), &tree, &probes, &description, &error))
    {
        vse::out::PrintError("vsebuild configure %s: %s\n", configuration->name, error.CStr());
        return 2;
    }
    description.Append("build tree:    ");
    description.Append(build_dir);
    description.Append('\n');
    vse::out::PrintText(description.CStr());

    // compile_commands.json, from the scan of the tree for the configuration's platform.
    OpenedTree opened;
    opened.root = vse::Move(root_path);
    opened.root_text = vsebuild::MakeText(root_text);
    opened.build_dir = vsebuild::MakeText(build_dir);
    opened.tree = vse::Move(tree);
    opened.probes = vse::Move(probes);
    if (const int status = ScanFor("configure", opened.root, opened.tree.toolchain.platform, &opened.set); status != 0)
    {
        return status;
    }
    vsebuild::Text compdb = vsebuild::MakeText("");
    if (!WriteCompileCommands(opened, line.HasFlag("link-root"), &compdb))
    {
        vse::out::PrintError("vsebuild configure: cannot write %s\n", compdb.CStr());
        return 2;
    }
    vse::out::Print("compile db:    %s\n", compdb.CStr());
    return vsebuild::kExitOk;
}

// Whether a command takes an option of the shared table.
bool CommandTakes(vsebuild::Command command, StringView option)
{
    if (command == vsebuild::Command::Explain)
    {
        return option == StringView("root") || option == StringView("platform");
    }
    if (command == vsebuild::Command::Test)
    {
        for (const vse::os::CommandLineOption& o : kTestOptions)
        {
            if (option == StringView(o.name))
            {
                return true;
            }
        }
    }
    if (command == vsebuild::Command::Test && (option == StringView("dry-run") || option == StringView("plan-digest")))
    {
        return false;  // they would print the build's plan and then run tests
    }
    if (command == vsebuild::Command::Build || command == vsebuild::Command::Compdb ||
        command == vsebuild::Command::CompareCmake || command == vsebuild::Command::Test)
    {
        if (option == StringView("root") || option == StringView("build-dir") || option == StringView("config"))
        {
            return true;
        }
        if (command == vsebuild::Command::Compdb)
        {
            return option == StringView("link-root");
        }
        if (command == vsebuild::Command::CompareCmake)
        {
            if (option == StringView("flavor"))
            {
                return true;
            }
            for (const vse::os::CommandLineOption& o : kCompareOptions)
            {
                if (option == StringView(o.name))
                {
                    return true;
                }
            }
            return false;
        }
        for (const vse::os::CommandLineOption& o : kBuildOptions)
        {
            if (option == StringView(o.name))
            {
                return true;
            }
        }
        return false;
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
    for (const vse::os::CommandLineOption& o : kBuildOptions)
    {
        options.Push(o);
    }
    for (const vse::os::CommandLineOption& o : kCompareOptions)
    {
        options.Push(o);
    }
    for (const vse::os::CommandLineOption& o : kTestOptions)
    {
        options.Push(o);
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
    if (command == vsebuild::Command::Build)
    {
        return Build(line);
    }
    if (command == vsebuild::Command::Test)
    {
        return Test(line);
    }
    if (command == vsebuild::Command::Compdb)
    {
        return Compdb(line);
    }
    if (command == vsebuild::Command::CompareCmake)
    {
        return CompareCmake(line);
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
