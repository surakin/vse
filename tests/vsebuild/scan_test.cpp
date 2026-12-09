// The scan (tools/vsebuild/scan) and the build file (tools/vsebuild/buildfile): the rules one by one, and a small tree
// (tests/vsebuild/fixtures/scan) described for Linux and Windows and compared with the expected text beside it.
#include "buildfile/build_file.h"
#include "graph/module_map.h"
#include "scan/scan.h"

#include "io/file.h"
#include "io/path.h"

#include <catch2/catch_test_macros.hpp>
#include "build_paths.h"

namespace
{

using vse::StringView;
using vsebuild::List;
using vsebuild::Text;

vse::io::Path ScanFixture()
{
    return vse::io::Path(StringView(vse::build_paths::VSEBUILD_SCAN_FIXTURE_DIR));
}

Text ReadText(const vse::io::Path& path)
{
    List<vse::u8> bytes;
    REQUIRE(vse::io::ReadFile(path, &bytes).Ok());
    return vsebuild::MakeText(StringView(reinterpret_cast<const char*>(bytes.Data()), bytes.Size()));
}

vsebuild::TargetSet ScanFixtureFor(vsebuild::Platform platform, vsebuild::TargetArch arch = vsebuild::TargetArch::X64)
{
    vsebuild::ModuleMap map;
    map.Parse(ReadText(ScanFixture().Join("modules.txt")).View(), "modules.txt");
    REQUIRE(map.Errors().Size() == 0);
    vsebuild::TargetSet set;
    Text error(vse::HeapAllocator::Default());
    REQUIRE(vsebuild::ScanTree(ScanFixture(), map, platform, &set, &error, arch));
    return set;
}

// Compares a description with the expected file; on a difference the actual text is written beside the test's working
// directory as `<name>.actual.txt`, to diff or to copy over the expected file after checking it.
void CompareDescription(const Text& described, StringView expected_name)
{
    const Text expected = ReadText(ScanFixture().Join(expected_name));
    if (!(described.View() == expected.View()))
    {
        Text actual_name = vsebuild::MakeText(expected_name);
        actual_name.Append(".actual.txt");
        const vse::io::Path actual(actual_name.View());
        REQUIRE(vse::io::WriteFile(
                    actual, vse::ByteSpan(reinterpret_cast<const vse::u8*>(described.CStr()), described.Length()))
                    .Ok());
        UNSCOPED_INFO("the actual description is in " << actual_name.CStr());
    }
    CHECK(described.View() == expected.View());
}

List<vsebuild::BuildFileProblem> ParseProblems(StringView text, vsebuild::BuildFile* file)
{
    List<vsebuild::BuildFileProblem> problems;
    vsebuild::ParseBuildFile("dir/build.conf", text, file, &problems);
    return problems;
}

}  // namespace

TEST_CASE("Scan: which platform a path belongs to", "[vsebuild][scan]")
{
    using vsebuild::IsForPlatform;
    using vsebuild::Platform;
    CHECK(IsForPlatform("engine/os/os.cpp", Platform::Windows));
    CHECK(IsForPlatform("engine/os/linux/os.cpp", Platform::Linux));
    CHECK_FALSE(IsForPlatform("engine/os/linux/os.cpp", Platform::Macos));
    CHECK(IsForPlatform("engine/os/posix/a.cpp", Platform::Macos));
    CHECK_FALSE(IsForPlatform("engine/os/posix/a.cpp", Platform::Windows));
    CHECK(IsForPlatform("engine/rhi/dx12/d.cpp", Platform::Windows));
    CHECK_FALSE(IsForPlatform("engine/rhi/dx12/d.cpp", Platform::Linux));
    CHECK_FALSE(IsForPlatform("engine/rhi/metal/m.mm", Platform::Linux));
    CHECK_FALSE(IsForPlatform("engine/rhi/vulkan/v.cpp", Platform::Macos));
    CHECK_FALSE(IsForPlatform("engine/x/android/a.cpp", Platform::Linux));
    CHECK(IsForPlatform("tests/io/io_windows_test.cpp", Platform::Windows));
    CHECK_FALSE(IsForPlatform("tests/io/io_windows_test.cpp", Platform::Linux));
    CHECK_FALSE(IsForPlatform("tests/rhi/lsan_options_linux.cpp", Platform::Windows));
    CHECK_FALSE(IsForPlatform("engine/debug/stack_trace_backtrace_posix.cpp", Platform::Windows));
    CHECK(IsForPlatform("engine/debug/stack_trace_backtrace_posix.cpp", Platform::Macos));
    CHECK(IsForPlatform("engine/linuxish/a.cpp", Platform::Windows));  // only a whole directory name counts
    CHECK(IsForPlatform("engine/a/linux.cpp", Platform::Windows));     // a file named linux.cpp has no suffix
}

