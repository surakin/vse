// The test runner of vsebuild: the regular expressions of the label filters, the phase map, Catch2's listing, the
// marker items, and running tests (exit codes, skips, will_fail, timeouts, locks).
#include "exec/files.h"
#include "test/catalog.h"
#include "test/phase_map.h"
#include "test/regex.h"
#include "test/runner.h"

#include "io/file_system.h"
#include "io/path.h"
#include "os/os.h"

#include <catch2/catch_test_macros.hpp>
#include "build_paths.h"

namespace
{

using vsebuild::MakeText;
using vsebuild::Text;

bool Matches(const char* pattern, const char* text)
{
    vsebuild::Regex re;
    Text error = MakeText("");
    REQUIRE(re.Compile(pattern, &error));
    return re.Search(text);
}

bool Rejects(const char* pattern)
{
    vsebuild::Regex re;
    Text error = MakeText("");
    return !re.Compile(pattern, &error) && error.Length() > 0;
}

}  // namespace

TEST_CASE("vsebuild test: a regular expression is searched anywhere", "[vsebuild]")
{
    CHECK(Matches("phase3", "phase3"));
    CHECK(Matches("phase3", "xphase3y"));
    CHECK_FALSE(Matches("phase3", "phase13"));
    CHECK(Matches("^phase3$", "phase3"));
    CHECK_FALSE(Matches("^phase3$", "phase30"));
    CHECK_FALSE(Matches("^phase3$", "xphase3"));
    CHECK(Matches("asan|tsan", "tsan"));
    CHECK_FALSE(Matches("asan|tsan", "plain"));
    CHECK(Matches("^phase(1|2)[0-9]$", "phase17"));
    CHECK_FALSE(Matches("^phase(1|2)[0-9]$", "phase37"));
    CHECK(Matches("ab*c", "ac"));
    CHECK(Matches("ab*c", "abbbc"));
    CHECK_FALSE(Matches("ab+c", "ac"));
    CHECK(Matches("ab+c", "abc"));
    CHECK(Matches("ab?c", "ac"));
    CHECK(Matches("a.c", "a-c"));
    CHECK_FALSE(Matches("a.c", "ac"));
    CHECK(Matches("[a-c]x", "bx"));
    CHECK_FALSE(Matches("[a-c]x", "dx"));
    CHECK(Matches("[^a-c]x", "dx"));
    CHECK_FALSE(Matches("[^a-c]x", "bx"));
    CHECK(Matches("a\\.b", "a.b"));
    CHECK_FALSE(Matches("a\\.b", "axb"));
    CHECK(Matches("", "anything"));
    CHECK(Matches("(ab)+$", "xxabab"));
    CHECK_FALSE(Matches("(ab)+$", "xxaba"));
    CHECK(Matches("a|", "b"));
}

TEST_CASE("vsebuild test: a pattern that is not an expression is refused with a reason", "[vsebuild]")
{
    CHECK(Rejects("(ab"));
    CHECK(Rejects("ab)"));
    CHECK(Rejects("[ab"));
    CHECK(Rejects("*a"));
    CHECK(Rejects("a|+"));
    CHECK(Rejects("ab\\"));
}

