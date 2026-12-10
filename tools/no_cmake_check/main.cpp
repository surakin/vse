// no_cmake_check: the repository holds no file of CMake's (the build is vsebuild's, tools/vsebuild).
//
//   no_cmake_check --root <tree>
//
// Fails on a `CMakeLists.txt`, a `CMakePresets.json` or a `*.cmake` anywhere under the tree, third-party code included.
// Build trees (`build/`), version control's directory, the planted files of this gate's own tests and `VULKAN_SDK/`
// (CI unpacks the SDK, which has CMake files of its own, into the checkout) are not walked.
// `vsebuild install` writes `EngineConfig.cmake` for hosts that use CMake into an install prefix, never into the tree.
//
// Exit status: 0 clean; 1 problems; 2 the tree could not be read; 64 wrong arguments.
#include "gate_support.h"

#include "io/directory.h"
#include "log/output.h"

namespace
{

using gates::StringView;
using gates::Text;

struct Found
{
    StringView root;
    vsebuild::List<Text> files;
    bool unreadable = false;
};

vse::io::WalkAction Visit(void* user, const vse::io::WalkEntry& entry)
{
    Found& found = *static_cast<Found*>(user);
    if (!entry.error.Ok())
    {
        found.unreadable = true;
        return vse::io::WalkAction::Stop;
    }
    StringView relative = entry.path.View().Substring(found.root.Length());
    while (relative.Length() > 0 && (relative[0] == '/' || relative[0] == '\\'))
    {
        relative = relative.Substring(1);
    }
    if (entry.type == vse::io::FileType::Directory)
    {
        const bool skipped = (entry.depth == 1 && (entry.name == "build" || entry.name == ".git" ||
                                                   entry.name == "claude-memory" || entry.name == "VULKAN_SDK")) ||
                             (entry.name == "fixtures" && relative.StartsWith("tools/no_cmake_check"));
        return skipped ? vse::io::WalkAction::SkipSubtree : vse::io::WalkAction::Continue;
    }
    if (entry.name == "CMakeLists.txt" || entry.name == "CMakePresets.json" || entry.name.EndsWith(".cmake"))
    {
        found.files.Push(vsebuild::MakeText(relative));
    }
    return vse::io::WalkAction::Continue;
}

}  // namespace

int main(int argc, char** argv)
{
    gates::GateArguments args;
    int status = 0;
    if (!gates::ParseGateArguments("no_cmake_check", argc, argv, &args, &status))
    {
        return status;
    }
    Found found;
    found.root = args.root.View();
    const vse::io::Status walked = vse::io::WalkDirectory(args.root, vse::io::WalkOptions(), &Visit, &found);
    if (!walked.Ok() || found.unreadable)
    {
        vse::out::PrintError("no_cmake_check: cannot read the tree under %s\n", args.root_text.CStr());
        return 2;
    }
    gates::SortPaths(&found.files);
    gates::Report report;
    for (const Text& file : found.files)
    {
        report.Problem(vsebuild::Concat({file.View(), ": a CMake file; the build is vsebuild's (build.conf)"}).View());
    }
    if (report.Count() > 0)
    {
        vse::out::PrintError("no_cmake_check: %zu problem(s)\n", report.Count());
        return 1;
    }
    vse::out::Print("no_cmake_check: no CMake file in the tree\n");
    return 0;
}