TEST_CASE("Scan: what defines an entry point", "[vsebuild][scan]")
{
    CHECK(vsebuild::HasEntryPoint("int main(int argc, char** argv)\n{\n}\n"));
    CHECK(vsebuild::HasEntryPoint("  int main()\n"));
    CHECK(vsebuild::HasEntryPoint("int wmain(int argc, wchar_t** argv)\n"));
    CHECK(vsebuild::HasEntryPoint("ENGINE_WINDOWED_PROGRAM(RunDemo)\n"));
    CHECK_FALSE(vsebuild::HasEntryPoint("// int main() is Catch2's\n"));
    CHECK_FALSE(vsebuild::HasEntryPoint("static int main_loop();\n"));
    CHECK_FALSE(vsebuild::HasEntryPoint("int mainly(int x);\n"));
}

TEST_CASE("Scan: marker lines and an unknown item", "[vsebuild][scan]")
{
    List<vsebuild::Marker> markers;
    List<vsebuild::ScanProblem> problems;
    vsebuild::ParseMarkers("t.cpp",
                           "// x\n// vsebuild: soak timeout=600 pass_regex=\"a b\"\n  // vsebuild: frob lock=display\n",
                           &markers, &problems);
    REQUIRE(markers.Size() == 2);
    CHECK(markers[0].line == 2);
    REQUIRE(markers[0].items.Size() == 3);
    CHECK(markers[0].items[2].View() == StringView("pass_regex=\"a b\""));
    CHECK(markers[1].items.Size() == 1);  // `frob` is refused, `lock=display` kept
    REQUIRE(problems.Size() == 1);
    CHECK(problems[0].error);
    CHECK(problems[0].message.View() == StringView("t.cpp:3:1: unknown marker item 'frob'"));
}

TEST_CASE("Build file: lists, continuations, sections", "[vsebuild][buildfile]")
{
    vsebuild::BuildFile file;
    const auto problems = ParseProblems("# what and why\n"
                                        "sources = a.cpp b.cpp\n"
                                        "sources_2 = c.cpp\n"
                                        "defines = X=1\n"
                                        "[variant.extra]\n"
                                        "defines = EXTRA\n"
                                        "[flavor.asan]\n"
                                        "test_exclude_tags = [gpu]\n",
                                        &file);
    CHECK(problems.Size() == 0);
    CHECK(file.starts_with_comment);
    CHECK(file.dir.View() == StringView("dir"));
    const vsebuild::BuildSection::Value* sources = file.top.Find("sources");
    REQUIRE(sources != nullptr);
    REQUIRE(sources->items.Size() == 3);
    CHECK(sources->items[2].View() == StringView("c.cpp"));
    REQUIRE(file.sections.Size() == 2);
    CHECK(file.sections[0].kind.View() == StringView("variant"));
    CHECK(file.sections[0].name.View() == StringView("extra"));
    CHECK(file.sections[1].Find("test_exclude_tags") != nullptr);
}