TEST_CASE("vsebuild test: the phase map gives a file or a test its phase", "[vsebuild]")
{
    vsebuild::PhaseMap map;
    Text error = MakeText("");
    REQUIRE(map.Parse("# a comment\n"
                      "tests/foundation/log_test.cpp   3   # trailing comment\n"
                      "tests/types/*_test.cpp          10\n"
                      "tests/debug/                    7\n"
                      "tests/debug/special_test.cpp    7\n"
                      "test:engine_*_planted           13\n"
                      "testopt:shader_*                4\n"
                      "flavors 7 plain,asan\n",
                      &error));
    vse::u32 phase = 99;
    CHECK(map.LookupFile("tests/foundation/log_test.cpp", &phase) == vsebuild::PhaseLookup::Found);
    CHECK(phase == 3);
    CHECK(map.LookupFile("tests/types/span_test.cpp", &phase) == vsebuild::PhaseLookup::Found);
    CHECK(phase == 10);
    // `*` stays within one path segment.
    CHECK(map.LookupFile("tests/types/sub/span_test.cpp", &phase) == vsebuild::PhaseLookup::Missing);
    // A trailing slash is the whole subtree; two patterns with one phase agree.
    CHECK(map.LookupFile("tests/debug/a/b/c.cpp", &phase) == vsebuild::PhaseLookup::Found);
    CHECK(phase == 7);
    CHECK(map.LookupFile("tests/debug/special_test.cpp", &phase) == vsebuild::PhaseLookup::Found);
    CHECK(map.LookupFile("tests/other/x.cpp", &phase) == vsebuild::PhaseLookup::Missing);
    // A test pattern's `*` takes any characters, `/` too; files and tests are looked up apart.
    CHECK(map.LookupTest("engine_dup_singletons_planted", &phase) == vsebuild::PhaseLookup::Found);
    CHECK(phase == 13);
    CHECK(map.LookupTest("shader_a/b", &phase) == vsebuild::PhaseLookup::Found);
    CHECK(phase == 4);
    CHECK(map.LookupTest("tests/debug/special_test.cpp", &phase) == vsebuild::PhaseLookup::Missing);
}

TEST_CASE("vsebuild test: a phase map with two phases for one subject, or a line it cannot read, is an error",
          "[vsebuild]")
{
    vsebuild::PhaseMap map;
    Text error = MakeText("");
    REQUIRE(map.Parse("tests/a/ 1\ntests/a/x_test.cpp 2\n", &error));
    vse::u32 phase = 0;
    CHECK(map.LookupFile("tests/a/x_test.cpp", &phase) == vsebuild::PhaseLookup::Conflict);
    CHECK(map.LookupFile("tests/a/y_test.cpp", &phase) == vsebuild::PhaseLookup::Found);
    CHECK_FALSE(map.Parse("tests/a/ one\n", &error));
    CHECK(error.View().Contains("phases.txt:1"));
    CHECK_FALSE(map.Parse("tests/a/\n", &error));
}

TEST_CASE("vsebuild test: a Catch2 listing gives names, tags and source locations", "[vsebuild]")
{
    const char* xml = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                      "<MatchingTests>\n"
                      "  <TestCase>\n"
                      "    <Name>Span: bytes &amp; &lt;text&gt;</Name>\n"
                      "    <ClassName/>\n"
                      "    <Tags>[span][types]</Tags>\n"
                      "    <SourceInfo>\n"
                      "      <File>/src/tests/types/span_test.cpp</File>\n"
                      "      <Line>98</Line>\n"
                      "    </SourceInfo>\n"
                      "  </TestCase>\n"
                      "  <TestCase>\n"
                      "    <Name>No tags</Name>\n"
                      "    <ClassName/>\n"
                      "    <Tags/>\n"
                      "    <SourceInfo>\n"
                      "      <File>/src/tests/types/b_test.cpp</File>\n"
                      "      <Line>7</Line>\n"
                      "    </SourceInfo>\n"
                      "  </TestCase>\n"
                      "</MatchingTests>\n";
    vsebuild::List<vsebuild::ListedCase> cases;
    Text error = MakeText("");
    REQUIRE(vsebuild::ParseCatchList(xml, &cases, &error));
    REQUIRE(cases.Size() == 2);
    CHECK(cases[0].name.View() == "Span: bytes & <text>");
    REQUIRE(cases[0].tags.Size() == 2);
    CHECK(cases[0].tags[0].View() == "span");
    CHECK(cases[0].tags[1].View() == "types");
    CHECK(cases[0].file.View() == "/src/tests/types/span_test.cpp");
    CHECK(cases[0].line == 98);
    CHECK(cases[1].tags.Size() == 0);
    CHECK(cases[1].line == 7);
    CHECK_FALSE(vsebuild::ParseCatchList("not a listing", &cases, &error));
    CHECK_FALSE(
        vsebuild::ParseCatchList("<MatchingTests><TestCase><Name>x</Name></TestCase></MatchingTests>", &cases, &error));
}

