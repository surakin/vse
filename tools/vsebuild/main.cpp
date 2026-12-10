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
//   vsebuild clean [target...] [--config NAME | --build-dir DIR] [--root DIR] [--flavor F]... [--dry-run] [--tests]
//                  [--all-files]
//                                     remove what a build made (the flavors and targets asked), keeping the
//                                     configuration
//   vsebuild compdb [--config NAME | --build-dir DIR] [--root DIR] [--link-root]
//                                     write the tree's compile_commands.json (configure writes it too)
//   vsebuild vscode [--config NAME | --build-dir DIR] [--root DIR]
//                                     write the build, test and debug entries of .vscode/tasks.json and launch.json
//   vsebuild install <prefix> [--config NAME | --build-dir DIR] [--root DIR]
//                                     copy the shared engine library, the public headers and the package files to a
//                                     prefix
//   vsebuild compare-cmake <cmake build dir> [target...] [--config NAME | --build-dir DIR] [--root DIR]
//                  [--flavor F]... [--cmake-target NAME]... [--differences FILE] [--partial]
//                                     compare the tree's commands with a CMake build tree's
//
// Exit status: 0 done; 64 the command line cannot be read (an unknown command or option, a missing value); 69 the
// command is not written yet; 1 `explain` found nothing for the query, a build failed, `clean` could not remove a file,
// or `compare-cmake` found differences that are not listed; 2 the tree or the module map cannot be read, `configure`
// cannot find what the configuration needs, or a build cannot be planned; 130 a build was stopped (Ctrl-C).
//
// Built two ways: by bootstrap.sh / bootstrap.ps1 from bootstrap.cpp in one compiler command (no other build tool), and
// by itself, like any program of the tree.
#include "cli.h"
#include "compare/compare.h"
#include "configurations.h"
#include "probe/cache.h"
#include "probe/probes.h"
#include "graph/module_map.h"
#include "exec/build_state.h"
#include "exec/clean.h"
#include "exec/executor.h"
#include "algorithm.h"
#include "editor/vscode.h"
#include "exec/files.h"
#include "install/install.h"
#include "os/os.h"
#include "rules/plan.h"
#include "scan/scan.h"
#include "test/catalog.h"
#include "test/git_state.h"
#include "test/phase_map.h"
#include "test/regex.h"
#include "test/runner.h"
#include "test/selection.h"

#include "build_defs.h"
#include "log/output.h"
#include "mem/heap_allocator.h"
#include "io/file.h"
#include "io/file_system.h"
#include "io/path.h"
#include "lang/limits.h"
#include "os/command_line.h"
#include "os/terminal.h"
#include "sync/thread.h"

