// `vsebuild vscode`: the entries and their merge into a person's own tasks.json and launch.json.
#include "editor/vscode.h"

#include <catch2/catch_test_macros.hpp>

namespace
{

using vsebuild::Concat;
using vsebuild::MakeText;
using vsebuild::Text;

bool VscodeHas(const Text& text, const char* needle)
{
    const vse::StringView view = text.View();
    return view.Find(vse::StringView(needle)) != view.Length();
}

vsebuild::VscodeRequest VscodeRequestFor(vsebuild::Platform platform)
{
    vsebuild::VscodeRequest request;
    request.root = MakeText("/src/re");
    request.build_dir = MakeText("/src/re/build/vse-linux");
    request.tool = MakeText("/src/re/build/linux/tools/vsebuild/vsebuild");
    request.platform = platform;
    vsebuild::VscodeProgram program;
    program.name = MakeText("host_c");
    program.directory = MakeText("/src/re/build/vse-linux/tests/engine_library");
    program.path = MakeText("/src/re/build/vse-linux/tests/engine_library/host_c");
    request.programs.Push(vse::Move(program));
    vsebuild::VscodeProgram outside;
    outside.name = MakeText("elsewhere");
    outside.directory = MakeText("/opt/out");
    outside.path = MakeText("/opt/out/elsewhere");
    request.programs.Push(vse::Move(outside));
    return request;
}

}  // namespace

TEST_CASE("vscode: tasks build, test the current phase and test what changed", "[vsebuild][vscode]")
{
    const Text tasks = vsebuild::VscodeTaskEntries(VscodeRequestFor(vsebuild::Platform::Linux));
    CHECK(VscodeHas(tasks, "\"label\": \"vsebuild: build\""));
    CHECK(VscodeHas(tasks, "\"label\": \"vsebuild: test the current phase\""));
    CHECK(VscodeHas(tasks, "\"label\": \"vsebuild: test what changed\""));
    CHECK(VscodeHas(tasks, "\"command\": \"${workspaceFolder}/build/linux/tools/vsebuild/vsebuild\""));
    CHECK(VscodeHas(tasks,
                    "\"args\": [\"test\", \"--affected\", \"--build-dir\", \"${workspaceFolder}/build/vse-linux\"]"));
    CHECK(VscodeHas(tasks, "\"isDefault\": true"));
}

TEST_CASE("vscode: a launch entry per program, with the debugger of the platform", "[vsebuild][vscode]")
{
    const Text linux_launch = vsebuild::VscodeLaunchEntries(VscodeRequestFor(vsebuild::Platform::Linux));
    CHECK(VscodeHas(linux_launch, "\"name\": \"vsebuild: host_c\""));
    CHECK(VscodeHas(linux_launch, "\"type\": \"cppdbg\""));
    CHECK(VscodeHas(linux_launch, "\"MIMode\": \"gdb\""));
    CHECK(VscodeHas(linux_launch, "\"program\": \"${workspaceFolder}/build/vse-linux/tests/engine_library/host_c\""));
    CHECK(VscodeHas(linux_launch, "\"cwd\": \"${workspaceFolder}/build/vse-linux/tests/engine_library\""));
    // A program outside the tree keeps its absolute path.
    CHECK(VscodeHas(linux_launch, "\"program\": \"/opt/out/elsewhere\""));
    CHECK(
        VscodeHas(vsebuild::VscodeLaunchEntries(VscodeRequestFor(vsebuild::Platform::Macos)), "\"MIMode\": \"lldb\""));
    const Text windows_launch = vsebuild::VscodeLaunchEntries(VscodeRequestFor(vsebuild::Platform::Windows));
    CHECK(VscodeHas(windows_launch, "\"type\": \"cppvsdbg\""));
    CHECK_FALSE(VscodeHas(windows_launch, "MIMode"));
}

