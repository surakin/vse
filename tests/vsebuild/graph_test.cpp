// The module map, the include scanner and the dependency check (tools/vsebuild/graph), shared by the build tool and the
// module_deps_check gate. The check runs on the gate's own fixture trees (tools/module_deps_check/fixtures).
#include "graph/deps_check.h"
#include "graph/include_scan.h"
#include "graph/module_map.h"

#include "io/file.h"
#include "io/path.h"

#include <catch2/catch_test_macros.hpp>
#include "build_defs.h"
#include "build_paths.h"

namespace
{

using vse::StringView;
using vsebuild::List;
using vsebuild::Text;

vse::io::Path FixtureDir()
{
    return vse::io::Path(StringView(vse::build_paths::VSEBUILD_DEPS_FIXTURE_DIR));
}

Text ReadFixture(StringView rel)
{
    List<vse::u8> bytes;
    REQUIRE(vse::io::ReadFile(FixtureDir().Join(rel), &bytes).Ok());
    return vsebuild::MakeText(StringView(reinterpret_cast<const char*>(bytes.Data()), bytes.Size()));
}

vsebuild::DepsReport CheckFixture(StringView tree)
{
    vsebuild::ModuleMap map;
    map.Parse(ReadFixture("modules.txt").View(), "modules.txt");
    REQUIRE(map.Errors().Size() == 0);
    Text allow_path = vsebuild::MakeText(tree);
    allow_path.Append("/allowlist.txt");
    const Text allow = ReadFixture(allow_path.View());
    vsebuild::DepsReport report;
    Text error(vse::HeapAllocator::Default());
    REQUIRE(vsebuild::RunDepsCheck(FixtureDir().Join(tree), map, allow.View(), 0, &report, &error));
    return report;
}

bool HasProblem(const vsebuild::DepsReport& report, StringView text)
{
    for (const Text& p : report.problems)
    {
        if (p.View() == text)
        {
            return true;
        }
    }
    return false;
}

}  // namespace

TEST_CASE("Module map: every directive is read, and a bad line is reported with its line number", "[vsebuild][graph]")
{
    vsebuild::ModuleMap map;
    map.Parse("# comment\n"
              "scan engine   # trailing comment\n"
              "include-dir engine\n"
              "module engine/low/ low 1\n"
              "module engine/low/special.h special -2\n"
              "layer ghost 7\n"
              "allow a b\n"
              "forbid c d\n"
              "same-layer-ok 14\n"
              "platform-dir engine/low/linux/ engine/low/,tools/x/\n"
              "target low_lib low\n"
              "syslib PkgConfig::X low\n"
              "system-include wayland-*.h\n"
              "platform-header X11/*\n"
              "module engine/x/ x notanumber\n"
              "scan\n"
              "frobnicate this\n",
              "modules.txt");
    REQUIRE(map.Errors().Size() == 3);
    CHECK(map.Errors()[0].View() == StringView("modules.txt:15: cannot read line: module engine/x/ x notanumber"));
    CHECK(map.Errors()[1].View() == StringView("modules.txt:16: cannot read line: scan"));
    CHECK(map.Errors()[2].View() == StringView("modules.txt:17: cannot read line: frobnicate this"));
    CHECK(map.scan_dirs.Size() == 1);
    REQUIRE(map.platform_dirs.Size() == 1);
    CHECK(map.platform_dirs[0].owners.Size() == 2);
    vsebuild::Layer layer = 0;
    CHECK(map.LayerOf("ghost", &layer));
    CHECK(layer == 7);
    CHECK(map.LayerOf("special", &layer));
    CHECK(layer == -2);
    CHECK_FALSE(map.LayerOf("nobody", &layer));
    CHECK(map.IsAllowed("a", "b"));
    CHECK_FALSE(map.IsAllowed("b", "a"));
    CHECK(map.IsForbidden("c", "d"));
    CHECK(map.IsSameLayerOk(14));
    CHECK(map.IsSystemInclude("wayland-client-protocol.h"));
    CHECK_FALSE(map.IsSystemInclude("engine/wayland-client.h"));
    CHECK(map.IsPlatformHeader("X11/Xlib.h"));
    CHECK_FALSE(map.IsPlatformHeader("X11"));
}

