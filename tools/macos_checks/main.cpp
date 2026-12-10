// macos_checks: runs a macOS test program and reads what it printed. A C++ program since Phase 29 Day 530 (it was three
// CMake scripts, tests/rhi/macos/run_autorelease_pools.cmake, tests/rhi/macos/run_validation_planted.cmake and
// tests/engine_library/macos/run_cocoa_host.cmake, run with cmake -P). The environment of the run is the test's own.
//
//   macos_checks --mode autorelease_pools|validation_planted|cocoa_host --program <path>
//   macos_checks --mode header_apple_first|header_apple_last|header_planted|production_planted --root <tree>
//                --compiler <c++> --work <dir> [--flag <option>]...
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
// header_apple_first, header_apple_last: every neutral foundation header (the headers of the engine's own directories
// left
//   out: per-platform ones, generated code, the unity pairs) compiles as Objective-C++ (ARC and the options of a
//   production .mm, given as --flag: the compile line of tests/macos' production probe) after <AppKit/AppKit.h>,
//   <Metal/Metal.h> and <QuartzCore/CAMetalLayer.h>, or before them (the other order a unity build can merge them in):
//   no Apple macro or type breaks them.
// header_planted: the frameworks with Apple's old AssertMacros.h names switched on, then
// tests/macos/header_uses_planted.inc
//   (a function named verify) must fail to compile, in that file: the check catches a clash, and shows why the engine's
//   targets pin __ASSERT_MACROS_DEFINE_VERSIONS_WITHOUT_UNDERSCORES to 0.
// production_planted: tests/macos/production_options_planted.mm, a `try`, must fail with the options of a production
// .mm
//   (no exceptions): they reach Objective-C++.
//
// A Mac with no Metal 3 GPU of the Mac2 family (a virtual machine) prints "skipped: no Metal device" and passes; the
// tests' skip patterns read it. Exit status: 0 passes or skipped; 1 fails; 64 wrong arguments.
#include "tool_test.h"

#include "cstr/format.h"
#include "io/path.h"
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
        "--program <path>\n       macos_checks --mode header_apple_first|header_apple_last|header_planted|"
        "production_planted --root <tree> --compiler <c++> --work <dir> [--flag <option>]...\n",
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

// The header lists of the checks: the neutral foundation headers, as `#include "<path under engine/foundation>"` lines.
// Per-platform headers, generated code, the unity macro pairs and the platform halves of neutral interfaces are not
// what a macOS file includes next to the frameworks; the GPU driver probe is not part of the macOS build.
bool SkippedHeader(StringView path)
{
    if (path == "os/gpu_driver_probe.h" || path.EndsWith("_platform.h") || path.EndsWith("_linux.h"))
    {
        return true;
    }
    List<StringView> parts;
    gates::Split(path, '/', &parts);
    for (usize i = 0; i + 1 < parts.Size(); ++i)  // a directory, not the file's own name
    {
        const StringView d = parts[i];
        if (d == "linux" || d == "macos" || d == "windows" || d == "posix" || d == "generated" || d == "unity")
        {
            return true;
        }
    }
    return false;
}

Text ForeignHeaders(StringView root)
{
    static const StringView kHeader[1] = {StringView(".h")};
    List<Text> found;
    vse::io::Path path;
    vse::io::Path::Parse(root, vse::io::NativePathStyle(), &path);
    if (!gates::ListSources(path, "engine/foundation", kHeader, 1, &found))
    {
        return vsebuild::MakeText("");
    }
    Text out = vsebuild::MakeText("");
    for (const Text& file : found)
    {
        const StringView under = file.View().Substring(StringView("engine/foundation/").Length());
        if (!SkippedHeader(under))
        {
            out = vsebuild::Concat({out.View(), "#include \"", under, "\"\n"});
        }
    }
    return out;
}

// Compiles `file` as Objective-C++ with `flags` (the compile line of a production .mm), syntax only; `include` is added
// as an include directory when it is not empty.
gates::ToolRun CompileFile(StringView compiler, StringView file, StringView include, const List<Text>& flags)
{
    List<Text> args;
    for (const Text& f : flags)
    {
        args.Push(vsebuild::MakeText(f.View()));
    }
    for (const char* a : {"-x", "objective-c++", "-fobjc-arc", "-fsyntax-only"})
    {
        args.Push(vsebuild::MakeText(a));
    }
    if (include.Length() > 0)
    {
        args.Push(vsebuild::MakeText("-I"));
        args.Push(vsebuild::MakeText(include));
    }
    args.Push(vsebuild::MakeText(file));
    return gates::RunTool(compiler, args);
}

bool HasErrorAt(StringView output, StringView file, StringView message)
{
    List<StringView> lines;
    gates::Lines(output, &lines);
    for (const StringView line : lines)
    {
        const usize at = line.Find(file);
        if (at != line.Length() && at + file.Length() < line.Length() && line[at + file.Length()] >= '0' &&
            line[at + file.Length()] <= '9' && Has(line, ": error: ") && (message.Length() == 0 || Has(line, message)))
        {
            return true;
        }
    }
    return false;
}