TEST_CASE("vsebuild test: a character beyond the basic plane in a name is read whole", "[vsebuild]")
{
    const char* xml = "<MatchingTests><TestCase><Name>smile &#x1F600; and &#233;</Name><Tags/>"
                      "<SourceInfo><File>/f.cpp</File><Line>1</Line></SourceInfo></TestCase></MatchingTests>";
    vsebuild::List<vsebuild::ListedCase> cases;
    Text error = MakeText("");
    REQUIRE(vsebuild::ParseCatchList(xml, &cases, &error));
    REQUIRE(cases.Size() == 1);
    CHECK(cases[0].name.View() == "smile \xF0\x9F\x98\x80 and \xC3\xA9");
}

TEST_CASE("vsebuild test: a named target that is not a test target is an error, and tests wait at most 1500 s",
          "[vsebuild]")
{
    vsebuild::TargetSet set;
    vsebuild::CatalogRequest request;
    request.set = &set;
    request.targets.Push(MakeText("no_such_tests"));
    vsebuild::Catalog catalog;
    Text error = MakeText("");
    CHECK_FALSE(vsebuild::BuildCatalog(request, &catalog, &error));
    CHECK(error.View().Contains("no_such_tests is not a test target"));
    CHECK(vsebuild::TestItem().timeout_seconds == 1500);
}

TEST_CASE("vsebuild test: a case's name is escaped as Catch2's test spec reads it", "[vsebuild]")
{
    CHECK(vsebuild::CatchSpecEscape("plain name").View() == "plain name");
    CHECK(vsebuild::CatchSpecEscape("a, b [c] d;e\\f").View() == "a\\, b \\[c\\] d\\;e\\\\f");
}

TEST_CASE("vsebuild test: marker items set a test's labels and properties", "[vsebuild]")
{
    vsebuild::TestItem test;
    vsebuild::List<Text> items;
    for (const char* item : {"soak", "display", "timeout=600", "env=A=b", "env=C=d=e", "lock=display", "will_fail",
                             "serial", "skip_return_code=77", "pass_regex=\"x\""})
    {
        items.Push(MakeText(item));
    }
    Text error = MakeText("");
    REQUIRE(vsebuild::ApplyMarkerItems(items, &test, &error));
    REQUIRE(test.labels.Size() == 2);
    CHECK(test.labels[0].View() == "soak");
    CHECK(test.labels[1].View() == "display");
    CHECK(test.timeout_seconds == 600);
    REQUIRE(test.environment.Size() == 2);
    CHECK(test.environment[0].View() == "A=b");
    CHECK(test.environment[1].View() == "C=d=e");
    CHECK(test.lock.View() == "display");
    CHECK(test.will_fail);
    CHECK(test.serial);
    CHECK(test.skip_return_code == 77);

    // No marker: Catch2's own skip code.
    vsebuild::List<Text> none;
    vsebuild::TestItem fresh;
    REQUIRE(vsebuild::ApplyMarkerItems(none, &fresh, &error));
    CHECK(fresh.skip_return_code == 4);

    vsebuild::List<Text> bad;
    bad.Push(MakeText("timeout=soon"));
    CHECK_FALSE(vsebuild::ApplyMarkerItems(bad, &test, &error));
    CHECK(error.View().Contains("timeout"));
    vsebuild::List<Text> bad_env;
    bad_env.Push(MakeText("env=NOVALUE"));
    CHECK_FALSE(vsebuild::ApplyMarkerItems(bad_env, &test, &error));
}

