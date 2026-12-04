// expect_run: runs a command and checks its exit code and output. A C++ program since Phase 29 Day 530 (it was
// game/rhi_demo/expect_run.cmake, run with cmake -P; the demo and GPU tests ran through it).
//
//   expect_run --code <n|signal> --out <regex> [--skip-if <regex>] [--skip-no-display <regex>] [--forbid <regex>]
//              -- <program> [arguments...]
//
// Standard output and standard error are one text. The patterns are the ones ctest reads (vsebuild's Regex).
// Exit status 77 means skipped, as ctest's SKIP_RETURN_CODE expects:
//   - the command asked for `--rhi vulkan` or `--rhi dx12` by name and the output says that backend is not built for
//   this
//     platform (skipped even where a GPU is required: there is no device to require);
//   - the output says there is no Metal device (a Mac without a Metal 3 GPU), or matches --skip-if (no Vulkan device);
//   both
//     fail instead when ENGINE_RHI_REQUIRE_GPU starts with 1;
//   - the output matches --skip-no-display (no window system), skipped even when a GPU is required.
// Otherwise: the exit code is --code (`signal` for a command ended by a signal), the output does not match --forbid and
// does match --out. Exit 1 on a failed expectation, 64 on wrong arguments.
#include "tool_test.h"

#include "cstr/format.h"
#include "log/output.h"
#include "os/command_line.h"
#include "os/console.h"
#include "test/regex.h"

namespace
{

using gates::List;
using gates::StringView;
using gates::Text;

int Usage(StringView detail)
{
    vse::out::PrintError("expect_run: %.*s\nusage: expect_run --code <n|signal> --out <regex> [--skip-if <regex>] "
                         "[--skip-no-display <regex>] [--forbid <regex>] -- <program> [arguments...]\n",
                         static_cast<int>(detail.Length()), detail.Data());
    return 64;
}

// Compiles `pattern` (empty: no pattern); false after reporting.
bool Compile(vsebuild::Regex* regex, StringView name, StringView pattern, bool* present)
{
    *present = pattern.Length() > 0;
    if (!*present)
    {
        return true;
    }
    Text error = vsebuild::MakeText("");
    if (!regex->Compile(pattern, &error))
    {
        vse::out::PrintError("expect_run: --%.*s is not a pattern: %s\n", static_cast<int>(name.Length()), name.Data(),
                             error.CStr());
        return false;
    }
    return true;
}

bool RequireGpu()
{
    const char* value = vse::os::GetEnvironment("ENGINE_RHI_REQUIRE_GPU");
    return value != nullptr && value[0] == '1';
}

int Skip(const char* why)
{
    vse::out::Print("skipped: %s\n", why);
    return 77;
}

int Fail(StringView what, StringView output)
{
    vse::out::PrintError("%.*s:\n%.*s\n", static_cast<int>(what.Length()), what.Data(),
                         static_cast<int>(output.Length()), output.Data());
    return 1;
}

}  // namespace

int main(int argc, char** argv)
{
    static const vse::os::CommandLineOption options[] = {
        {"code", true}, {"out", true}, {"skip-if", true}, {"skip-no-display", true}, {"forbid", true}};
    const vse::os::CommandLine<vse::HeapAllocator> line(vse::HeapAllocator::Default(), argc, argv,
                                                        vse::Span<const vse::os::CommandLineOption>(options, 5));
    StringView code_text;
    StringView expect_out;
    StringView skip_if;
    StringView skip_no_display;
    StringView forbid;
    if (!line.Ok() || !line.TryGetOption("code", code_text) || !line.TryGetOption("out", expect_out) ||
        line.ArgCount() == 0)
    {
        return Usage(line.Ok() ? StringView("--code, --out and the command after -- are required") : line.Error());
    }
    line.TryGetOption("skip-if", skip_if);
    line.TryGetOption("skip-no-display", skip_no_display);
    line.TryGetOption("forbid", forbid);
    vsebuild::Regex skip_re;
    vsebuild::Regex display_re;
    vsebuild::Regex forbid_re;
    vsebuild::Regex out_re;
    bool has_skip = false;
    bool has_display = false;
    bool has_forbid = false;
    bool has_out = false;
    if (!Compile(&skip_re, "skip-if", skip_if, &has_skip) ||
        !Compile(&display_re, "skip-no-display", skip_no_display, &has_display) ||
        !Compile(&forbid_re, "forbid", forbid, &has_forbid) || !Compile(&out_re, "out", expect_out, &has_out))
    {
        return 64;
    }

    List<Text> arguments;
    Text command_text = vsebuild::MakeText("");
    for (vse::usize i = 1; i < line.ArgCount(); ++i)
    {
        arguments.Push(vsebuild::MakeText(line.Arg(i)));
        command_text = vsebuild::Concat({command_text.View(), " ", line.Arg(i)});
    }
    const gates::ToolRun run = gates::RunTool(line.Arg(0), arguments);
    const StringView all = run.output.View();

    // A backend the platform cannot have, asked for by name: `auto` or a default resolving to it is a failure.
    vsebuild::Regex named;
    Text error = vsebuild::MakeText("");
    named.Compile("--rhi (vulkan|dx12)( |$)", &error);
    if (named.Search(vsebuild::Concat({command_text.View(), ""}).View()))
    {
        const StringView asked = command_text.View().Find("--rhi vulkan") != command_text.Length() ? "vulkan" : "dx12";
        vsebuild::Regex missing;
        missing.Compile(vsebuild::Concat({"the ", asked, " backend is not built for (Linux|Windows|macOS)"}).View(),
                        &error);
        if (missing.Search(all))
        {
            return Skip(vsebuild::Concat({"the ", asked, " backend is not built for this platform"}).CStr());
        }
    }
    // A Mac with no Metal 3 GPU of the Mac2 family (a virtual machine, an older Mac): skipped like a missing Vulkan
    // device.
    vsebuild::Regex metal;
    metal.Compile("no Metal device of the Mac2 family|this Mac has no Metal device", &error);
    if (metal.Search(all))
    {
        if (RequireGpu())
        {
            return Fail("no Metal device, but ENGINE_RHI_REQUIRE_GPU is set", all);
        }
        return Skip("no Metal device");
    }
    if (has_skip && skip_re.Search(all))
    {
        if (RequireGpu())  // the same rule as gpu_test::GpuRequired
        {
            return Fail("no Vulkan device, but ENGINE_RHI_REQUIRE_GPU is set", all);
        }
        return Skip("no Vulkan device");
    }
    if (has_display && display_re.Search(all))
    {
        return Skip("no display session");
    }
    char number[24];
    vse::FormatTo(number, sizeof(number), "%d", run.code);
    const bool signalled = code_text == "signal";
    if (signalled ? run.code != -1 : code_text != StringView(number))
    {
        return Fail(vsebuild::Concat({"exit code ", run.code == -1 ? StringView("(a signal)") : StringView(number),
                                      ", expected ", code_text})
                        .View(),
                    all);
    }
    if (has_forbid && forbid_re.Search(all))
    {
        return Fail(vsebuild::Concat({"output matches the forbidden '", forbid, "'"}).View(), all);
    }
    if (has_out && !out_re.Search(all))
    {
        return Fail(vsebuild::Concat({"output does not match '", expect_out, "'"}).View(), all);
    }
    return 0;
}
