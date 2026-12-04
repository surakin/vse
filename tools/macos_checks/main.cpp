// macos_checks: runs a macOS test program and reads what it printed. A C++ program since Phase 29 Day 530 (it was three
// CMake scripts, tests/rhi/macos/run_autorelease_pools.cmake, tests/rhi/macos/run_validation_planted.cmake and
// tests/engine_library/macos/run_cocoa_host.cmake, run with cmake -P). The environment of the run is the test's own.
//
//   macos_checks --mode autorelease_pools|validation_planted|cocoa_host --program <path>
//
// autorelease_pools: runs the reset loop of rhi_tests (OBJC_DEBUG_MISSING_POOLS=YES) and fails when an object of Metal
// or a GPU
//   driver is autoreleased with no pool on the test's own thread: that is an engine call made by a caller without a
//   pool. Metal's own threads (the command buffers' completion) release what Metal held after the engine let go and
//   report too; those are not the engine's and are not counted.
// validation_planted: runs metal_validation_planted and passes only if Metal's validation stopped it: the output holds
// "failed
//   assertion" and the program did not exit normally (a plain test counts any abort as a failure, whatever the output).
// cocoa_host: runs the Cocoa host and fails when any object is autoreleased with no pool on the host's main thread (an
// engine entry
//   that touches AppKit or Metal without draining a pool); Apple's own queues report too and are counted, not failed.
//
// A Mac with no Metal 3 GPU of the Mac2 family (a virtual machine) prints "skipped: no Metal device" and passes; the
// tests' skip patterns read it. Exit status: 0 passes or skipped; 1 fails; 64 wrong arguments.
#include "tool_test.h"

#include "cstr/format.h"
#include "log/output.h"
#include "os/command_line.h"