TEST_CASE("vsebuild test: label filters select as -L and --label-exclude do", "[vsebuild]")
{
    vsebuild::List<Text> labels;
    labels.Push(MakeText("phase7"));
    labels.Push(MakeText("crash"));
    vsebuild::Regex phase7;
    vsebuild::Regex asan;
    vsebuild::Regex crash;
    Text error = MakeText("");
    REQUIRE(phase7.Compile("^phase7$", &error));
    REQUIRE(asan.Compile("asan", &error));
    REQUIRE(crash.Compile("crash", &error));
    CHECK(vsebuild::LabelsSelected(labels, nullptr, nullptr));
    CHECK(vsebuild::LabelsSelected(labels, &phase7, nullptr));
    CHECK_FALSE(vsebuild::LabelsSelected(labels, &asan, nullptr));
    CHECK_FALSE(vsebuild::LabelsSelected(labels, &phase7, &crash));
    CHECK(vsebuild::LabelsSelected(labels, nullptr, &asan));
}

namespace
{

// A test that runs the helper process_child with the given arguments.
vsebuild::TestItem ChildTest(const char* name, const char* mode, const char* argument)
{
    vsebuild::TestItem test;
    test.name = MakeText(name);
    test.target = MakeText("process_child");
    test.program = MakeText(vse::build_paths::PROCESS_CHILD_PATH);
    test.arguments.Push(MakeText(mode));
    test.arguments.Push(MakeText(argument));
    return test;
}

struct Run
{
    vsebuild::List<vsebuild::TestItem> tests;
    vsebuild::List<vsebuild::TestResult> results;
    vse::u64 nanoseconds = 0;

    void Go(vse::usize jobs)
    {
        vsebuild::List<vse::usize> selected;
        for (vse::usize i = 0; i < tests.Size(); ++i)
        {
            selected.Push(i);
        }
        vsebuild::RunOptions options;
        options.jobs = jobs;
        options.build_dir = vsebuild::Concat({vse::build_paths::PROCESS_TEST_TMP_DIR, "/runner"});
        Text error = MakeText("");
        const vse::u64 begin = vse::os::MonotonicTimeNanos();
        REQUIRE(vsebuild::RunTests(tests, selected, options, &results, &error));
        nanoseconds = vse::os::MonotonicTimeNanos() - begin;
        REQUIRE(results.Size() == tests.Size());
    }
};

}  // namespace

TEST_CASE("vsebuild test: exit codes are judged by the runner's rules", "[vsebuild]")
{
    Run run;
    run.tests.Push(ChildTest("passes", "exit", "0"));
    run.tests.Push(ChildTest("fails", "exit", "1"));
    run.tests.Push(ChildTest("skips", "exit", "4"));
    vsebuild::TestItem no_skip = ChildTest("four without a skip code", "exit", "4");
    no_skip.skip_return_code = -1;
    run.tests.Push(vse::Move(no_skip));
    vsebuild::TestItem expected_failure = ChildTest("fails as planned", "exit", "1");
    expected_failure.will_fail = true;
    run.tests.Push(vse::Move(expected_failure));
    vsebuild::TestItem unexpected_pass = ChildTest("passes against its will", "exit", "0");
    unexpected_pass.will_fail = true;
    run.tests.Push(vse::Move(unexpected_pass));
    vsebuild::TestItem missing = ChildTest("no such program", "exit", "0");
    missing.program = vsebuild::Concat({vse::build_paths::PROCESS_TEST_TMP_DIR, "/runner/does-not-exist"});
    run.tests.Push(vse::Move(missing));
    run.Go(3);
    CHECK(run.results[0].outcome == vsebuild::TestOutcome::Passed);
    CHECK(run.results[1].outcome == vsebuild::TestOutcome::Failed);
    CHECK(run.results[1].detail.View() == "exit code 1");
    CHECK(run.results[2].outcome == vsebuild::TestOutcome::Skipped);
    CHECK(run.results[3].outcome == vsebuild::TestOutcome::Failed);
    CHECK(run.results[4].outcome == vsebuild::TestOutcome::Passed);
    CHECK(run.results[5].outcome == vsebuild::TestOutcome::Failed);
    CHECK(run.results[6].outcome == vsebuild::TestOutcome::Failed);
    CHECK(run.results[6].detail.View().Contains("cannot start"));
    const vsebuild::Summary summary = vsebuild::Summarize(run.results);
    CHECK(summary.passed == 2);
    CHECK(summary.failed == 4);
    CHECK(summary.skipped == 1);
    CHECK_FALSE(summary.Succeeded());
}