TEST_CASE("vscode: no file makes a whole one; the entries sit between the two marker lines", "[vsebuild][vscode]")
{
    Text merged = MakeText("");
    Text error = MakeText("");
    REQUIRE(
        vsebuild::MergeVscodeFile(MakeText(""), "tasks", MakeText("        {\"label\": \"a\"},\n"), &merged, &error));
    CHECK(VscodeHas(merged, "\"version\": \"2.0.0\""));
    CHECK(VscodeHas(merged, "\"tasks\": ["));
    CHECK(VscodeHas(merged, vsebuild::kVscodeBegin));
    CHECK(VscodeHas(merged, vsebuild::kVscodeEnd));
    REQUIRE(vsebuild::MergeVscodeFile(MakeText("\n"), "configurations", MakeText(""), &merged, &error));
    CHECK(VscodeHas(merged, "\"version\": \"0.2.0\""));
}

TEST_CASE("vscode: the person's own entries stay, before and after the block, and a second merge changes nothing more",
          "[vsebuild][vscode]")
{
    const Text own = MakeText(
        "{\n    // the tasks of mine: \"tasks\": [ not this one\n    \"version\": \"2.0.0\",\n    \"tasks\": [\n"
        "        {\"label\": \"mine\"}\n    ]\n}\n");
    Text first = MakeText("");
    Text error = MakeText("");
    REQUIRE(vsebuild::MergeVscodeFile(own, "tasks", MakeText("        {\"label\": \"one\"},\n"), &first, &error));
    CHECK(VscodeHas(first, "// the tasks of mine"));
    CHECK(VscodeHas(first, "{\"label\": \"mine\"}"));
    CHECK(VscodeHas(first, "{\"label\": \"one\"}"));
    // The block is first in the array: the person's entry follows the end marker.
    CHECK(first.View().Find("{\"label\": \"one\"}") < first.View().Find("{\"label\": \"mine\"}"));
    Text second = MakeText("");
    REQUIRE(vsebuild::MergeVscodeFile(first, "tasks", MakeText("        {\"label\": \"two\"},\n"), &second, &error));
    CHECK_FALSE(VscodeHas(second, "\"one\""));
    CHECK(VscodeHas(second, "{\"label\": \"two\"}"));
    CHECK(VscodeHas(second, "{\"label\": \"mine\"}"));
    Text third = MakeText("");
    REQUIRE(vsebuild::MergeVscodeFile(second, "tasks", MakeText("        {\"label\": \"two\"},\n"), &third, &error));
    CHECK(third.View() == second.View());
}

TEST_CASE("vscode: a file without the array gets it, one with one marker line is refused and left alone",
          "[vsebuild][vscode]")
{
    Text merged = MakeText("");
    Text error = MakeText("");
    REQUIRE(vsebuild::MergeVscodeFile(MakeText("{ \"version\": \"2.0.0\" }\n"), "tasks",
                                      MakeText("        {\"label\": \"a\"},\n"), &merged, &error));
    CHECK(VscodeHas(merged, "\"version\": \"2.0.0\""));
    CHECK(VscodeHas(merged, "\"tasks\": ["));
    CHECK(merged.View().Find("\"tasks\"") < merged.View().Find("\"version\""));
    // A second merge now finds the block.
    Text again = MakeText("");
    REQUIRE(vsebuild::MergeVscodeFile(merged, "tasks", MakeText("        {\"label\": \"b\"},\n"), &again, &error));
    CHECK_FALSE(VscodeHas(again, "\"a\""));
    CHECK(VscodeHas(again, "\"b\""));
    // No object, or a "tasks" that is not an array: refused.
    CHECK_FALSE(vsebuild::MergeVscodeFile(MakeText("[1]\n"), "tasks", MakeText(""), &merged, &error));
    CHECK(VscodeHas(error, "\"tasks\": ["));
    CHECK_FALSE(vsebuild::MergeVscodeFile(MakeText("{\"tasks\": {}}\n"), "tasks", MakeText(""), &merged, &error));
    const Text half = Concat({"{\"tasks\": [\n", vsebuild::kVscodeBegin, "\n]}\n"});
    CHECK_FALSE(vsebuild::MergeVscodeFile(half, "tasks", MakeText(""), &merged, &error));
    CHECK(VscodeHas(error, "marker"));
}