int HeaderCheck(StringView mode, StringView root, StringView compiler, StringView work, const List<Text>& flags)
{
    static const char
        kFrameworks[] = "#import <AppKit/AppKit.h>\n#import <Metal/Metal.h>\n#import <QuartzCore/CAMetalLayer.h>\n";
    if (flags.Size() == 0)
    {
        return Fail("no --flag: the compile line of the production probe did not arrive");
    }
    gates::ResetDirectory(work);
    if (mode == "production_planted")
    {
        const Text source = vsebuild::Concat({root, "/tests/macos/production_options_planted.mm"});
        const gates::ToolRun run = CompileFile(compiler, source.View(), "", flags);
        if (run.code != 0 && HasErrorAt(run.output.View(),
                                        "production_options_planted.mm:", "cannot use 'try' with exceptions disabled"))
        {
            vse::out::Print("macos_production_options_planted: refused, as planted: cannot use 'try' with exceptions "
                            "disabled\n");
            return 0;
        }
        return Fail(vsebuild::Concat({run.code == 0 ? StringView("the planted `try` compiled: an engine .mm gets "
                                                                 "exceptions")
                                                    : StringView("the planted `try` failed for another reason"),
                                      ":\n", run.output.View()})
                        .View());
    }
    const Text headers = ForeignHeaders(root);
    if (headers.Length() == 0)
    {
        return Fail("no foundation header found under <root>/engine/foundation");
    }
    Text text = vsebuild::MakeText("");
    if (mode == "header_apple_first")
    {
        text = vsebuild::Concat({"// Generated by macos_checks.\n", kFrameworks, "\n", headers.View()});
    }
    else if (mode == "header_apple_last")
    {
        text = vsebuild::Concat({"// Generated by macos_checks.\n", headers.View(), "\n", kFrameworks});
    }
    else
    {
        text = vsebuild::Concat(
            {"// Generated by macos_checks.\n#undef __ASSERT_MACROS_DEFINE_VERSIONS_WITHOUT_UNDERSCORES\n"
             "#define __ASSERT_MACROS_DEFINE_VERSIONS_WITHOUT_UNDERSCORES 1\n",
             kFrameworks, "\n", headers.View(), "\n#include \"", root, "/tests/macos/header_uses_planted.inc\"\n"});
    }
    const Text name = vsebuild::Concat({"macos_", mode, ".mm"});
    const Text file = vsebuild::Concat({work, "/", name.View()});
    gates::WriteOrDie(file.View(), text.View());
    const gates::ToolRun run = CompileFile(compiler, file.View(), vsebuild::Concat({root, "/engine/foundation"}).View(),
                                           flags);
    if (mode == "header_planted")
    {
        if (run.code != 0 && HasErrorAt(run.output.View(), "header_uses_planted.inc:", ""))
        {
            vse::out::Print("macos_header_planted: refused in header_uses_planted.inc, as planted\n");
            return 0;
        }
        return Fail(
            vsebuild::Concat({run.code == 0 ? StringView("the planted clash compiled: the check catches nothing")
                                            : StringView("the planted clash failed, but not in the planted file"),
                              ":\n", run.output.View()})
                .View());
    }
    if (run.code != 0)
    {
        return Fail(vsebuild::Concat({"the foundation headers do not compile as Objective-C++ with the frameworks (",
                                      Number(run.code).View(), "):\n", run.output.View()})
                        .View());
    }
    vse::out::Print("macos_%s: every neutral foundation header compiles with the frameworks\n",
                    vsebuild::MakeText(mode).CStr());
    return 0;
}

}  // namespace

int main(int argc, char** argv)
{
    static const vse::os::CommandLineOption options[] = {{"mode", true},     {"program", true}, {"root", true},
                                                         {"compiler", true}, {"work", true},    {"flag", true, true}};
    const vse::os::CommandLine<vse::HeapAllocator> line(vse::HeapAllocator::Default(), argc, argv,
                                                        vse::Span<const vse::os::CommandLineOption>(options, 6));
    StringView mode;
    if (!line.Ok() || line.ArgCount() != 0 || !line.TryGetOption("mode", mode))
    {
        return Usage(line.Ok() ? StringView("--mode is required, and nothing else but options") : line.Error());
    }
    if (mode == "header_apple_first" || mode == "header_apple_last" || mode == "header_planted" ||
        mode == "production_planted")
    {
        StringView root;
        StringView compiler;
        StringView work;
        if (!line.TryGetOption("root", root) || !line.TryGetOption("compiler", compiler) ||
            !line.TryGetOption("work", work))
        {
            return Usage("--root, --compiler and --work are required");
        }
        List<Text> flags;
        for (usize i = 0; i < line.OptionCount("flag"); ++i)
        {
            flags.Push(vsebuild::MakeText(line.OptionAt("flag", i)));
        }
        return HeaderCheck(mode, root, compiler, work, flags);
    }
    if (mode != "autorelease_pools" && mode != "validation_planted" && mode != "cocoa_host")
    {
        return Usage("--mode is autorelease_pools, validation_planted, cocoa_host, header_apple_first, "
                     "header_apple_last, header_planted or production_planted");
    }
    StringView program;
    if (!line.TryGetOption("program", program))
    {
        return Usage("--program is required");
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
    return Usage("--mode is autorelease_pools, validation_planted, cocoa_host, header_apple_first, header_apple_last, "
                 "header_planted or production_planted");
}