TEST_CASE("vsebuild test: output rules judge a test by its regular expressions", "[vsebuild]")
{
    Run run;
    auto echo_with = [&run](const char* name, const char* rule, const char* pattern, bool will_fail)
    {
        vsebuild::TestItem t = ChildTest(name, "echo", "one");
        vsebuild::List<Text> items;
        items.Push(vsebuild::Concat({rule, "=\"", pattern, "\""}));
        if (will_fail)
        {
            items.Push(MakeText("will_fail"));
        }
        Text error = MakeText("");
        REQUIRE(vsebuild::ApplyMarkerItems(items, &t, &error));
        run.tests.Push(vse::Move(t));
    };
    echo_with("pass pattern matches", "pass_regex", "\\[one\\]", false);
    echo_with("pass pattern misses", "pass_regex", "nothing like it", false);
    echo_with("fail pattern matches", "fail_regex", "one", false);
    echo_with("fail pattern misses", "fail_regex", "nothing like it", false);
    echo_with("skip pattern matches", "skip_regex", "o.e", false);
    echo_with("fail pattern matches and it will fail", "fail_regex", "one", true);
    vsebuild::TestItem stub = ChildTest("stub", "exit", "1");
    vsebuild::List<Text> items;
    items.Push(MakeText("stub=\"needs the shared build\""));
    Text error = MakeText("");
    REQUIRE(vsebuild::ApplyMarkerItems(items, &stub, &error));
    run.tests.Push(vse::Move(stub));
    run.Go(3);
    CHECK(run.results[0].outcome == vsebuild::TestOutcome::Passed);
    CHECK(run.results[1].outcome == vsebuild::TestOutcome::Failed);
    CHECK(run.results[2].outcome == vsebuild::TestOutcome::Failed);
    CHECK(run.results[3].outcome == vsebuild::TestOutcome::Passed);
    CHECK(run.results[4].outcome == vsebuild::TestOutcome::Skipped);
    CHECK(run.results[5].outcome == vsebuild::TestOutcome::Passed);
    CHECK(run.results[6].outcome == vsebuild::TestOutcome::Skipped);
    CHECK(run.results[6].detail.View() == "needs the shared build");
    vsebuild::TestItem typo = ChildTest("typo", "exit", "0");
    vsebuild::List<Text> typo_items;
    typo_items.Push(MakeText("timout=30"));
    CHECK_FALSE(vsebuild::ApplyMarkerItems(typo_items, &typo, &error));
    CHECK(error.View().Contains("unknown item"));
    vsebuild::List<Text> empty_stub;
    empty_stub.Push(MakeText("stub=\"\""));
    CHECK_FALSE(vsebuild::ApplyMarkerItems(empty_stub, &typo, &error));
    vsebuild::TestItem bad = ChildTest("bad", "exit", "0");
    vsebuild::List<Text> bad_items;
    bad_items.Push(MakeText("pass_regex=\"(\""));
    CHECK_FALSE(vsebuild::ApplyMarkerItems(bad_items, &bad, &error));
}