namespace
{

using vse::HeapAllocator;
using vse::StringView;

// The scan's name for a toolchain's processor.
vsebuild::TargetArch ScanArch(vsebuild::Arch arch)
{
    return arch == vsebuild::Arch::Arm64 ? vsebuild::TargetArch::Arm64 : vsebuild::TargetArch::X64;
}

// Reads the module map under a root and scans the tree for a platform; prints why when it cannot.
int ScanFor(const char* who, const vse::io::Path& root, vsebuild::Platform platform, vsebuild::TargetSet* set,
            vsebuild::TargetArch arch = vsebuild::TargetArch::X64)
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
    if (!vsebuild::ScanTree(root, map, platform, set, &error, arch))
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
    // The processor of the machine, not of this binary (an x86-64 tool under Rosetta 2 explains the arm64 Mac's tree):
    // only macOS has two.
    vsebuild::SystemHost explain_host;
    const vsebuild::TargetArch explain_arch = platform == vsebuild::Platform::Macos && explain_host.HostRunsArm64()
                                                  ? vsebuild::TargetArch::Arm64
                                                  : vsebuild::TargetArch::X64;
    if (const int status = ScanFor("explain", root, platform, &set, explain_arch); status != 0)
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
constexpr vse::Array<vse::os::CommandLineOption, 8> kBuildOptions = {{
    {"config", true},
    {"flavor", true, true},
    {"jobs", true},
    {"keep-going", true},
    {"verbose", false},
    {"dry-run", false},
    {"plan-digest", false},
    {"times", false},
}};

// The options of `clean` besides the tree's (`config`, `flavor` and `dry-run` come from the build table).
constexpr vse::Array<vse::os::CommandLineOption, 2> kCleanOptions = {{
    {"tests", false},
    {"all-files", false},
}};

// The options of `compare-cmake` besides the tree's (`config`, `flavor` from the build table).
constexpr vse::Array<vse::os::CommandLineOption, 3> kCompareOptions = {{
    {"cmake-target", true, true},
    {"differences", true},
    {"partial", false},
}};

// The options of `test` besides those of `build`: the label filters (`-L` as ctest's, `--label-exclude` for its `-LE`)
// and the name filter (`--name-exclude` for its `-E`).
constexpr vse::Array<vse::os::CommandLineOption, 23> kTestOptions = {{
    {"-L", true},
    {"label", true},
    {"label-exclude", true},
    {"name-exclude", true},
    {"name", true},
    {"-R", true},
    {"timeout", true},
    {"list", false},
    {"no-build", false},
    {"current", false},
    {"affected", false},
    {"all", false},
    {"start-day", false},
    {"since", true},
    {"soak", false},
    {"display", false},
    {"no-display", false},
    {"crashes", false},
    {"repo-root", true},
    {"diff-from-file", true},
    {"additive-from-file", true},
    {"current-phase-file", true},
    {"side-phases-file", true},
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
    vse::u64 configure_ms = 0;  // reading the choices and the probe answers
    vse::u64 scan_ms = 0;       // the scan of the source tree
};

int OpenTree(const char* who, const Line& line, OpenedTree* out)
{
    const vse::u64 open_start = vse::os::MonotonicTimeNanos();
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
    const vse::u64 scan_start = vse::os::MonotonicTimeNanos();
    out->configure_ms = (scan_start - open_start) / 1000000;
    if (const int status = ScanFor(who, out->root, out->tree.toolchain.platform, &out->set,
                                   ScanArch(out->tree.toolchain.arch));
        status != 0)
    {
        return status;
    }
    out->scan_ms = (vse::os::MonotonicTimeNanos() - scan_start) / 1000000;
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
    // The paths header's table: a tree without one (a fixture) has no header and no include directory.
    const vsebuild::Text table_path = vsebuild::JoinPath(opened.root_text, "tools/vsebuild/build_paths.txt");
    vsebuild::ReadWholeFile(table_path.View(), &request.build_paths_table);
    for (const vsebuild::Target& t : opened.set.targets)
    {
        if (t.exports.Length() > 0)
        {
            vsebuild::ExportList list;
            list.path = vsebuild::MakeText(t.exports.View());
            vsebuild::ReadWholeFile(vsebuild::JoinPath(opened.root_text, t.exports.View()).View(), &list.text);
            request.exports.Push(vse::Move(list));
        }
    }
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
    // The paths header the commands name (`-I<build>/generated/plain`) is written too, so the entries can be read by an
    // editor or clang-tidy without a build; a tree that cannot be planned leaves it out (the database is still
    // written).
    vsebuild::PlanRequest plan_request = RequestFor(opened);
    plan_request.flavors.Push(vsebuild::Flavor::Plain);
    vsebuild::BuildPlan plan;
    vsebuild::Text plan_error = vsebuild::MakeText("");
    if (vsebuild::PlanBuild(opened.set, opened.tree, opened.probes, plan_request, &plan, &plan_error))
    {
        for (const vsebuild::GeneratedFile& g : plan.generated)
        {
            vsebuild::Text current = vsebuild::MakeText("");
            if (g.path.View().EndsWith("/build_paths.h") &&
                !(vsebuild::ReadWholeFile(g.path, &current) && current == g.text.View()) &&
                !vsebuild::WriteFileReplacing(g.path, g.text))
            {
                *written = vsebuild::MakeText(g.path);
                return false;
            }
        }
    }
    else
    {
        vse::out::PrintError(
            "vsebuild: note: the tree cannot be planned (%s): the paths header the commands name is not written\n",
            plan_error.CStr());
    }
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

// Writes `file` under `.vscode/`: the entries between the tool's two marker lines, the person's own entries kept.
bool WriteVscodeFile(const char* who, const vsebuild::Text& root, const char* name, const char* array,
                     const vsebuild::Text& entries)
{
    const vsebuild::Text path = vsebuild::JoinPath(root, vsebuild::Concat({".vscode/", name}).View());
    vsebuild::Text existing = vsebuild::MakeText("");
    if (vsebuild::PathExists(path.View()) && !vsebuild::ReadWholeFile(path.View(), &existing))
    {
        vse::out::PrintError("vsebuild %s: cannot read %s\n", who, path.CStr());
        return false;
    }
    vsebuild::Text merged = vsebuild::MakeText("");
    vsebuild::Text error = vsebuild::MakeText("");
    if (!vsebuild::MergeVscodeFile(existing, array, entries, &merged, &error))
    {
        vse::out::PrintError("vsebuild %s: %s: %s\n", who, path.CStr(), error.CStr());
        return false;
    }
    if (!vsebuild::MakeParentDirectories(path.View()) || !vsebuild::WriteFileReplacing(path.View(), merged.View()))
    {
        vse::out::PrintError("vsebuild %s: cannot write %s\n", who, path.CStr());
        return false;
    }
    vse::out::Print("wrote %s\n", path.CStr());
    return true;
}

// `vsebuild vscode`: tasks to build and test, and a launch entry for each program and test program of the tree.
int Vscode(const Line& line)
{
    if (line.ArgCount() != 1)
    {
        vse::out::PrintError("vsebuild vscode: takes no arguments\n");
        return vsebuild::kExitUsage;
    }
    OpenedTree opened;
    if (const int status = OpenTree("vscode", line, &opened); status != 0)
    {
        return status;
    }
    vsebuild::VscodeRequest request;
    request.root = vsebuild::MakeText(opened.root_text);
    request.build_dir = vsebuild::MakeText(opened.build_dir);
    request.platform = opened.tree.toolchain.platform;
    vse::io::Path self;
    if (!vse::io::ExecutablePath(&self).Ok())
    {
        vse::out::PrintError("vsebuild vscode: cannot find this program's own file\n");
        return 2;
    }
    request.tool = vsebuild::NormalizePath(self.View());
    for (const vsebuild::Target& t : opened.set.targets)
    {
        if ((t.kind == vsebuild::TargetKind::Program || t.kind == vsebuild::TargetKind::Test) &&
            (!t.shared_only || opened.choices.shared))
        {
            vsebuild::VscodeProgram program;
            program.name = vsebuild::MakeText(t.name.View());
            program.directory = vsebuild::JoinPath(opened.build_dir, t.dir.View());
            program.path = vsebuild::JoinPath(
                program.directory, vsebuild::OutputFileName(opened.tree.toolchain, t.kind, t.name.View()).View());
            request.programs.Push(vse::Move(program));
        }
    }
    vse::Sort(vse::Span<vsebuild::VscodeProgram>(request.programs.Data(), request.programs.Size()),
              [](const vsebuild::VscodeProgram& a, const vsebuild::VscodeProgram& b)
              { return a.name.View() < b.name.View(); });
    if (!WriteVscodeFile("vscode", request.root, "tasks.json", "tasks", vsebuild::VscodeTaskEntries(request)) ||
        !WriteVscodeFile("vscode", request.root, "launch.json", "configurations",
                         vsebuild::VscodeLaunchEntries(request)))
    {
        return 2;
    }
    vse::out::Print(
        "%zu programs; clangd and the C/C++ extension read compile_commands.json (vsebuild compdb --link-root)\n",
        request.programs.Size());
    return vsebuild::kExitOk;
}

// `vsebuild install <prefix>`: the shared library (built), the public headers and the package files, under the prefix
// only.
int Install(const Line& line)
{
    if (line.ArgCount() != 2)
    {
        vse::out::PrintError("vsebuild install: give the prefix to install to\n");
        return vsebuild::kExitUsage;
    }
    OpenedTree opened;
    if (const int status = OpenTree("install", line, &opened); status != 0)
    {
        return status;
    }
    vse::io::Path prefix;
    if (!ParseAbsolute(line.Arg(1), &prefix))
    {
        vse::out::PrintError("vsebuild install: the prefix is not a path\n");
        return vsebuild::kExitUsage;
    }
    if (!opened.choices.shared)
    {
        vse::out::PrintError(
            "vsebuild install: the tree is not a shared one: only the shared engine library is installed "
            "(vsebuild configure <configuration> --shared)\n");
        return vsebuild::kExitUsage;
    }
    vsebuild::InstallRequest request;
    request.root = vsebuild::MakeText(opened.root_text);
    request.build_dir = vsebuild::MakeText(opened.build_dir);
    request.prefix = vsebuild::NormalizePath(prefix.View());
    request.platform = opened.tree.toolchain.platform;
    vsebuild::Text manifest = vsebuild::MakeText("");
    vsebuild::Text error = vsebuild::MakeText("");
    if (!vsebuild::Install(request, &manifest, &error))
    {
        vse::out::PrintError("vsebuild install: %s\n", error.CStr());
        return 2;
    }
    vse::out::Print("installed to %s:\n%s", request.prefix.CStr(), manifest.CStr());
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
    const vse::u64 plan_start = vse::os::MonotonicTimeNanos();
    if (!vsebuild::PlanBuild(opened.set, opened.tree, opened.probes, request, &plan, &error))
    {
        vse::out::PrintError("vsebuild %s: %s\n", who, error.CStr());
        return 2;
    }
    const vse::u64 plan_ms = (vse::os::MonotonicTimeNanos() - plan_start) / 1000000;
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
        if (!vsebuild::WriteGeneratedFile(g.path, g.text))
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
    const bool built = vsebuild::RunBuild(plan.graph, exec, &result, &error);
    if (line.HasFlag("times"))
    {
        vse::out::Print(
            "vsebuild %s: times (ms): configure %zu, scan %zu, plan %zu, state load %zu, commands %zu, state write %zu\n",
            who, static_cast<vse::usize>(opened.configure_ms), static_cast<vse::usize>(opened.scan_ms),
            static_cast<vse::usize>(plan_ms), static_cast<vse::usize>(result.state_load_ms),
            static_cast<vse::usize>(result.commands_ms), static_cast<vse::usize>(result.state_write_ms));
    }
    if (!built)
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

// The files `clean` removes for a plan: what its commands write, their depfiles and temporary names, the links their
// post-commands make, the generated unity files, and the debug files that sit beside a program.
void CleanCandidates(const vsebuild::BuildPlan& plan, vsebuild::List<vsebuild::Text>* out)
{
    auto add = [out](StringView path) { out->Push(vsebuild::MakeText(path)); };
    for (const vsebuild::GeneratedFile& g : plan.generated)
    {
        add(g.path.View());
    }
    for (vse::usize i = 0; i < plan.graph.Size(); ++i)
    {
        const vsebuild::BuildNode& n = plan.graph.Node(i);
        if (plan.graph.IsGroup(i))
        {
            continue;
        }
        for (const vsebuild::Text& o : n.outputs)
        {
            add(o.View());
            // A program or library leaves its debug files beside it: a dSYM (macOS), a .pdb and .ilk (Windows).
            const StringView path = o.View();
            vsebuild::Text sibling = vsebuild::MakeText(path);
            if (!path.EndsWith(".o") && !path.EndsWith(".obj") && !path.EndsWith(".d"))
            {
                sibling.Append(".dSYM");  // a program's or a library's (libengine.dylib.dSYM)
                add(sibling.View());
            }
            if (path.EndsWith(".exe") || path.EndsWith(".dll"))
            {
                for (const char* extension : {".pdb", ".ilk", ".exp"})
                {
                    vsebuild::Text debug = vsebuild::MakeText(path.Substring(0, path.Length() - 4));
                    debug.Append(extension);
                    add(debug.View());
                }
            }
        }
        if (n.depfile.Length() > 0)
        {
            add(n.depfile.View());
        }
        for (const vsebuild::Text& r : n.renames)
        {
            add(r.View());
        }
        for (const vsebuild::List<vsebuild::Text>& post : n.post_commands)
        {
            // `ln -sfn <leaf> <link>`: the link is the soname alias beside a shared library.
            if (post.Size() >= 2 && (post[0].View().EndsWith("/ln") || post[0].View() == StringView("ln")))
            {
                add(post[post.Size() - 1].View());
            }
        }
    }
}

// `vsebuild clean`: removes what a build of the tree made, for the flavors and targets asked, and keeps the tree's
// configuration. `--tests` also removes the test logs and scratch files, `--all-files` everything but the
// configuration.
int Clean(const Line& line)
{
    OpenedTree opened;
    if (const int status = OpenTree("clean", line, &opened); status != 0)
    {
        return status;
    }
    const bool dry_run = line.HasFlag("dry-run");
    const bool everything = line.HasFlag("all-files");
    vsebuild::CleanResult result;
    if (everything)
    {
        if (line.ArgCount() > 1 || line.OptionCount("flavor") > 0)
        {
            vse::out::PrintError("vsebuild clean: --all-files takes no target and no --flavor\n");
            return vsebuild::kExitUsage;
        }
        vsebuild::List<vsebuild::Text> keep;
        keep.Push(vsebuild::MakeText("vsebuild.conf"));
        keep.Push(vsebuild::MakeText("compile_commands.json"));
        if (!vsebuild::CleanEverything(opened.build_dir.View(), keep, dry_run, &result))
        {
            vse::out::PrintError("vsebuild clean: cannot read %s\n", opened.build_dir.CStr());
            return 2;
        }
    }
    else
    {
        vsebuild::PlanRequest request = RequestFor(opened);
        for (vse::usize i = 1; i < line.ArgCount(); ++i)
        {
            request.targets.Push(vsebuild::MakeText(line.Arg(i)));
        }
        if (line.OptionCount("flavor") > 0)
        {
            if (const int status = ParseFlavors("clean", line, opened, &request); status != 0)
            {
                return status;
            }
        }
        else
        {
            request.all_flavors = true;  // what the tree built, in every flavor
            for (const vsebuild::Flavor f : opened.tree.flavors)
            {
                request.flavors.Push(f);
            }
        }
        vsebuild::BuildPlan plan;
        vsebuild::Text error = vsebuild::MakeText("");
        if (!vsebuild::PlanBuild(opened.set, opened.tree, opened.probes, request, &plan, &error))
        {
            vse::out::PrintError("vsebuild clean: %s\n(a tree whose build files no longer scan is removed by hand)\n",
                                 error.CStr());
            return 2;
        }
        vsebuild::List<vsebuild::Text> candidates;
        CleanCandidates(plan, &candidates);
        if (!vsebuild::CleanFiles(opened.build_dir.View(), candidates, dry_run, &result))
        {
            vse::out::PrintError("vsebuild clean: cannot read %s\n", opened.build_dir.CStr());
            return 2;
        }
        if (!dry_run)
        {
            // The records of the commands whose outputs went: the next build runs them.
            vsebuild::PlanRequest full = RequestFor(opened);
            full.all_flavors = true;
            for (const vsebuild::Flavor f : opened.tree.flavors)
            {
                full.flavors.Push(f);
            }
            vsebuild::List<vsebuild::Text> known;
            vsebuild::KnownOutputs(opened.set, opened.tree, full, &known);
            vse::HashMap<vsebuild::Text, bool, vse::HeapAllocator> cleaned(vse::HeapAllocator::Default());
            for (vse::usize i = 0; i < plan.graph.Size(); ++i)
            {
                bool inside = true;  // a step that writes into the source tree keeps its record: its file stays
                for (const vsebuild::Text& o : plan.graph.Node(i).outputs)
                {
                    inside = inside && o.View().StartsWith(opened.build_dir.View());
                }
                if (!plan.graph.IsGroup(i) && plan.graph.Node(i).outputs.Size() > 0 && inside)
                {
                    cleaned.Insert(vsebuild::MakeText(plan.graph.Node(i).outputs[0].View()), true);
                }
            }
            vse::HashMap<vsebuild::Text, bool, vse::HeapAllocator> keep(vse::HeapAllocator::Default());
            for (const vsebuild::Text& k : known)
            {
                if (cleaned.Find(k) == nullptr)
                {
                    keep.Insert(vsebuild::MakeText(k.View()), true);
                }
            }
            vsebuild::BuildState state;
            vsebuild::Text note = vsebuild::MakeText("");
            if (!state.Open(vsebuild::JoinPath(opened.build_dir, ".vsebuild").View(), vsebuild::kToolVersion, &note,
                            &error))
            {
                vse::out::PrintError("vsebuild clean: %s\n", error.CStr());
                return 2;
            }
            state.Retain(keep);
            if (!state.Compact(&error))
            {
                vse::out::PrintError("vsebuild clean: %s\n", error.CStr());
                return 2;
            }
        }
    }
    if (line.HasFlag("tests") && !everything)
    {
        vsebuild::List<vsebuild::Text> scratch;
        scratch.Push(vsebuild::JoinPath(opened.build_dir, "Testing"));
        scratch.Push(vsebuild::JoinPath(opened.build_dir, "test-tmp"));
        vsebuild::CleanFiles(opened.build_dir.View(), scratch, dry_run, &result);
    }
    for (const vsebuild::Text& path : result.removed)
    {
        if (dry_run)
        {
            vse::out::Print("%s\n", path.CStr());
        }
    }
    for (const vsebuild::Text& f : result.failed)
    {
        vse::out::PrintError("vsebuild clean: %s\n", f.CStr());
    }
    if (result.outside.Size() > 0)
    {
        vse::out::Print("vsebuild clean: %zu files the build writes outside the tree were left alone\n",
                        static_cast<vse::usize>(result.outside.Size()));
    }
    if (result.files == 0 && result.failed.Size() == 0)
    {
        vse::out::Print("vsebuild clean: nothing to clean\n");
    }
    else
    {
        vse::out::Print("vsebuild clean: %s %zu files (%zu MB)\n", dry_run ? "would remove" : "removed",
                        static_cast<vse::usize>(result.files), static_cast<vse::usize>(result.bytes / (1024 * 1024)));
    }
    return result.failed.Size() == 0 ? vsebuild::kExitOk : 1;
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

// Whether the change to a path only added lines: from git, or from the file `--additive-from-file` names.
struct AdditionsSource
{
    const vsebuild::GitCheckout* git = nullptr;
    vsebuild::Text base = vsebuild::MakeText("");
    bool from_file = false;
    vsebuild::List<vsebuild::Text> additive;
};

bool PathOnlyAdded(void* user, StringView path)
{
    const AdditionsSource* source = static_cast<const AdditionsSource*>(user);
    if (source->from_file)
    {
        for (const vsebuild::Text& a : source->additive)
        {
            if (a.View() == path)
            {
                return true;
            }
        }
        return false;
    }
    return vsebuild::OnlyAddedLines(*source->git, source->base.View(), path);
}

// The lines of a file that are not blank.
void NonBlankLines(StringView text, vsebuild::List<vsebuild::Text>* out)
{
    vse::usize start = 0;
    while (start < text.Length())
    {
        vse::usize end = start;
        while (end < text.Length() && text[end] != '\n')
        {
            ++end;
        }
        StringView l = text.Substring(start, end - start);
        while (l.Length() > 0 && (l[l.Length() - 1] == '\r' || l[l.Length() - 1] == ' '))
        {
            l = l.Substring(0, l.Length() - 1);
        }
        if (l.Length() > 0)
        {
            out->Push(vsebuild::MakeText(l));
        }
        start = end + 1;
    }
}

// What `test` selects with.
struct TestSelection
{
    vsebuild::SelectMode mode = vsebuild::SelectMode::Current;
    vse::u32 phase_arg = 0;
    vsebuild::Choice display = vsebuild::Choice::Auto;
    vsebuild::Choice crashes = vsebuild::Choice::Auto;
    vsebuild::Choice soak = vsebuild::Choice::Auto;
    vsebuild::List<vsebuild::Text> targets;
};

// Reads the options that choose the tests (the phase, --current, --affected, --all and the kinds left in or out).
int ParseSelection(const Line& line, TestSelection* out)
{
    int modes = 0;
    for (const char* name : {"current", "affected", "all"})
    {
        modes += line.HasFlag(name) ? 1 : 0;
    }
    vse::usize first_target = 1;
    if (line.HasFlag("start-day") && line.ArgCount() > 1)
    {
        first_target = 2;  // the commit the day starts from
    }
    for (vse::usize i = first_target; i < line.ArgCount(); ++i)
    {
        const StringView arg = line.Arg(i);
        bool digits = arg.Length() > 0;
        for (vse::usize c = 0; c < arg.Length(); ++c)
        {
            digits = digits && arg[c] >= '0' && arg[c] <= '9';
        }
        if (digits)
        {
            ++modes;
            out->mode = vsebuild::SelectMode::Phase;
            vse::usize value = 0;
            if (!ParseCount(arg, &value))
            {
                vse::out::PrintError("vsebuild test: '%.*s' is not a phase number\n", static_cast<int>(arg.Length()),
                                     arg.Data());
                return vsebuild::kExitUsage;
            }
            out->phase_arg = static_cast<vse::u32>(value);
        }
        else
        {
            out->targets.Push(vsebuild::MakeText(arg));
        }
    }
    if (modes > 1)
    {
        vse::out::PrintError("vsebuild test: give one of a phase number, --current, --affected and --all\n");
        return vsebuild::kExitUsage;
    }
    if (line.HasFlag("affected"))
    {
        out->mode = vsebuild::SelectMode::Affected;
    }
    else if (line.HasFlag("all"))
    {
        out->mode = vsebuild::SelectMode::All;
    }
    if (line.HasFlag("display") && line.HasFlag("no-display"))
    {
        vse::out::PrintError("vsebuild test: --display and --no-display exclude each other\n");
        return vsebuild::kExitUsage;
    }
    out->display = line.HasFlag("display")      ? vsebuild::Choice::Yes
                   : line.HasFlag("no-display") ? vsebuild::Choice::No
                                                : vsebuild::Choice::Auto;
    out->crashes = line.HasFlag("crashes") ? vsebuild::Choice::Yes : vsebuild::Choice::Auto;
    out->soak = line.HasFlag("soak") ? vsebuild::Choice::Yes : vsebuild::Choice::Auto;
    return 0;
}

// `test --start-day [REF]`: records the commit the day starts from, for --affected.
int RecordStart(const Line& line)
{
    StringView root_text;
    line.TryGetOption("root", root_text);
    vse::io::Path root;
    if (!ParseRoot(root_text, &root))
    {
        vse::out::PrintError("vsebuild test: --root is not a path\n");
        return vsebuild::kExitUsage;
    }
    vsebuild::GitCheckout git;
    git.root = vsebuild::NormalizePath(root.View());
    StringView repo;
    if (line.TryGetOption("repo-root", repo))
    {
        git.root = vsebuild::MakeText(repo);
    }
    git.scratch_dir = vsebuild::JoinPath(vsebuild::NormalizePath(root.View()), "build/.vsebuild-git");
    vsebuild::Text commit = vsebuild::MakeText("");
    vsebuild::Text subject = vsebuild::MakeText("");
    vsebuild::Text record = vsebuild::MakeText("");
    vsebuild::Text error = vsebuild::MakeText("");
    if (!vsebuild::RecordDayStart(git, line.ArgCount() > 1 ? line.Arg(1) : StringView(""), &commit, &subject, &record,
                                  &error))
    {
        vse::out::PrintError("vsebuild test: %s\n", error.CStr());
        return 2;
    }
    vse::out::Print("test-phase: the day starts at %.12s (%s); --affected compares with it (recorded in %s)\n",
                    commit.CStr(), subject.CStr(), record.CStr());
    return vsebuild::kExitOk;
}

// Prints the tests that ran over 30 s (60 s for a sanitizer's) without the `soak` label.
void PrintLongTestWarning(const vsebuild::List<vsebuild::TestItem>& tests, const vsebuild::List<vse::usize>& selected,
                          const vsebuild::List<vsebuild::TestResult>& results)
{
    vsebuild::List<vse::usize> slow;
    for (vse::usize p = 0; p < results.Size(); ++p)
    {
        const vsebuild::TestItem& t = tests[selected[p]];
        bool soak = false;
        for (const vsebuild::Text& l : t.labels)
        {
            soak = soak || l.View() == "soak";
        }
        const vse::u64 limit = t.flavor == vsebuild::Flavor::Plain ? 30ull : 60ull;
        if (!soak && results[p].nanoseconds > limit * 1000000000ull)
        {
            slow.Push(p);
        }
    }
    if (slow.Size() == 0)
    {
        return;
    }
    vse::Sort(vse::Span<vse::usize>(slow.Data(), slow.Size()), [&results](const vse::usize a, const vse::usize b)
              { return results[a].nanoseconds > results[b].nanoseconds; });
    vse::out::Print(
        "test-phase: WARNING: these tests ran over 30 s (60 s for a sanitizer test) without the soak label; "
        "give each a short form or the label (docs/guide/building-and-testing.md, \"Long tests\"):\n");
    for (const vse::usize p : slow)
    {
        vse::out::Print("%8.1f s  %s\n", static_cast<double>(results[p].nanoseconds) / 1e9,
                        tests[selected[p]].name.CStr());
    }
}

// `test [phase|target...]`: chooses the tests as scripts/test-phase.sh does (the current phase by default, one phase,
// `--affected` or `--all`), builds the test executables (those named, with --flavor the flavors asked), lists their
// cases the way ctest would and runs them, each in its own process. --list stops after the listing: one line per test,
// its name and its labels, tab-separated; --dry-run says what would be built and run.
int Test(const Line& line)
{
    const vse::u64 started = vse::os::MonotonicTimeNanos();
    if (line.HasFlag("start-day"))
    {
        return RecordStart(line);
    }
    TestSelection choice;
    if (const int status = ParseSelection(line, &choice); status != 0)
    {
        return status;
    }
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
    vsebuild::Regex name_exclude;
    bool has_name_exclude = false;
    vsebuild::Regex name_include;
    bool has_name_include = false;
    if (!CompileFilter(line, "label", "-L", &include, &has_include) ||
        !CompileFilter(line, "label-exclude", nullptr, &exclude, &has_exclude) ||
        !CompileFilter(line, "name-exclude", nullptr, &name_exclude, &has_name_exclude) ||
        !CompileFilter(line, "name", "-R", &name_include, &has_name_include))
    {
        return vsebuild::kExitUsage;
    }
    OpenedTree opened;
    if (const int status = OpenTree("test", line, &opened); status != 0)
    {
        return status;
    }
    vsebuild::PlanRequest request = RequestFor(opened);
    request.targets.Clear();
    for (const vsebuild::Text& t : choice.targets)
    {
        request.targets.Push(vsebuild::MakeText(t.View()));
    }
    if (const int status = ParseFlavors("test", line, opened, &request); status != 0)
    {
        return status;
    }
    vsebuild::Text error = vsebuild::MakeText("");
    auto read_text = [&opened](const char* option_path, const Line& l, const char* fallback, vsebuild::Text* out)
    {
        StringView given;
        const vsebuild::Text path = l.TryGetOption(option_path, given) ? vsebuild::MakeText(given)
                                                                       : vsebuild::JoinPath(opened.root_text, fallback);
        return vsebuild::ReadWholeFile(path, out);
    };

    // The phases.
    vsebuild::Text phases_text = vsebuild::MakeText("");
    vsebuild::PhaseMap phases;
    const vsebuild::Text phases_path = vsebuild::JoinPath(opened.root_text, "tests/phases.txt");
    if (!vsebuild::ReadWholeFile(phases_path, &phases_text) || !phases.Parse(phases_text.View(), &error))
    {
        vse::out::PrintError("vsebuild test: tests/phases.txt: %s\n",
                             error.Length() > 0 ? error.CStr() : "cannot be read");
        return 2;
    }
    vsebuild::List<vse::u32> known;
    vsebuild::KnownPhases(phases_text.View(), &known);
    vsebuild::SelectionInput input;
    input.mode = choice.mode;
    input.phase_arg = choice.phase_arg;
    input.known = &known;
    vsebuild::Text current_text = vsebuild::MakeText("");
    if (choice.mode == vsebuild::SelectMode::Current || choice.mode == vsebuild::SelectMode::Affected)
    {
        if (!read_text("current-phase-file", line, "CURRENT_PHASE", &current_text))
        {
            vse::out::PrintError("vsebuild test: CURRENT_PHASE is missing; it holds the current phase\n");
            return 2;
        }
        if (!vsebuild::ParsePhaseNumber(current_text.View(), &input.current_phase, &error))
        {
            vse::out::PrintError("vsebuild test: %s\n", error.CStr());
            return 2;
        }
    }
    vsebuild::TestModuleMap modules;
    vsebuild::GitCheckout git;
    git.root = vsebuild::MakeText(opened.root_text);
    StringView repo;
    if (line.TryGetOption("repo-root", repo))
    {
        git.root = vsebuild::MakeText(repo);
    }
    git.scratch_dir = vsebuild::JoinPath(opened.build_dir, "Testing/Temporary");
    AdditionsSource additions;
    additions.git = &git;
    if (choice.mode == vsebuild::SelectMode::Affected)
    {
        vsebuild::Text map_text = vsebuild::MakeText("");
        if (!vsebuild::ReadWholeFile(vsebuild::JoinPath(opened.root_text, "tests/module_map.txt").View(), &map_text) ||
            !modules.Parse(map_text.View(), &error))
        {
            vse::out::PrintError("vsebuild test: tests/module_map.txt: %s\n",
                                 error.Length() > 0 ? error.CStr() : "cannot be read");
            return 2;
        }
        input.modules = &modules;
        StringView diff_file;
        if (line.TryGetOption("diff-from-file", diff_file))
        {
            vsebuild::Text diff = vsebuild::MakeText("");
            if (!vsebuild::ReadWholeFile(diff_file, &diff))
            {
                vse::out::PrintError("vsebuild test: no such file: %.*s\n", static_cast<int>(diff_file.Length()),
                                     diff_file.Data());
                return 2;
            }
            NonBlankLines(diff.View(), &input.changed);
            StringView additive_file;
            if (line.TryGetOption("additive-from-file", additive_file))
            {
                vsebuild::Text additive = vsebuild::MakeText("");
                vsebuild::ReadWholeFile(additive_file, &additive);
                NonBlankLines(additive.View(), &additions.additive);
            }
            additions.from_file = true;
        }
        else
        {
            vsebuild::DiffBase base;
            StringView since;
            line.TryGetOption("since", since);
            vsebuild::ChooseDiffBase(git, since, &base);
            if (base.note.Length() > 0)
            {
                vse::out::Print("test-phase: %s\n", base.note.CStr());
            }
            vse::out::Print("test-phase: --affected compares with %.12s: %s\n", base.commit.CStr(), base.why.CStr());
            if (!vsebuild::ChangedPaths(git, base.commit.View(), &input.changed))
            {
                vse::out::PrintError("vsebuild test: git could not list the changed paths\n");
                return 2;
            }
            additions.base = vsebuild::MakeText(base.commit.View());
        }
        input.only_additions = &PathOnlyAdded;
        input.user = &additions;
    }
    vsebuild::SelectionOutput selection;
    if (!vsebuild::SelectPhases(input, &selection, &error))
    {
        vse::out::PrintError("test-phase: %s\n", error.CStr());
        return 2;
    }
    if (selection.unmapped.Size() > 0)
    {
        vsebuild::Text names = vsebuild::MakeText("");
        for (const vsebuild::Text& u : selection.unmapped)
        {
            names.Append(' ');
            names.Append(u.View());
        }
        vse::out::PrintError(
            "test-phase: these changed paths are in no line of tests/module_map.txt, so --affected cannot tell which "
            "phases they touch (nothing was built or run; it does not guess by running everything):%s\nadd a line for "
            "each (the path, then the phases whose tests exercise it, as the other lines do), or use --all if you mean "
            "the full suite\n",
            names.CStr());
        return 2;
    }
    const vsebuild::KindChoice kinds = vsebuild::ChooseKinds(choice.mode, selection, choice.display, choice.crashes,
                                                             choice.soak);
    if (selection.full && choice.mode == vsebuild::SelectMode::Affected)
    {
        vsebuild::Text names = vsebuild::MakeText("");
        for (const vsebuild::Text& r : selection.reasons)
        {
            names.Append(' ');
            names.Append(r.View());
        }
        vse::out::Print("test-phase: running everything because of:%s (the build starts now; --dry-run prints this "
                        "without building)\n",
                        names.CStr());
    }

    if (!line.HasFlag("no-build") && !line.HasFlag("list") && !line.HasFlag("dry-run"))
    {
        exec.stop = vsebuild::InstallInterruptHandlers();
        if (const int status = BuildTree("test", line, opened, request, exec); status != 0)
        {
            return status;
        }
    }
    if (!line.HasFlag("list") && !line.HasFlag("dry-run") &&
        (opened.tree.choices.compile_only || !opened.tree.toolchain.can_run))
    {
        // An arm64 tree on an Intel Mac, or one configured `--compile-only`: everything was built, and the programs
        // cannot run here.
        vse::out::Print("vsebuild test: ran 0 tests: this tree is compile-only (the host cannot run what it builds, or "
                        "--compile-only), so it was built and nothing ran\n");
        return 0;
    }
    vsebuild::CompileFailTests(opened.tree, request, &opened.set);
    if (!vsebuild::ExpandPlanArguments(opened.tree, opened.probes, request, &opened.set, &error))
    {
        vse::out::PrintError("vsebuild test: %s\n", error.CStr());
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
    catalog_request.build_type = vsebuild::MakeText(vsebuild::BuildTypeName(opened.tree.choices.build_type));
    catalog_request.c_compiler = vsebuild::MakeText(opened.tree.toolchain.cc.View());
    catalog_request.shared = opened.tree.choices.shared;
    catalog_request.cxx_compiler = vsebuild::MakeText(opened.tree.toolchain.cxx.View());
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

    // The side phases (SIDE_PHASES) that have tests in this run are added to an --affected run.
    auto matches_kinds = [&](const vsebuild::TestItem& t, vsebuild::Regex* kinds_re, bool has_kinds)
    {
        return (!has_name_exclude || !name_exclude.Search(t.name.View())) &&
               (!has_name_include || name_include.Search(t.name.View())) &&
               vsebuild::LabelsSelected(t.labels, nullptr, has_kinds ? kinds_re : nullptr) &&
               vsebuild::LabelsSelected(t.labels, has_include ? &include : nullptr, has_exclude ? &exclude : nullptr);
    };
    vsebuild::Regex kinds_re;
    const vsebuild::Text kinds_pattern = vsebuild::ExcludedKindsPattern(kinds);
    const bool has_kinds = kinds_pattern.Length() > 0;
    if (has_kinds && !kinds_re.Compile(kinds_pattern.View(), &error))
    {
        vse::out::PrintError("vsebuild test: %s\n", error.CStr());
        return 2;
    }
    vsebuild::List<vse::u32> side_added;
    if (choice.mode == vsebuild::SelectMode::Affected && !selection.full)
    {
        vsebuild::Text side_text = vsebuild::MakeText("");
        vsebuild::List<vse::u32> side;
        StringView side_given;
        const vsebuild::Text side_path = line.TryGetOption("side-phases-file", side_given)
                                             ? vsebuild::MakeText(side_given)
                                             : vsebuild::JoinPath(opened.root_text, "SIDE_PHASES");
        if (vsebuild::ReadWholeFile(side_path, &side_text) &&
            !vsebuild::ParsePhaseList(side_text.View(), &side, &error))
        {
            vse::out::PrintError("test-phase: %s\n", error.CStr());
            return 2;
        }
        for (const vse::u32 p : side)
        {
            bool present = false;
            for (const vse::u32 q : selection.phases)
            {
                present = present || q == p;
            }
            if (present)
            {
                continue;
            }
            const vsebuild::Text label = vsebuild::Concat({"phase", vsebuild::DecimalText(p).View()});
            bool any = false;
            for (const vsebuild::TestItem& t : catalog.tests)
            {
                bool has_label = false;
                for (const vsebuild::Text& l : t.labels)
                {
                    has_label = has_label || l.View() == label.View();
                }
                any = any || (has_label && matches_kinds(t, &kinds_re, has_kinds));
            }
            if (any)
            {
                side_added.Push(p);
                selection.phases.Push(p);
            }
        }
        vse::Sort(vse::Span<vse::u32>(selection.phases.Data(), selection.phases.Size()),
                  [](const vse::u32 a, const vse::u32 b) { return a < b; });
    }
    vsebuild::Regex phase_re;
    bool has_phase_re = false;
    if (!selection.full)
    {
        vsebuild::Text pattern = vsebuild::MakeText("");
        for (const vse::u32 p : selection.phases)
        {
            pattern.Append(pattern.Length() > 0 ? "|" : "");
            pattern.Append(vsebuild::Concat({"phase", vsebuild::DecimalText(p).View()}).View());
        }
        has_phase_re = true;
        if (!phase_re.Compile(vsebuild::Concat({"^(", pattern.View(), ")$"}).View(), &error))
        {
            vse::out::PrintError("vsebuild test: %s\n", error.CStr());
            return 2;
        }
    }
    vse::usize timeout_cap = 0;
    if (line.TryGetOption("timeout", value) &&
        (!ParseCount(value, &timeout_cap) || timeout_cap == 0 || timeout_cap > vse::Limits<vse::u32>::Max()))
    {
        vse::out::PrintError("vsebuild test: --timeout takes a number of seconds from 1 to %u\n",
                             static_cast<unsigned>(vse::Limits<vse::u32>::Max()));
        return vsebuild::kExitUsage;
    }
    if (timeout_cap > 0)
    {
        // No test runs longer than the cap, whatever its own timeout says (a test that needs more shows up as a
        // timeout).
        for (vsebuild::TestItem& t : catalog.tests)
        {
            if (t.timeout_seconds == 0 || t.timeout_seconds > timeout_cap)
            {
                t.timeout_seconds = static_cast<vse::u32>(timeout_cap);
            }
        }
    }
    vsebuild::List<vse::usize> selected;
    for (vse::usize i = 0; i < catalog.tests.Size(); ++i)
    {
        const vsebuild::TestItem& t = catalog.tests[i];
        if (vsebuild::LabelsSelected(t.labels, has_phase_re ? &phase_re : nullptr, nullptr) &&
            matches_kinds(t, &kinds_re, has_kinds))
        {
            selected.Push(i);
        }
    }
    StringView flavor_word = "plain";
    line.TryGetOption("flavor", flavor_word);
    const vsebuild::Text summary = vsebuild::SummaryText(selection, side_added, flavor_word, kinds);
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
    if (selected.Size() == 0)
    {
        vse::out::PrintError("test-phase: the selection (%s) contains no tests; nothing ran (a phase has none until "
                             "its first test file is in tests/phases.txt; --affected adds the touched modules' "
                             "phases)\n",
                             summary.CStr());
        return 1;
    }
    if (line.HasFlag("dry-run"))
    {
        vse::out::Print("would build: vsebuild build --flavor %.*s\n", static_cast<int>(flavor_word.Length()),
                        flavor_word.Data());
        vse::out::Print("would run %zu of %zu tests (%s)\n", static_cast<vse::usize>(selected.Size()),
                        static_cast<vse::usize>(catalog.tests.Size()), summary.CStr());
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
    PrintLongTestWarning(catalog.tests, selected, results);
    const vsebuild::Summary result_summary = vsebuild::Summarize(results);
    const bool succeeded = result_summary.not_run == 0 && result_summary.Succeeded();
    const vse::u64 seconds = (vse::os::MonotonicTimeNanos() - started) / 1000000000ull;
    // A full run in every flavor with nothing left out records how long it took.
    const vsebuild::Text last_path = vsebuild::JoinPath(opened.build_dir, ".last-full-run");
    vsebuild::Text last = vsebuild::MakeText("");
    const bool whole_tree = request.targets.Size() == 0;  // naming executables is a partial run, whatever it selects
    if (choice.mode == vsebuild::SelectMode::All && flavor_word == StringView("all") && whole_tree &&
        selected.Size() == catalog.tests.Size() && succeeded)
    {
        const vsebuild::Text seconds_text = vsebuild::Concat({vsebuild::DecimalText(seconds).View(), "\n"});
        vsebuild::WriteFileReplacing(last_path, seconds_text.View());
    }
    else
    {
        vsebuild::Text previous = vsebuild::MakeText("");
        if (vsebuild::ReadWholeFile(last_path, &previous))
        {
            vse::usize n = previous.Length();
            while (n > 0 && (previous.View()[n - 1] == '\n' || previous.View()[n - 1] == '\r'))
            {
                --n;
            }
            last = vsebuild::Concat({"; the last full run took ", previous.View().Substring(0, n), " s"});
        }
    }
    if (selected.Size() < catalog.tests.Size() || !whole_tree)
    {
        vse::out::Print("test-phase: NOT the full suite: %zu tests were left out. Closing a phase needs: vsebuild test "
                        "--all --flavor all\n",
                        static_cast<vse::usize>(catalog.tests.Size() - selected.Size()));
    }
    vse::out::Print("ran %zu of %zu tests (%s) in %llu s%s\n", static_cast<vse::usize>(selected.Size()),
                    static_cast<vse::usize>(catalog.tests.Size()), summary.CStr(),
                    static_cast<unsigned long long>(seconds), last.CStr());
    if (result_summary.not_run > 0)
    {
        return 130;
    }
    return result_summary.Succeeded() ? vsebuild::kExitOk : 1;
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
    if (!line.TryGetOption("differences", given))
    {
        // The intended differences of the tree's platform follow the shared ones: Windows reads
        // cmake_differences_windows.txt (then the compiler's: `..._windows_msvc.txt` or `..._windows_clang_cl.txt`: a
        // line about cl's spelling, or about the asan flavor the clang-cl tree does not build, would be stale in the
        // other tree); Linux and macOS read cmake_differences_posix.txt, then their own (`..._linux.txt`,
        // `..._macos.txt`, `..._macos_arm64.txt` for the processor whose JIT is off by default, `..._macos_x86_64.txt`
        // for the other, and `..._macos_rosetta.txt` for an x86-64 tree on an Apple silicon Mac). A tree with the
        // Vulkan backend reads `..._vulkan.txt`, one without LuaJIT's JIT `..._nojit.txt`: every line of every file
        // read must match something, so a line of another case is never here.
        const vsebuild::Platform platform = opened.tree.toolchain.platform;
        const bool windows = platform == vsebuild::Platform::Windows;
        const bool macos = platform == vsebuild::Platform::Macos;
        const bool clang_cl = opened.tree.toolchain.family == vsebuild::CompilerFamily::ClangCl;
        const bool arm64 = opened.tree.toolchain.arch == vsebuild::Arch::Arm64;
        vsebuild::List<const char*> files;
        if (windows)
        {
            files.Push("tools/vsebuild/cmake_differences_windows.txt");
            files.Push(clang_cl ? "tools/vsebuild/cmake_differences_windows_clang_cl.txt"
                                : "tools/vsebuild/cmake_differences_windows_msvc.txt");
        }
        else
        {
            files.Push("tools/vsebuild/cmake_differences_posix.txt");
            files.Push(macos ? "tools/vsebuild/cmake_differences_macos.txt"
                             : "tools/vsebuild/cmake_differences_linux.txt");
            if (macos && arm64)
            {
                files.Push("tools/vsebuild/cmake_differences_macos_arm64.txt");
            }
            if (macos && !arm64)
            {
                files.Push("tools/vsebuild/cmake_differences_macos_x86_64.txt");
            }
            if (macos && !arm64 && host.HostRunsArm64())
            {
                files.Push(
                    "tools/vsebuild/cmake_differences_macos_rosetta.txt");  // an x86-64 tree on an Apple silicon Mac
            }
        }
        if (opened.tree.have_vulkan)
        {
            files.Push("tools/vsebuild/cmake_differences_vulkan.txt");
        }
        if (!opened.tree.choices.jit)
        {
            files.Push("tools/vsebuild/cmake_differences_nojit.txt");
        }
        for (const char* file : files)
        {
            if (file[0] == '\0')
            {
                continue;
            }
            const vsebuild::Text path = vsebuild::JoinPath(opened.root_text, file);
            vsebuild::Text more = vsebuild::MakeText("");
            if (!host.ReadTextFile(path, &more))
            {
                vse::out::PrintError("vsebuild compare-cmake: cannot read %s\n", path.CStr());
                return 2;
            }
            differences_text.Append("\n");
            differences_text.Append(more);
        }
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
    if (const int status = ScanFor("configure", opened.root, opened.tree.toolchain.platform, &opened.set,
                                   ScanArch(opened.tree.toolchain.arch));
        status != 0)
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
    if (command == vsebuild::Command::Test && option == StringView("dry-run"))
    {
        return true;  // what would be built and run
    }
    if (command == vsebuild::Command::Test && option == StringView("plan-digest"))
    {
        return false;  // it would print the build's plan and then run tests
    }
    if (command == vsebuild::Command::Clean)
    {
        for (const vse::os::CommandLineOption& o : kCleanOptions)
        {
            if (option == StringView(o.name))
            {
                return true;
            }
        }
        return option == StringView("root") || option == StringView("build-dir") || option == StringView("config") ||
               option == StringView("flavor") || option == StringView("dry-run");
    }
    if (command == vsebuild::Command::Build || command == vsebuild::Command::Compdb ||
        command == vsebuild::Command::CompareCmake || command == vsebuild::Command::Test ||
        command == vsebuild::Command::Install || command == vsebuild::Command::Vscode)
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
    for (const vse::os::CommandLineOption& o : kCleanOptions)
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
    if (command == vsebuild::Command::Clean)
    {
        return Clean(line);
    }
    if (command == vsebuild::Command::Install)
    {
        return Install(line);
    }
    if (command == vsebuild::Command::Vscode)
    {
        return Vscode(line);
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
