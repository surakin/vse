// cross_syntax_check: syntax-checks the backend-neutral headers for another operating system with clang's
// -fsyntax-only, using the small standard header stand-ins of tests/debug/cross_syntax/shim, so a POSIX-only or
// Linux-only name that leaks into a neutral interface shows up long before a port builds. A C++ program since Phase 29
// Day 530 (it was five CMake scripts, one per kind, run with cmake -P; the two gave the same report before the scripts
// were deleted).
//
//   cross_syntax_check --kind debug|io|rhi|settings|types --triple <triple> --root <tree>
//
// Prints "SKIP: clang++ not found" and exits 0 where there is no clang++. Exit status: 0 clean or skipped; 1 a file
// does not compile; 64 wrong arguments.
#include "tool_test.h"

#include "log/output.h"
#include "os/command_line.h"

namespace
{

using gates::List;
using gates::StringView;
using gates::Text;
using vse::usize;

struct Kind
{
    const char* name;
    const char* what;     // "the neutral file-layer headers"
    const char* single;   // the one translation unit, relative to the tree; null for a list
    bool engine_include;  // -I<root>/engine as well
};

const Kind kKinds[] = {
    {"debug", nullptr, nullptr, false},
    {"io", "the neutral file-layer headers", "tests/io/cross_syntax/neutral_io_headers.cpp", true},
    {"rhi", "the neutral RHI headers", "tests/rhi/cross_syntax/neutral_rhi_headers.cpp", true},
    {"settings", "the neutral settings headers", "tests/settings/cross_syntax/neutral_settings_headers.cpp", true},
    {"types", "the neutral type vocabulary headers", "tests/types/cross_syntax/neutral_type_headers.cpp", true},
};

// The translation units of the debug facility: the headers' unit and the files that must stay neutral.
const char* const kDebugSources[] = {
    "tests/debug/cross_syntax/neutral_headers.cpp", "engine/foundation/debug/crash_report.cpp",
    "engine/foundation/debug/thread_info.cpp",      "engine/foundation/debug/crash_reason.cpp",
    "engine/foundation/debug/crash_state.cpp",      "engine/foundation/debug/crash_context.cpp",
    "engine/foundation/debug/program_setup.cpp",    "engine/foundation/debug/death_test.cpp"};

// Runs clang++ on one file; the output is empty when it compiled.
gates::ToolRun Compile(StringView triple, StringView root, const Kind& kind, StringView source)
{
    List<Text> args;
    args.Push(vsebuild::Concat({"--target=", triple}));
    for (const char* a : {"-std=c++20", "-fsyntax-only", "-ffreestanding", "-fno-exceptions", "-fno-rtti",
                          "-nostdinc++", "-nostdlibinc", "-isystem"})
    {
        args.Push(vsebuild::MakeText(a));
    }
    args.Push(vsebuild::Concat({root, "/tests/debug/cross_syntax/shim"}));
    args.Push(vsebuild::Concat({"-I", root, "/engine/foundation"}));
    if (kind.engine_include)
    {
        args.Push(vsebuild::Concat({"-I", root, "/engine"}));
    }
    args.Push(vsebuild::MakeText(source));
    return gates::RunTool("clang++", args, true);
}

int Usage(StringView detail)
{
    vse::out::PrintError(
        "cross_syntax_check: %.*s\nusage: cross_syntax_check --kind debug|io|rhi|settings|types --triple <triple> --root "
        "<tree>\n",
        static_cast<int>(detail.Length()), detail.Data());
    return 64;
}

}  // namespace

int main(int argc, char** argv)
{
    static const vse::os::CommandLineOption options[] = {{"kind", true}, {"triple", true}, {"root", true}};
    const vse::os::CommandLine<vse::HeapAllocator> line(vse::HeapAllocator::Default(), argc, argv,
                                                        vse::Span<const vse::os::CommandLineOption>(options, 3));
    StringView kind_name;
    StringView triple;
    StringView root;
    if (!line.Ok() || line.ArgCount() != 0 || !line.TryGetOption("kind", kind_name) ||
        !line.TryGetOption("triple", triple) || !line.TryGetOption("root", root))
    {
        return Usage(line.Ok() ? StringView("--kind, --triple and --root are required, and nothing else")
                               : line.Error());
    }
    const Kind* kind = nullptr;
    for (const Kind& k : kKinds)
    {
        if (kind_name == k.name)
        {
            kind = &k;
        }
    }
    if (kind == nullptr)
    {
        return Usage("--kind is debug, io, rhi, settings or types");
    }
    List<Text> probe;
    probe.Push(vsebuild::MakeText("--version"));
    if (gates::RunTool("clang++", probe, true).code == -1)
    {
        vse::out::Print("SKIP: clang++ not found: the cross-target syntax check needs it\n");
        return 0;
    }
    List<Text> sources;
    if (kind->single != nullptr)
    {
        sources.Push(vsebuild::Concat({root, "/", kind->single}));
    }
    else
    {
        for (const char* s : kDebugSources)
        {
            sources.Push(vsebuild::Concat({root, "/", s}));
        }
    }
    usize failed = 0;
    for (const Text& source : sources)
    {
        const gates::ToolRun run = Compile(triple, root, *kind, source.View());
        if (run.code != 0)
        {
            if (kind->single != nullptr)
            {
                vse::out::PrintError("%.*s: %s do not compile:\n%s\n", static_cast<int>(triple.Length()), triple.Data(),
                                     kind->what, run.output.CStr());
                return 1;
            }
            vse::out::PrintError("%.*s: %s does not compile:\n%s\n", static_cast<int>(triple.Length()), triple.Data(),
                                 source.CStr(), run.output.CStr());
            ++failed;
        }
    }
    if (failed > 0)
    {
        vse::out::PrintError("cross-target syntax check for %.*s: %zu file(s) failed\n",
                             static_cast<int>(triple.Length()), triple.Data(), failed);
        return 1;
    }
    if (kind->single != nullptr)
    {
        vse::out::Print("%s compile for %.*s\n", kind->what, static_cast<int>(triple.Length()), triple.Data());
    }
    else
    {
        vse::out::Print("%zu file(s) compile for %.*s\n", sources.Size(), static_cast<int>(triple.Length()),
                        triple.Data());
    }
    return 0;
}