TEST_CASE("vsebuild test: a [test.<name>] section is a test that runs a built program with arguments", "[vsebuild]")
{
    const Text build = vsebuild::Concat({vse::build_paths::PROCESS_TEST_TMP_DIR, "/program_tests"});
    REQUIRE(vsebuild::MakeDirectories(build.View()));
    const Text listing = vsebuild::Concat({"plain|child|", vse::build_paths::PROCESS_CHILD_PATH, "\n"});
    REQUIRE(vsebuild::WriteFileReplacing(vsebuild::JoinPath(build, "flavor_targets.txt").View(), listing.View()));
    vsebuild::TargetSet set;
    vsebuild::TestSpec spec;
    spec.name = MakeText("child_echoes_arguments");
    spec.dir = MakeText("tests/probe");
    spec.program = MakeText("child");
    spec.arguments.Push(MakeText("echo"));
    spec.arguments.Push(MakeText("${dir}|${build}"));
    spec.labels.Push(MakeText("extra"));
    spec.items.Push(MakeText("timeout=30"));
    set.tests.Push(vse::Move(spec));
    vsebuild::TestSpec stub;
    stub.name = MakeText("not_here");
    stub.dir = MakeText("tests/probe");
    stub.program = MakeText("absent");
    stub.items.Push(MakeText("stub=\"needs the shared build\""));
    set.tests.Push(vse::Move(stub));
    vsebuild::TestSpec unbuilt;
    unbuilt.name = MakeText("unbuilt");
    unbuilt.dir = MakeText("tests/probe");
    unbuilt.program = MakeText("absent");
    unbuilt.items.Push(MakeText("stub_unbuilt=the.shared.build.is.off"));
    set.tests.Push(vse::Move(unbuilt));
    vsebuild::TestSpec unbuilt_argument;  // a program that is built, an executable of an argument that is not
    unbuilt_argument.name = MakeText("unbuilt_argument");
    unbuilt_argument.dir = MakeText("tests/probe");
    unbuilt_argument.program = MakeText("child");
    unbuilt_argument.arguments.Push(MakeText("${exe:absent}"));
    unbuilt_argument.items.Push(MakeText("stub_unbuilt=the.library.is.off"));
    set.tests.Push(vse::Move(unbuilt_argument));
    vsebuild::TestSpec missing;
    missing.name = MakeText("missing");
    missing.dir = MakeText("tests/probe");
    missing.program = MakeText("absent");
    set.tests.Push(vse::Move(missing));
    vsebuild::PhaseMap phases;
    Text error = MakeText("");
    REQUIRE(phases.Parse(
        "test:child_echoes_arguments 29\ntest:not_here 29\ntest:missing 29\ntest:unbuilt 29\ntest:unbuilt_argument 29\n",
        &error));
    vsebuild::CatalogRequest request;
    request.set = &set;
    request.root = MakeText("/src");
    request.phases = &phases;
    request.flavors.Push(vsebuild::Flavor::Plain);
    vsebuild::Catalog catalog;
    request.build_dir = MakeText(build.View());
    REQUIRE(vsebuild::BuildCatalog(request, &catalog, &error));
    REQUIRE(catalog.tests.Size() == 4);
    CHECK(catalog.notes.Size() == 1);  // `missing` only: the two `stub_unbuilt` tests are listed
    CHECK(catalog.tests[2].name.View() == "unbuilt");
    CHECK(catalog.tests[2].stub.View() == "the.shared.build.is.off");
    CHECK(catalog.tests[3].name.View() == "unbuilt_argument");
    CHECK(catalog.tests[3].stub.View() == "the.library.is.off");
    CHECK(catalog.tests[0].name.View() == "child_echoes_arguments");
    CHECK(catalog.tests[0].skip_return_code == -1);
    CHECK(catalog.tests[0].timeout_seconds == 30);
    REQUIRE(catalog.tests[0].arguments.Size() == 2);
    CHECK(catalog.tests[0].arguments[1] ==
          vsebuild::Concat({"/src/tests/probe|", build.View(), "/tests/probe"}).View());
    CHECK(catalog.tests[0].labels.Size() == 3);
    CHECK(catalog.tests[1].stub.View() == "needs the shared build");
    // In a shared tree a missing program is a note, not a stub: only a static tree lacks it by design.
    vsebuild::CatalogRequest shared;
    shared.set = &set;
    shared.root = MakeText("/src");
    shared.build_dir = MakeText(build.View());
    shared.phases = &phases;
    shared.flavors.Push(vsebuild::Flavor::Plain);
    shared.shared = true;
    vsebuild::Catalog shared_catalog;
    REQUIRE(vsebuild::BuildCatalog(shared, &shared_catalog, &error));
    CHECK(shared_catalog.tests.Size() == 2);
    CHECK(shared_catalog.notes.Size() == 3);
    // Program tests are plain-flavor tests: an asan-only run lists none of them.
    vsebuild::CatalogRequest asan;
    asan.set = &set;
    asan.root = MakeText("/src");
    asan.build_dir = MakeText(build.View());
    asan.phases = &phases;
    asan.flavors.Push(vsebuild::Flavor::Asan);
    vsebuild::Catalog asan_catalog;
    REQUIRE(vsebuild::BuildCatalog(asan, &asan_catalog, &error));
    CHECK(asan_catalog.tests.Size() == 0);
}