TEST_CASE("Module map: the longest module path wins, and a file path only maps itself", "[vsebuild][graph]")
{
    vsebuild::ModuleMap map;
    map.Parse("module engine/ engine 1\n"
              "module engine/foundation/ foundation 0\n"
              "module engine/foundation/os/command_line.h os_services 5\n"
              "module engine/foundation/os/ os 1\n",
              "modules.txt");
    REQUIRE(map.Errors().Size() == 0);
    CHECK(map.MapPath("engine/foundation/os/command_line.h")->module.View() == StringView("os_services"));
    CHECK(map.MapPath("engine/foundation/os/command_line.hpp")->module.View() == StringView("os"));
    CHECK(map.MapPath("engine/foundation/os/linux/os.cpp")->module.View() == StringView("os"));
    CHECK(map.MapPath("engine/foundation/types.h")->module.View() == StringView("foundation"));
    CHECK(map.MapPath("engine/rhi/rhi.h")->module.View() == StringView("engine"));
    CHECK(map.MapPath("engineering/x.h") == nullptr);
    CHECK(map.MapPath("game/main.cpp") == nullptr);
}

TEST_CASE("Include scanning: what counts as an include line", "[vsebuild][graph]")
{
    List<vsebuild::IncludeLine> includes;
    vsebuild::ScanIncludes("#include \"a.h\"\n"
                           "  #  include   <b/c.h>   // trailing\n"
                           "// #include \"commented.h\"\n"
                           "const char* s = \"#include \\\"in_string.h\\\"\";\n"
                           "#if 0\n"
                           "#include \"inside_if0.h\"\n"
                           "#endif\n"
                           "#import \"objc.h\"\n"
                           "#include \"\"\n"
                           "#include \"unterminated.h\n"
                           "#include MACRO_NAME\n"
                           "#define X \\\n"
                           "#include \"after_continuation.h\"\r\n",
                           &includes);
    REQUIRE(includes.Size() == 5);
    CHECK(includes[0].line == 1);
    CHECK(includes[0].path.View() == StringView("a.h"));
    CHECK_FALSE(includes[0].angled);
    CHECK(includes[1].line == 2);
    CHECK(includes[1].angled);
    CHECK(includes[1].path.View() == StringView("b/c.h"));
    CHECK(includes[2].path.View() ==
          StringView("inside_if0.h"));  // #if 0 is not interpreted: the edge exists somewhere
    CHECK(includes[3].path.View() == StringView("objc.h"));
    CHECK(includes[4].line == 13);  // a continuation is not followed: the next line is its own line
    CHECK(includes[4].path.View() == StringView("after_continuation.h"));
}

TEST_CASE("Include scanning: the line a violation is reported on", "[vsebuild][graph]")
{
    const StringView text = "// x\n#include \"other.h\"\n  #include  \"mid/b.h\"\n#include <windows.h>\n";
    CHECK(vsebuild::FindIncludeLine(text, "mid/b.h", false) == 3);
    CHECK(vsebuild::FindIncludeLine(text, "windows.h", true) == 4);
    CHECK(vsebuild::FindIncludeLine(text, "windows.h", false) == 0);
    CHECK(vsebuild::FindIncludeLine(text, "b.h", false) == 0);
}

TEST_CASE("Include resolution: a path the listing of a tree lacks is absent without asking the file system",
          "[vsebuild][graph]")
{
    // `clean/allowlist.txt` is on disk but not in the (empty) listing of `clean`: absent, the file system is not asked.
    vsebuild::ListedTrees listed(false);
    listed.AddRoot("clean");
    CHECK(listed.CertainlyAbsent("clean/allowlist.txt"));
    // What the listing cannot answer is asked: a `..` or `.` part, a `fixtures` directory, a directory outside.
    CHECK_FALSE(listed.CertainlyAbsent("clean/../clean/allowlist.txt"));
    CHECK_FALSE(listed.CertainlyAbsent("clean/./allowlist.txt"));
    CHECK_FALSE(listed.CertainlyAbsent("clean/fixtures/allowlist.txt"));
    CHECK_FALSE(listed.CertainlyAbsent("allowed/allowlist.txt"));
    CHECK_FALSE(listed.CertainlyAbsent("clean"));  // the directory itself is not a file of the listing
    CHECK_FALSE(listed.CertainlyAbsent("cleaner/allowlist.txt"));
    // An entry of the listing that is a prefix of the path is a link to a directory the listing did not enter: asked.
    listed.AddFile("clean/link");
    CHECK_FALSE(listed.CertainlyAbsent("clean/link/x.h"));
    CHECK(listed.CertainlyAbsent("clean/linked/x.h"));

    const vse::io::Path root = FixtureDir();
    Text out = vsebuild::MakeText("");
    List<Text> dirs;
    vsebuild::IncludeAnswers answers(vse::HeapAllocator::Default());
    CHECK_FALSE(vsebuild::ResolveInclude(root, "clean/x.cpp", "allowlist.txt", dirs, &out, &answers, &listed));
    CHECK(vsebuild::ResolveInclude(root, "clean/x.cpp", "allowlist.txt", dirs, &out, &answers, nullptr));  // asked
    CHECK(out.View() == StringView("clean/allowlist.txt"));
    vsebuild::IncludeAnswers fresh(vse::HeapAllocator::Default());
    CHECK(vsebuild::ResolveInclude(root, "clean/x.cpp", "../clean/allowlist.txt", dirs, &out, &fresh, &listed));
    vsebuild::IncludeAnswers outside(vse::HeapAllocator::Default());
    CHECK(vsebuild::ResolveInclude(root, "allowed/x.cpp", "../clean/allowlist.txt", dirs, &out, &outside, &listed));
    // A listed file is found through the answers.
    vsebuild::IncludeAnswers listed_answers(vse::HeapAllocator::Default());
    listed_answers.Insert(vsebuild::MakeText("clean/allowlist.txt"), true);
    CHECK(vsebuild::ResolveInclude(root, "clean/x.cpp", "allowlist.txt", dirs, &out, &listed_answers, &listed));
}