TEST_CASE("Build file: an item that starts with a quote holds blanks and escapes", "[vsebuild][buildfile]")
{
    vsebuild::BuildFile file;
    const auto problems = ParseProblems("[test.t]\n"
                                        "program = p\n"
                                        "arguments = --out \"a b\" --re \"x[^\\n]*y\\\\z\\\"q\" plain NAME=\"v\"\n",
                                        &file);
    CHECK(problems.Size() == 0);
    REQUIRE(file.sections.Size() == 1);
    const vsebuild::BuildSection::Value* arguments = file.sections[0].Find("arguments");
    REQUIRE(arguments != nullptr);
    REQUIRE(arguments->items.Size() == 6);
    CHECK(arguments->items[1].View() == StringView("a b"));
    CHECK(arguments->items[3].View() ==
          StringView("x[^\n]*y\\z\"q"));  // a new line inside the class, a backslash, a quote
    CHECK(arguments->items[4].View() == StringView("plain"));
    CHECK(arguments->items[5].View() == StringView("NAME=\"v\""));  // a quote inside an item is ordinary
}

TEST_CASE("Build file: the language may be asm", "[vsebuild][buildfile]")
{
    vsebuild::BuildFile file;
    CHECK(ParseProblems("language = asm\n", &file).Size() == 0);
}

TEST_CASE("Build file: platform, flavor and link keys are known", "[vsebuild][buildfile]")
{
    vsebuild::BuildFile file;
    const auto problems = ParseProblems("link_options = -Wl,--wrap=malloc\n"
                                        "windows_link_options = /STACK:8388608\n"
                                        "private_links = sentry\n"
                                        "linux_private_links = backtrace\n"
                                        "plain_defines = A=1\n"
                                        "tsan_options = -O1\n"
                                        "linux_exclude = dx12_*\n"
                                        "windows_exclude = tsan_options.cpp\n"
                                        "macos_exclude = dx12_*\n"
                                        "[test.t]\n"
                                        "program = p\n"
                                        "windows_items = env=A=B\n",
                                        &file);
    CHECK(problems.Size() == 0);
    CHECK(file.top.Find("windows_exclude") != nullptr);
    CHECK(file.top.Find("windows_link_options") != nullptr);
    CHECK(file.top.Find("linux_private_links") != nullptr);
    CHECK(file.top.Find("plain_defines") != nullptr);
    CHECK(file.top.Find("tsan_options") != nullptr);
}

TEST_CASE("Build file: every kind of mistake is reported with its line", "[vsebuild][buildfile]")
{
    vsebuild::BuildFile file;
    const auto problems = ParseProblems("frobnicate = 1\n"
                                        "kind = library program\n"
                                        "unity = maybe\n"
                                        "platforms = linux beos\n"
                                        "links_3 = x\n"
                                        "[gadget.x]\n"
                                        "sources = y\n"
                                        "[flavor.msan]\n"
                                        "defines = Z\n"
                                        "[step.gen]\n"
                                        "sources = a.cpp\n"
                                        "this line is not a key\n",
                                        &file);
    REQUIRE(problems.Size() == 9);
    CHECK(problems[0].line == 1);
    CHECK(problems[0].message.View() == StringView("unknown key 'frobnicate' at the top level"));
    CHECK(problems[1].message.View() == StringView("'kind' takes one value"));
    CHECK(problems[2].message.View() == StringView("unity is on or off, not 'maybe'"));
    CHECK(problems[3].message.View() == StringView("platforms are linux, windows or macos, not 'beos'"));
    CHECK(problems[4].message.View() == StringView("'links_N' continues a list, but there is no 'links'"));
    CHECK(problems[5].message.View() == StringView("unknown section kind 'gadget' (variant, step, test or flavor)"));
    CHECK(problems[6].message.View() == StringView("unknown flavor 'msan' (plain, asan or tsan)"));
    CHECK(problems[7].line == 11);
    CHECK(problems[7].message.View() == StringView("unknown key 'sources' in a [step] section"));
    CHECK(problems[8].line == 12);  // the config parser's own error comes in line order with the others
    CHECK(problems[8].message.View() == StringView("expected key = value"));
    CHECK_FALSE(file.starts_with_comment);
}