TEST_CASE("vsebuild test: a test's output is kept whole and its environment and directory are its own", "[vsebuild]")
{
    Run run;
    vsebuild::TestItem env = ChildTest("environment", "env", "VSEBUILD_RUNNER_PROBE");
    env.environment.Push(MakeText("VSEBUILD_RUNNER_PROBE=from the marker"));
    run.tests.Push(vse::Move(env));
    vsebuild::TestItem echo = ChildTest("echo", "echo", "one");
    echo.arguments.Push(MakeText("two words"));
    run.tests.Push(vse::Move(echo));
    run.Go(2);
    CHECK(run.results[0].output.View().Contains("from the marker"));
    CHECK(run.results[1].output.View().Contains("[one]"));
    CHECK(run.results[1].output.View().Contains("[two words]"));
}

TEST_CASE("vsebuild test: a test past its timeout is killed and reported", "[vsebuild]")
{
    Run run;
    vsebuild::TestItem slow = ChildTest("sleeps", "sleep", "60");
    slow.timeout_seconds = 1;
    run.tests.Push(vse::Move(slow));
    run.tests.Push(ChildTest("quick", "exit", "0"));
    run.Go(2);
    CHECK(run.results[0].outcome == vsebuild::TestOutcome::TimedOut);
    CHECK(run.results[0].detail.View() == "timed out after 1 s");
    CHECK(run.results[1].outcome == vsebuild::TestOutcome::Passed);
    CHECK(run.nanoseconds < 30000000000ULL);
    CHECK(vsebuild::Summarize(run.results).timed_out == 1);
}

TEST_CASE("vsebuild test: tests that hold one lock never run together", "[vsebuild]")
{
    Run run;
    for (const char* name : {"first", "second"})
    {
        vsebuild::TestItem t = ChildTest(name, "sleep", "1");
        t.lock = MakeText("display");
        run.tests.Push(vse::Move(t));
    }
    run.Go(2);
    CHECK(run.results[0].outcome == vsebuild::TestOutcome::Passed);
    CHECK(run.results[1].outcome == vsebuild::TestOutcome::Passed);
    // Together they would take about a second; one after the other, two.
    CHECK(run.nanoseconds >= 1900000000ULL);
}

TEST_CASE("vsebuild test: the report names the failures, the slowest tests and the counts", "[vsebuild]")
{
    Run run;
    run.tests.Push(ChildTest("good one", "exit", "0"));
    run.tests.Push(ChildTest("bad one", "exit", "3"));
    run.Go(1);
    vsebuild::List<vse::usize> selected;
    selected.Push(0);
    selected.Push(1);
    Text report = MakeText("");
    vsebuild::AppendReport(run.tests, selected, run.results, &report);
    CHECK(report.View().Contains("==== bad one [process_child]: Failed"));
    CHECK(report.View().Contains("slowest:"));
    CHECK(report.View().Contains("failed:\n  bad one [process_child] (Failed)\n"));
    CHECK(report.View().Contains("vsebuild test: 1 passed, 1 failed, 0 skipped, 0 timed out of 2\n"));
}

