// crash_extract_check: runs crash_extract on the fixtures and checks exit status and output (Phase 29 Day 528; it was
// tool_test.cmake). crash_extract_check --fixtures <dir> --work <dir>
#include "build_paths.h"
#include "tool_test.h"

#include "cstr/format.h"
#include "log/output.h"
#include "os/command_line.h"

namespace
{

using gates::List;
using gates::StringView;
using gates::Text;

List<Text> Two(StringView a, StringView b = StringView())
{
    List<Text> args;
    args.Push(vsebuild::MakeText(a));
    if (b.Length() > 0)
    {
        args.Push(vsebuild::MakeText(b));
    }
    return args;
}

}  // namespace

int main(int argc, char** argv)
{
    static const vse::os::CommandLineOption options[] = {{"fixtures", true}, {"work", true}};
    const vse::os::CommandLine<vse::HeapAllocator> line(vse::HeapAllocator::Default(), argc, argv,
                                                        vse::Span<const vse::os::CommandLineOption>(options, 2));
    StringView fixtures;
    StringView work;
    if (!line.Ok() || !line.TryGetOption("fixtures", fixtures) || !line.TryGetOption("work", work))
    {
        vse::out::PrintError("usage: crash_extract_check --fixtures <dir> --work <dir>\n");
        return 64;
    }
    using namespace gates;
    const StringView tool = vse::build_paths::ENGINE_CRASH_EXTRACT_PATH;
    const Text w = vsebuild::MakeText(work);
    auto in_work = [&](StringView name) { return vsebuild::Concat({w.View(), "/", name}); };
    auto in_fix = [&](StringView name) { return vsebuild::Concat({fixtures, "/", name}); };

    ResetDirectory(work);

    // A good envelope: status 0, and the output starts with the minidump signature "MDMP" and is 64 bytes long.
    RunExpecting(tool, Two(in_fix("good.envelope").View(), in_work("good.dmp").View()), 0);
    const Text good = ReadOrDie(in_work("good.dmp").View());
    if (good.Length() < 4 || good.View().Substring(0, 4) != "MDMP")
    {
        Die("good: the output does not start with MDMP");
    }
    if (good.Length() != 64)
    {
        char message[64];
        vse::FormatTo(message, sizeof(message), "good: the output has %zu bytes, expected 64", good.Length());
        Die(message);
    }

    // Without an output path the dump goes next to the envelope as .dmp.
    WriteOrDie(in_work("good.envelope").View(), ReadOrDie(in_fix("good.envelope").View()).View());
    RunExpecting(tool, Two(in_work("good.envelope").View()), 0);
    if (!PathExists(in_work("good.dmp").View()))
    {
        Die("default output: good.dmp was not written");
    }

    RunExpecting(tool, Two(in_fix("no_minidump.envelope").View(), in_work("none.dmp").View()), 1);
    if (PathExists(in_work("none.dmp").View()))
    {
        Die("no minidump: an output file was written");
    }
    RunExpecting(tool, Two(in_fix("truncated.envelope").View(), in_work("cut.dmp").View()), 2);
    if (PathExists(in_work("cut.dmp").View()))
    {
        Die("truncated: an output file was written");
    }
    RunExpecting(tool, Two(in_work("does-not-exist.envelope").View()), 2);

    // An input without the .envelope extension gets no derived output name, and the input is never the output.
    WriteOrDie(in_work("crash.bin").View(), ReadOrDie(in_fix("good.envelope").View()).View());
    RunExpecting(tool, Two(in_work("crash.bin").View()), 2);
    if (PathExists(in_work("crash.bin.dmp").View()) || PathExists(in_work("crash.dmp").View()))
    {
        Die("no extension: an output file was derived anyway");
    }
    RunExpecting(tool, Two(in_work("crash.bin").View(), in_work("crash.bin").View()), 2);
    if (ReadOrDie(in_work("crash.bin").View()).Length() == 0)
    {
        Die("output is input: the input was destroyed");
    }

    // A write that fails leaves nothing behind (no partial output, no temporary file).
    RunExpecting(tool, Two(in_fix("good.envelope").View(), in_work("no-such-directory/out.dmp").View()), 2);
    if (PathExists(in_work("no-such-directory").View()))
    {
        Die("unwritable output: made the missing directory");
    }
    for (const Text& name : ListNames(w.View()))
    {
        if (name.View().EndsWith(".partial") || name.View().EndsWith(".tmp"))
        {
            Die(vsebuild::Concat({"unwritable output: left ", name.View()}).View());
        }
    }
    RunExpecting(tool, List<Text>(), 64);
    List<Text> three;
    three.Push(vsebuild::MakeText("a"));
    three.Push(vsebuild::MakeText("b"));
    three.Push(vsebuild::MakeText("c"));
    RunExpecting(tool, three, 64);
    vse::out::Print("crash_extract_check: ok\n");
    return 0;
}