TEST_CASE("Build file: a gap in a continued list and a repeated key", "[vsebuild][buildfile]")
{
    vsebuild::BuildFile file;
    const auto problems = ParseProblems("# x\nsources = a.cpp\nsources_3 = c.cpp\nunity = on\nunity = off\n", &file);
    REQUIRE(problems.Size() == 2);
    CHECK(problems[0].line == 3);
    CHECK_FALSE(problems[0].warning);
    CHECK(problems[0].message.View() ==
          StringView("'sources_3' follows no 'sources_2' (the parts of a list are numbered without gaps)"));
    CHECK(problems[1].line == 5);
    CHECK(problems[1].warning);  // the config parser's repeated key stays a warning
    const vsebuild::BuildSection::Value* sources = file.top.Find("sources");
    REQUIRE(sources != nullptr);
    CHECK(sources->items.Size() == 1);
}

TEST_CASE("Scan: the fixture tree for Linux is described as expected", "[vsebuild][scan]")
{
    const vsebuild::TargetSet set = ScanFixtureFor(vsebuild::Platform::Linux);
    CompareDescription(vsebuild::DescribeTargets(set), "expected-linux.txt");
}

TEST_CASE("Scan: the fixture tree for Windows is described as expected", "[vsebuild][scan]")
{
    const vsebuild::TargetSet set = ScanFixtureFor(vsebuild::Platform::Windows);
    CompareDescription(vsebuild::DescribeTargets(set), "expected-windows.txt");
}

TEST_CASE("Scan: the fixture tree for macOS x86-64 is described as expected", "[vsebuild][scan]")
{
    const vsebuild::TargetSet set = ScanFixtureFor(vsebuild::Platform::Macos, vsebuild::TargetArch::X64);
    CompareDescription(vsebuild::DescribeTargets(set), "expected-macos-x64.txt");
}

TEST_CASE("Scan: the fixture tree for macOS arm64 is described as expected", "[vsebuild][scan]")
{
    const vsebuild::TargetSet set = ScanFixtureFor(vsebuild::Platform::Macos, vsebuild::TargetArch::Arm64);
    CompareDescription(vsebuild::DescribeTargets(set), "expected-macos-arm64.txt");
}

TEST_CASE("Scan: processor keys and the architectures filter follow the tree's processor", "[vsebuild][scan]")
{
    auto find = [](const vsebuild::TargetSet& set, StringView name) -> const vsebuild::Target*
    {
        for (const vsebuild::Target& t : set.targets)
        {
            if (t.name.View() == name)
            {
                return &t;
            }
        }
        return nullptr;
    };
    auto has = [](const List<Text>& list, StringView item)
    {
        for (const Text& t : list)
        {
            if (t.View() == item)
            {
                return true;
            }
        }
        return false;
    };
    const vsebuild::TargetSet x64 = ScanFixtureFor(vsebuild::Platform::Macos, vsebuild::TargetArch::X64);
    const vsebuild::Target* lib = find(x64, "arch_lib");
    REQUIRE(lib != nullptr);
    CHECK(has(lib->defines, "ARCH_X64=1"));
    CHECK_FALSE(has(lib->defines, "ARCH_ARM64=1"));
    CHECK(has(lib->options, "-mfma"));
    CHECK_FALSE(has(lib->options, "-mcpu=native"));
    CHECK(find(x64, "arm_only") == nullptr);  // `architectures = arm64`: not in an x86-64 tree
    const vsebuild::Target* uni = find(x64, "arch_uni");
    REQUIRE(uni != nullptr);
    CHECK(uni->universal);
    CHECK(uni->dsym == 1);

    const vsebuild::TargetSet arm = ScanFixtureFor(vsebuild::Platform::Macos, vsebuild::TargetArch::Arm64);
    lib = find(arm, "arch_lib");
    REQUIRE(lib != nullptr);
    CHECK(has(lib->defines, "ARCH_ARM64=1"));
    CHECK_FALSE(has(lib->defines, "ARCH_X64=1"));
    CHECK(has(lib->options, "-mcpu=native"));
    CHECK_FALSE(has(lib->options, "-mfma"));
    CHECK(find(arm, "arm_only") != nullptr);

    // A key of the platform and processor is not another platform's: Linux reads neither macos_x64_ nor macos_arm64_.
    const vsebuild::TargetSet linux_set = ScanFixtureFor(vsebuild::Platform::Linux, vsebuild::TargetArch::X64);
    lib = find(linux_set, "arch_lib");
    REQUIRE(lib != nullptr);
    CHECK(has(lib->defines, "ARCH_X64=1"));
    CHECK_FALSE(has(lib->options, "-mfma"));
}

