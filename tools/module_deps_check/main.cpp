// module_deps_check: the module dependency gate (ARCHITECTURE.md). It reads the module map and the allow list and
// checks every include (and, while CMake exists, every target_link_libraries line) of the tree against the layers; the
// rules are in tools/vsebuild/graph/deps_check.h, shared with the build tool.
//
//   module_deps_check --root <tree> --modules <modules.txt> --allowlist <allowlist.txt> [--min-edges <n>]
//
// Output: `module_deps_check: <problem>` per problem, then `module_deps_check: <n> module edges from includes, <m>
// problem(s)`. Exit status: 0 no problem; 1 problems; 2 the check could not run (a file or directory cannot be read);
// 64 wrong arguments.
#include "graph/deps_check.h"
#include "graph/module_map.h"

#include "io/file.h"
#include "io/path.h"
#include "log/output.h"
#include "os/command_line.h"

namespace
{

using vse::HeapAllocator;
using vse::StringView;

int Usage(StringView detail)
{
    vse::out::PrintError("module_deps_check: %.*s\nusage: module_deps_check --root <tree> --modules <modules.txt> "
                         "--allowlist <allowlist.txt> [--min-edges <n>]\n",
                         static_cast<int>(detail.Length()), detail.Data());
    return 64;
}

bool ReadWhole(StringView path_text, vsebuild::List<vse::u8>* bytes)
{
    vse::io::Path path;
    return vse::io::Path::Parse(path_text, vse::io::NativePathStyle(), &path) &&
           vse::io::ReadFile(path, bytes, vse::u64{64} * 1024 * 1024).Ok();
}

}  // namespace

int main(int argc, char** argv)
{
    static const vse::os::CommandLineOption options[] = {
        {"root", true}, {"modules", true}, {"allowlist", true}, {"min-edges", true}};
    const vse::os::CommandLine<HeapAllocator> line(HeapAllocator::Default(), argc, argv,
                                                   vse::Span<const vse::os::CommandLineOption>(options, 4));
    if (!line.Ok())
    {
        return Usage(line.Error());
    }
    StringView root_text;
    StringView modules_path;
    StringView allowlist_path;
    if (line.ArgCount() != 0 || !line.TryGetOption("root", root_text) || !line.TryGetOption("modules", modules_path) ||
        !line.TryGetOption("allowlist", allowlist_path))
    {
        return Usage("--root, --modules and --allowlist are required, and nothing else");
    }
    vse::u64 min_edges = 0;
    StringView min_text;
    if (line.TryGetOption("min-edges", min_text))
    {
        vsebuild::Layer value = 0;
        if (!vsebuild::ParseLayer(min_text, &value) || value < 0)
        {
            return Usage("--min-edges takes a number");
        }
        min_edges = static_cast<vse::u64>(value);
    }

    vsebuild::List<vse::u8> map_bytes;
    vsebuild::List<vse::u8> allow_bytes;
    vse::io::Path root;
    if (!vse::io::Path::Parse(root_text, vse::io::NativePathStyle(), &root))
    {
        return Usage("--root is not a path");
    }
    if (!ReadWhole(modules_path, &map_bytes) || !ReadWhole(allowlist_path, &allow_bytes))
    {
        vse::out::PrintError("module_deps_check: cannot read the module map or the allow list\n");
        return 2;
    }
    vsebuild::ModuleMap map;
    map.Parse(StringView(reinterpret_cast<const char*>(map_bytes.Data()), map_bytes.Size()), "modules.txt");
    vsebuild::DepsReport report;
    vsebuild::Text error(HeapAllocator::Default());
    if (!vsebuild::RunDepsCheck(root, map,
                                StringView(reinterpret_cast<const char*>(allow_bytes.Data()), allow_bytes.Size()),
                                min_edges, &report, &error))
    {
        vse::out::PrintError("module_deps_check: %s\n", error.CStr());
        return 2;
    }
    for (const vsebuild::Text& problem : report.problems)
    {
        vse::out::Print("module_deps_check: %s\n", problem.CStr());
    }
    vse::out::Print("module_deps_check: %llu module edges from includes, %llu problem(s)\n",
                    static_cast<unsigned long long>(report.edge_total),
                    static_cast<unsigned long long>(report.problems.Size()));
    return report.problems.Size() == 0 ? 0 : 1;
}