TEST_CASE("Include resolution: where the file system ignores case, another spelling of a listed file is asked",
          "[vsebuild][graph]")
{
    vsebuild::ListedTrees folding(true);
    folding.AddRoot("engine");
    folding.AddFile("engine/Foo/Bar.h");
    CHECK_FALSE(folding.CertainlyAbsent("engine/foo/bar.h"));
    CHECK_FALSE(folding.CertainlyAbsent("engine/FOO/BAR.H"));
    CHECK(folding.CertainlyAbsent("engine/foo/baz.h"));
    vsebuild::ListedTrees exact(false);
    exact.AddRoot("engine");
    exact.AddFile("engine/Foo/Bar.h");
    CHECK(exact.CertainlyAbsent("engine/foo/bar.h"));
}

TEST_CASE("Dependency check: a clean tree has its edges and no problem", "[vsebuild][graph]")
{
    const vsebuild::DepsReport report = CheckFixture("clean");
    CHECK(report.problems.Size() == 0);
    CHECK(report.edge_total == 2);
}

TEST_CASE("Dependency check: an upward include names the file and line that make it", "[vsebuild][graph]")
{
    const vsebuild::DepsReport report = CheckFixture("upward");
    CHECK(HasProblem(report, "upward include: low (1) -> mid (2): engine/low/a.h:3"));
}

TEST_CASE("Dependency check: a cycle lists every module on it", "[vsebuild][graph]")
{
    const vsebuild::DepsReport report = CheckFixture("cycle");
    CHECK(HasProblem(report, "cycle: these modules reach themselves through includes or links: mid, mid2"));
}

TEST_CASE("Dependency check: an allow-list entry is used, a stale one is reported", "[vsebuild][graph]")
{
    CHECK(CheckFixture("allowed").problems.Size() == 0);
    CHECK(HasProblem(CheckFixture("stale"),
                     "stale allow-list entry: edge low -> mid (no such violation any more; delete the line)"));
}

TEST_CASE("Dependency check: an include through a missing directory does not resolve, as for the compiler",
          "[vsebuild][graph]")
{
    // game/prog/main.cpp includes "ghost/../mid/b.h": folded as text it is engine/mid/b.h, but engine/ghost does not
    // exist, so the compiler cannot open it and neither may the gate.
    // Windows folds `ghost/..` before it looks, so there the compiler opens the header, and the gate (asking the same
    // file system) resolves it as well.
    const vsebuild::DepsReport report = CheckFixture("unresolved");
    const bool unresolved = HasProblem(
        report, "unresolved include \"ghost/../mid/b.h\" in game/prog/main.cpp (not found in the file's "
                "directory or the include-dir list, and not a system-include)");
#if ENGINE_PLATFORM_WINDOWS
    CHECK_FALSE(unresolved);
#else
    CHECK(unresolved);
#endif
}

TEST_CASE("Dependency check: a root that does not exist cannot be checked", "[vsebuild][graph]")
{
    vsebuild::ModuleMap map;
    map.Parse("scan engine\nmodule engine/ e 1\n", "modules.txt");
    vsebuild::DepsReport report;
    Text error(vse::HeapAllocator::Default());
    CHECK_FALSE(vsebuild::RunDepsCheck(FixtureDir().Join("no_such_tree"), map, "", 0, &report, &error));
    CHECK(error.View().Find("is not a directory") != error.Length());
}