TEST_CASE("Scan: a build file for another platform in a directory without a target here is not an error",
          "[vsebuild][scan]")
{
    for (const vsebuild::Platform platform : {vsebuild::Platform::Linux, vsebuild::Platform::Windows})
    {
        const vsebuild::TargetSet set = ScanFixtureFor(platform);
        bool named = false;  // the fixture's tests/bad has planted problems: none may be about game/onlymac
        for (const vsebuild::ScanProblem& problem : set.problems)
        {
            named = named || problem.message.View().Contains("onlymac");
        }
        CHECK_FALSE(named);
    }
}

TEST_CASE("Build file: the processor keys, universal, dsym and architectures are known", "[vsebuild][buildfile]")
{
    vsebuild::BuildFile file;
    CHECK(ParseProblems("x64_defines = A=1\narm64_options = -O1\nmacos_x64_options = -mfma\nmacos_arm64_defines = B=1\n"
                        "universal = on\ndsym = off\narchitectures = x64 arm64\nmacos_test_env = A=B\n",
                        &file)
              .Size() == 0);
    CHECK(ParseProblems("universal = maybe\n", &file).Size() == 1);
    CHECK(ParseProblems("dsym = yes\n", &file).Size() == 1);
    CHECK(ParseProblems("architectures = ppc\n", &file).Size() == 1);
}

TEST_CASE("Build file: a flavor section takes options, and a key it does not know is an error", "[vsebuild][buildfile]")
{
    vsebuild::BuildFile file;
    CHECK(ParseProblems("[flavor.asan]\noptions = -fno-sanitize=undefined\n", &file).Size() == 0);
    const List<vsebuild::BuildFileProblem> problems = ParseProblems("[flavor.asan]\nsources = x.c\n", &file);
    REQUIRE(problems.Size() == 1);
    CHECK(problems[0].message.View().Contains("sources"));
}

TEST_CASE("Explain: a target, a source, a directory and nothing", "[vsebuild][scan]")
{
    const vsebuild::TargetSet set = ScanFixtureFor(vsebuild::Platform::Linux);
    Text out(vse::HeapAllocator::Default());
    CHECK(vsebuild::Explain(set, "gfx2", &out));
    CHECK(out.View().Find("link: core  <- engine/gfx/gfx.cpp:2 includes \"core/core.h\"") != out.Length());
    out = vsebuild::MakeText("");
    CHECK(vsebuild::Explain(set, "game/demo/helper.cpp", &out));
    CHECK(out.View().StartsWith("game/demo/helper.cpp is compiled by library demo_lib"));
    out = vsebuild::MakeText("");
    CHECK(vsebuild::Explain(set, "game", &out));
    CHECK(out.View().Find("program multi") != out.Length());
    out = vsebuild::MakeText("");
    CHECK_FALSE(vsebuild::Explain(set, "nothing/here", &out));
    CHECK(out.View().StartsWith("nothing matches 'nothing/here'"));
}

TEST_CASE("a test section with a script runs it with bash and needs no program target", "[scan]")
{
    const vsebuild::TargetSet set = ScanFixtureFor(vsebuild::Platform::Linux);
    const vsebuild::TestSpec* script = nullptr;
    for (const vsebuild::TestSpec& t : set.tests)
    {
        if (t.name.View() == StringView("plat_script"))
        {
            script = &t;
        }
    }
    REQUIRE(script != nullptr);
    CHECK(script->program_path.View() == StringView("/bin/bash"));
    REQUIRE(script->arguments.Size() == 3);
    CHECK(script->arguments[0].View() == StringView("${dir}/run.sh"));
    CHECK(script->arguments[1].View() == StringView("one"));
    CHECK(script->arguments[2].View() == StringView("two"));
}