namespace
{

using gates::List;
using gates::StringView;
using gates::Text;
using vse::usize;

int Usage(StringView detail)
{
    vse::out::PrintError(
        "macos_checks: %.*s\nusage: macos_checks --mode autorelease_pools|validation_planted|cocoa_host "
        "--program <path>\n",
        static_cast<int>(detail.Length()), detail.Data());
    return 64;
}

int Fail(StringView message)
{
    vse::out::PrintError("%.*s\n", static_cast<int>(message.Length()), message.Data());
    return 1;
}

Text Number(int value)
{
    char text[24];
    vse::FormatTo(text, sizeof(text), "%d", value);
    return vsebuild::MakeText(text);
}

bool Has(StringView text, StringView part)
{
    return text.Find(part) != text.Length();
}

// `<marker>(0x[0-9a-f]+)` : the hexadecimal number after `marker`, which ends with `close` when it is not empty.
bool FindThread(StringView text, StringView marker, Text* thread)
{
    usize at = 0;
    while (true)
    {
        const usize found = text.Substring(at).Find(marker);
        if (found == text.Length() - at)
        {
            return false;
        }
        usize i = at + found + marker.Length();
        if (text.Substring(i).StartsWith("0x"))
        {
            usize end = i + 2;
            while (end < text.Length() &&
                   ((text[end] >= '0' && text[end] <= '9') || (text[end] >= 'a' && text[end] <= 'f')))
            {
                ++end;
            }
            if (end > i + 2)
            {
                *thread = vsebuild::MakeText(text.Substring(i, end - i));
                return true;
            }
        }
        at = at + found + 1;
    }
}

bool MetalClass(StringView line)
{
    static const char* const kPrefixes[] = {"MTL", "_MTL", "CAMetal", "AGX", "AMD", "IOGPU", "IOAccel"};
    usize at = 0;
    while (true)
    {
        const usize found = line.Substring(at).Find("class ");
        if (found == line.Length() - at)
        {
            return false;
        }
        const StringView rest = line.Substring(at + found + 6);
        for (const char* prefix : kPrefixes)
        {
            if (rest.StartsWith(prefix))
            {
                return true;
            }
        }
        at = at + found + 1;
    }
}

int AutoreleasePools(StringView program)
{
    List<Text> args;
    args.Push(vsebuild::MakeText("Resets in a loop on a real device*"));
    const gates::ToolRun run = gates::RunTool(program, args);
    const StringView all = run.output.View();
    if (Has(all, "no GPU backend is available") || Has(all, "no Metal device") ||
        Has(all, "Metal device of the Mac2 family"))
    {
        vse::out::Print("metal_autorelease_pools: skipped: no Metal device\n");
        return 0;
    }
    if (run.code != 0)
    {
        return Fail(vsebuild::Concat({"the reset loop failed (", Number(run.code).View(), "):\n", all}).View());
    }
    Text thread = vsebuild::MakeText("");
    if (!FindThread(all, "test thread (", &thread))
    {
        return Fail(
            vsebuild::Concat({"the test did not print its thread (ENGINE_RHI_PRINT_TEST_THREAD):\n", all}).View());
    }
    const Text own = vsebuild::Concat({"MISSING POOLS: (", thread.View(), ")"});
    List<StringView> lines;
    gates::Lines(all, &lines);
    usize count = 0;
    usize others = 0;
    StringView first;
    for (const StringView line : lines)
    {
        if (!Has(line, "MISSING POOLS: ") || !MetalClass(line))
        {
            continue;
        }
        ++others;
        if (Has(line, own.View()))
        {
            if (count == 0)
            {
                first = line;
            }
            ++count;
        }
    }
    if (count > 0)
    {
        char number[24];
        vse::FormatTo(number, sizeof(number), "%zu", count);
        return Fail(vsebuild::Concat(
                        {number, " Metal object(s) autoreleased with no pool on the test's thread, the first: ", first})
                        .View());
    }
    vse::out::Print(
        "metal_autorelease_pools: no Metal object autoreleased without a pool on the test's thread %s (%zu on "
        "Metal's own threads)\n",
        thread.CStr(), others);
    return 0;
}

int ValidationPlanted(StringView program)
{
    const gates::ToolRun run = gates::RunTool(program, List<Text>());
    vse::out::Print("%s\n", run.output.CStr());
    if (Has(run.output.View(), "no Metal device"))
    {
        vse::out::Print("metal_validation_planted: skipped: no Metal device\n");
        return 0;
    }
    if (run.code == 0)
    {
        return Fail("metal_validation_planted exited 0: the planted call was not caught");
    }
    if (!Has(run.output.View(), "failed assertion"))
    {
        return Fail(vsebuild::Concat({"metal_validation_planted ended (",
                                      run.code == -1 ? StringView("a signal") : Number(run.code).View(),
                                      ") without Metal's failed assertion"})
                        .View());
    }
    vse::out::Print("metal_validation_planted: stopped by Metal's validation (%s), as planted\n",
                    run.code == -1 ? "a signal" : Number(run.code).CStr());
    return 0;
}

int CocoaHost(StringView program)
{
    const gates::ToolRun run = gates::RunTool(program, List<Text>());
    const StringView all = run.output.View();
    if (Has(all, "host_cocoa: skipped"))
    {
        vse::out::Print("%s\n", run.output.CStr());
        return 0;
    }
    if (run.code != 0 || !Has(all, "host_cocoa: ok"))
    {
        return Fail(vsebuild::Concat({"host_cocoa failed (",
                                      run.code == -1 ? StringView("a signal") : Number(run.code).View(), "):\n", all})
                        .View());
    }
    Text thread = vsebuild::MakeText("");
    if (!FindThread(all, "host_cocoa: main thread ", &thread))
    {
        return Fail(vsebuild::Concat({"host_cocoa did not print its main thread:\n", all}).View());
    }
    const Text own = vsebuild::Concat({"MISSING POOLS: (", thread.View(), ")"});
    List<StringView> lines;
    gates::Lines(all, &lines);
    usize count = 0;
    usize others = 0;
    StringView first;
    for (const StringView line : lines)
    {
        usize at = 0;
        while (true)
        {
            const usize found = line.Substring(at).Find("MISSING POOLS: ");
            if (found == line.Length() - at)
            {
                break;
            }
            ++others;
            at += found + 1;
        }
        if (Has(line, own.View()))
        {
            if (count == 0)
            {
                first = line.Substring(line.Find(own.View()));
            }
            ++count;
        }
    }
    if (count > 0)
    {
        char number[24];
        vse::FormatTo(number, sizeof(number), "%zu", count);
        return Fail(vsebuild::Concat(
                        {number, " object(s) autoreleased with no pool on the host's main thread, the first: ", first})
                        .View());
    }
    vse::out::Print("host_cocoa: ok; no object autoreleased without a pool on the main thread %s (%zu on Apple's own "
                    "queues)\n",
                    thread.CStr(), others);
    return 0;
}

}  // namespace

int main(int argc, char** argv)
{
    static const vse::os::CommandLineOption options[] = {{"mode", true}, {"program", true}};
    const vse::os::CommandLine<vse::HeapAllocator> line(vse::HeapAllocator::Default(), argc, argv,
                                                        vse::Span<const vse::os::CommandLineOption>(options, 2));
    StringView mode;
    StringView program;
    if (!line.Ok() || line.ArgCount() != 0 || !line.TryGetOption("mode", mode) ||
        !line.TryGetOption("program", program))
    {
        return Usage(line.Ok() ? StringView("--mode and --program are required, and nothing else") : line.Error());
    }
    if (mode == "autorelease_pools")
    {
        return AutoreleasePools(program);
    }
    if (mode == "validation_planted")
    {
        return ValidationPlanted(program);
    }
    if (mode == "cocoa_host")
    {
        return CocoaHost(program);
    }
    return Usage("--mode is autorelease_pools, validation_planted or cocoa_host");
}