TEST_CASE("vsebuild test: a program test can be limited to build types, drop its directory label and take a test name",
          "[vsebuild]")
{
    const Text build = vsebuild::Concat({vse::build_paths::PROCESS_TEST_TMP_DIR, "/program_tests_types"});
    REQUIRE(vsebuild::MakeDirectories(build.View()));
    const Text listing = vsebuild::Concat({"plain|child|", vse::build_paths::PROCESS_CHILD_PATH, "\n"});
    REQUIRE(vsebuild::WriteFileReplacing(vsebuild::JoinPath(build, "flavor_targets.txt").View(), listing.View()));
    vsebuild::TargetSet set;
    vsebuild::TestSpec spec;
    spec.name = MakeText("short");
    spec.dir = MakeText("tests/probe");
    spec.program = MakeText("child");
    spec.items.Push(MakeText("build_types=release,relwithdebinfo"));
    spec.items.Push(MakeText("no_dir_label"));
    spec.items.Push(MakeText("test_name=a_long_name_ctest_gives_it"));
    set.tests.Push(vse::Move(spec));
    vsebuild::PhaseMap phases;
    Text error = MakeText("");
    REQUIRE(phases.Parse("test:a_long_name_ctest_gives_it 29\n", &error));
    const char* types[] = {"release", "relwithdebinfo", "debug", ""};
    const vse::usize expected[] = {1, 1, 0, 0};
    for (vse::usize i = 0; i < 4; ++i)
    {
        vsebuild::CatalogRequest request;
        request.set = &set;
        request.root = MakeText("/src");
        request.build_dir = MakeText(build.View());
        request.phases = &phases;
        request.build_type = MakeText(types[i]);
        request.flavors.Push(vsebuild::Flavor::Plain);
        vsebuild::Catalog catalog;
        REQUIRE(vsebuild::BuildCatalog(request, &catalog, &error));
        REQUIRE(catalog.tests.Size() == expected[i]);
        if (expected[i] == 1)
        {
            CHECK(catalog.tests[0].name.View() == "a_long_name_ctest_gives_it");
            REQUIRE(catalog.tests[0].labels.Size() == 1);  // the phase label only, not `probe`
            CHECK(catalog.tests[0].labels[0].View() == "phase29");
        }
    }
}

TEST_CASE("vsebuild test: a program test runs when its program's flavor is asked for, and not otherwise", "[vsebuild]")
{
    const Text build = vsebuild::Concat({vse::build_paths::PROCESS_TEST_TMP_DIR, "/program_tests_flavors"});
    REQUIRE(vsebuild::MakeDirectories(build.View()));
    const Text listing = vsebuild::Concat({"plain|child|", vse::build_paths::PROCESS_CHILD_PATH, "\nasan|child_asan|",
                                           vse::build_paths::PROCESS_CHILD_PATH, "\n"});
    REQUIRE(vsebuild::WriteFileReplacing(vsebuild::JoinPath(build, "flavor_targets.txt").View(), listing.View()));
    vsebuild::TargetSet set;
    for (const char* name : {"child", "child_asan"})
    {
        vsebuild::TestSpec spec;
        spec.name = MakeText(name);
        spec.dir = MakeText("tests/probe");
        spec.program = MakeText(name);
        set.tests.Push(vse::Move(spec));
    }
    vsebuild::PhaseMap phases;
    Text error = MakeText("");
    REQUIRE(phases.Parse("test:child 29\ntest:child_asan 29\n", &error));
    const vsebuild::Flavor flavors[] = {vsebuild::Flavor::Plain, vsebuild::Flavor::Asan};
    const char* expected[] = {"child", "child_asan"};
    for (vse::usize i = 0; i < 2; ++i)
    {
        vsebuild::CatalogRequest request;
        request.set = &set;
        request.root = MakeText("/src");
        request.build_dir = MakeText(build.View());
        request.phases = &phases;
        request.flavors.Push(flavors[i]);
        vsebuild::Catalog catalog;
        REQUIRE(vsebuild::BuildCatalog(request, &catalog, &error));
        REQUIRE(catalog.tests.Size() == 1);
        CHECK(catalog.tests[0].name.View() == expected[i]);
        CHECK(catalog.tests[0].flavor == flavors[i]);
    }
}
