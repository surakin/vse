// The selection of `vsebuild test`: the modes, the kinds of test they keep and what `--affected` takes of a change.

#include "exec/files.h"
#include "test/selection.h"

#include <catch2/catch_test_macros.hpp>
#include "build_paths.h"

namespace
{

using vsebuild::MakeText;
using vsebuild::Text;

Text Fixture(const char* name)
{
    return vsebuild::Concat({vse::build_paths::TEST_PHASE_FIXTURE_DIR, "/", name});
}

Text ReadFixture(const char* name)
{
    Text text = MakeText("");
    REQUIRE(vsebuild::ReadWholeFile(Fixture(name).View(), &text));
    return text;
}

struct Case
{
    vsebuild::SelectMode mode = vsebuild::SelectMode::Current;
    vse::u32 phase = 0;
    const char* current = "phase5.txt";
    const char* diff = nullptr;
    const char* additive = nullptr;
    vsebuild::Choice display = vsebuild::Choice::Auto;
    vsebuild::Choice crashes = vsebuild::Choice::Auto;
    vsebuild::Choice soak = vsebuild::Choice::Auto;
};

struct Chosen
{
    bool ok = false;
    Text error = MakeText("");
    vsebuild::SelectionOutput selection;
    vsebuild::KindChoice kinds;
    Text summary = MakeText("");
};

bool AdditiveFile(void* user, vse::StringView path)
{
    const vsebuild::List<Text>* list = static_cast<const vsebuild::List<Text>*>(user);
    for (const Text& t : *list)
    {
        if (t.View() == path)
        {
            return true;
        }
    }
    return false;
}

Chosen Choose(const Case& c)
{
    Chosen out;
    vsebuild::TestModuleMap modules;
    Text map = MakeText("");
    REQUIRE(vsebuild::ReadWholeFile(
        vsebuild::Concat({vse::build_paths::ENGINE_SOURCE_DIR, "/tests/module_map.txt"}).View(), &map));
    REQUIRE(modules.Parse(map.View(), &out.error));
    Text phases_text = MakeText("");
    REQUIRE(vsebuild::ReadWholeFile(vsebuild::Concat({vse::build_paths::ENGINE_SOURCE_DIR, "/tests/phases.txt"}).View(),
                                    &phases_text));
    vsebuild::List<vse::u32> known;
    vsebuild::KnownPhases(phases_text.View(), &known);
    vsebuild::SelectionInput input;
    input.mode = c.mode;
    input.phase_arg = c.phase;
    input.known = &known;
    input.modules = &modules;
    REQUIRE(vsebuild::ParsePhaseNumber(ReadFixture(c.current).View(), &input.current_phase, &out.error));
    vsebuild::List<Text> additive;
    if (c.diff != nullptr)
    {
        const Text diff = ReadFixture(c.diff);
        vse::usize start = 0;
        while (start < diff.Length())
        {
            vse::usize end = start;
            while (end < diff.Length() && diff.View()[end] != '\n')
            {
                ++end;
            }
            if (end > start)
            {
                input.changed.Push(MakeText(diff.View().Substring(start, end - start)));
            }
            start = end + 1;
        }
    }
    if (c.additive != nullptr)
    {
        const Text text = ReadFixture(c.additive);
        vse::usize start = 0;
        while (start < text.Length())
        {
            vse::usize end = start;
            while (end < text.Length() && text.View()[end] != '\n')
            {
                ++end;
            }
            if (end > start)
            {
                additive.Push(MakeText(text.View().Substring(start, end - start)));
            }
            start = end + 1;
        }
    }
    input.only_additions = &AdditiveFile;
    input.user = &additive;
    out.ok = vsebuild::SelectPhases(input, &out.selection, &out.error);
    out.kinds = vsebuild::ChooseKinds(c.mode, out.selection, c.display, c.crashes, c.soak);
    const vsebuild::List<vse::u32> none;
    out.summary = vsebuild::SummaryText(out.selection, none, "plain", out.kinds);
    return out;
}

// The phases the summary names.
bool PhasesAre(const Chosen& c, const char* expected)
{
    return c.summary.View().StartsWith(vsebuild::Concat({"phases: ", expected, ";"}).View());
}

}  // namespace

TEST_CASE("vsebuild test selection: the current phase, one phase and everything", "[vsebuild]")
{
    Case explicit_phase;
    explicit_phase.mode = vsebuild::SelectMode::Phase;
    explicit_phase.phase = 5;
    const Chosen five = Choose(explicit_phase);
    REQUIRE(five.ok);
    CHECK(PhasesAre(five, "5"));
    CHECK(five.kinds.display);
    CHECK_FALSE(five.kinds.crashes);
    CHECK_FALSE(five.kinds.soak);
    CHECK(vsebuild::ExcludedKindsPattern(five.kinds).View() == "^(crash|soak)$");

    Case all;
    all.mode = vsebuild::SelectMode::All;
    const Chosen everything = Choose(all);
    CHECK(PhasesAre(everything, "all"));
    CHECK(everything.kinds.display);
    CHECK(everything.kinds.crashes);
    CHECK(everything.kinds.soak);
    CHECK(vsebuild::ExcludedKindsPattern(everything.kinds).Length() == 0);
    all.display = vsebuild::Choice::No;
    CHECK_FALSE(Choose(all).kinds.display);

    Case current;
    const Chosen now = Choose(current);
    CHECK(PhasesAre(now, "5"));
    CHECK_FALSE(now.kinds.display);  // a scoped run of another phase leaves the window tests out
    current.current = "phase1.txt";
    const Chosen platform = Choose(current);
    CHECK(PhasesAre(platform, "1"));
    CHECK(platform.kinds.display);
    current.current = "phase5.txt";
    current.display = vsebuild::Choice::Yes;
    CHECK(Choose(current).kinds.display);
    current.display = vsebuild::Choice::Auto;
    current.crashes = vsebuild::Choice::Yes;
    CHECK(Choose(current).kinds.crashes);
    current.soak = vsebuild::Choice::Yes;
    CHECK(Choose(current).kinds.soak);

    Case unknown;
    unknown.mode = vsebuild::SelectMode::Phase;
    unknown.phase = 99;
    CHECK_FALSE(Choose(unknown).ok);
}

TEST_CASE("vsebuild test selection: --affected takes the phases of what changed", "[vsebuild]")
{
    struct Row
    {
        const char* diff;
        const char* additive;
        const char* phases;
    };
    // Each row: the changed paths, the files whose change only adds lines, and the phases that selects.
    const Row rows[] = {
        {"diff_rhi.txt", nullptr, "3 4 5"},
        {"diff_jobs.txt", nullptr, "2 3 4 5 17 18 19 20 29"},
        {"diff_runner.txt", nullptr, "5 6"},
        {"diff_docgen_shaders.txt", nullptr, "3 4 5"},
        {"diff_notes.txt", nullptr, "5"},
        {"diff_foundation_source.txt", nullptr, "0 1 2 3 4 5 7 9 10 11 29"},
        {"diff_foundation_header.txt", nullptr, "all"},
        {"diff_module_build.txt", nullptr, "all"},
        {"diff_map.txt", nullptr, "all"},
        {"diff_map.txt", "additive_map.txt", "5 6"},
        {"diff_test_build.txt", "additive_test_build.txt", "4 5"},
        {"diff_docgen_build.txt", nullptr, "3 4 5"},
        {"diff_tests_dir_build.txt", nullptr, "5 20"},
    };
    for (const Row& row : rows)
    {
        Case c;
        c.mode = vsebuild::SelectMode::Affected;
        c.diff = row.diff;
        c.additive = row.additive;
        const Chosen chosen = Choose(c);
        INFO(row.diff);
        REQUIRE(chosen.ok);
        CHECK(chosen.selection.unmapped.Size() == 0);
        CHECK(PhasesAre(chosen, row.phases));
    }
    Case foundation;
    foundation.mode = vsebuild::SelectMode::Affected;
    foundation.diff = "diff_foundation_source.txt";
    CHECK(Choose(foundation).kinds.display);  // the foundation changed: the window tests run
    Case notes;
    notes.mode = vsebuild::SelectMode::Affected;
    notes.diff = "diff_notes.txt";
    CHECK_FALSE(Choose(notes).kinds.display);

    Case unknown;
    unknown.mode = vsebuild::SelectMode::Affected;
    unknown.diff = "diff_unknown.txt";
    const Chosen mystery = Choose(unknown);
    REQUIRE(mystery.selection.unmapped.Size() == 1);
    CHECK(mystery.selection.unmapped[0].View() == "mystery/new_thing.cpp");
}

TEST_CASE("vsebuild test selection: build files and the tool widen a run unless they only add lines", "[vsebuild]")
{
    using vsebuild::Widening;
    CHECK(vsebuild::WideningOf("engine/foo/build.conf") == Widening::UnlessOnlyAdditions);
    CHECK(vsebuild::WideningOf("third_party/yyjson/build.conf") == Widening::Always);
    CHECK(vsebuild::WideningOf("tests/vsebuild/fixtures/scan/tests/solo/build.conf") == Widening::Never);
    CHECK(vsebuild::WideningOf("third_party/foo/fixtures/a.txt") == Widening::Always);
    CHECK(vsebuild::WideningOf("tools/vsebuild/rules/plan.cpp") == Widening::Always);
    CHECK(vsebuild::WideningOf("tools/vsebuild/graph/include_scan.cpp") == Widening::Always);
    CHECK(vsebuild::WideningOf("tools/vsebuild/deps/depfile.cpp") == Widening::Always);
    CHECK(vsebuild::WideningOf("tools/vsebuild/configurations.cpp") == Widening::Always);
    CHECK(vsebuild::WideningOf("tools/vsebuild/scan/scan.cpp") == Widening::Always);
    CHECK(vsebuild::WideningOf("tools/vsebuild/test/runner.cpp") == Widening::Never);
    CHECK(vsebuild::WideningOf("tools/vsebuild/main.cpp") == Widening::Never);
    CHECK(vsebuild::WideningOf("tools/vsebuild/bootstrap.cpp") == Widening::UnlessOnlyAdditions);
    CHECK(vsebuild::WideningOf("engine/foundation/log/log.h") == Widening::Always);
    CHECK(vsebuild::WideningOf("tests/phases.txt") == Widening::UnlessOnlyAdditions);
    CHECK(vsebuild::WideningOf("tests/types/build.conf") == Widening::Never);
    // The game's project, and the demos' and benches' folders, may have one of their own at their top.
    CHECK(vsebuild::WideningOf("game/build.conf") == Widening::Never);
    CHECK(vsebuild::WideningOf("demos/build.conf") == Widening::Never);
    CHECK(vsebuild::WideningOf("benches/build.conf") == Widening::Never);
    CHECK(vsebuild::WideningOf("engine/rhi/device.h") == Widening::Never);
}

TEST_CASE("vsebuild test selection: the files that name the phases are read strictly", "[vsebuild]")
{
    vse::u32 phase = 0;
    Text error = MakeText("");
    CHECK(vsebuild::ParsePhaseNumber("# the phase\n 29 # now\n", &phase, &error));
    CHECK(phase == 29);
    CHECK_FALSE(vsebuild::ParsePhaseNumber("five\n", &phase, &error));
    CHECK(error.View().Contains("not a phase number"));
    vsebuild::List<vse::u32> side;
    CHECK(vsebuild::ParsePhaseList("21 # the Mac\n\n6\n", &side, &error));
    REQUIRE(side.Size() == 2);
    CHECK(side[0] == 21);
    CHECK_FALSE(vsebuild::ParsePhaseList("21 x\n", &side, &error));
    vsebuild::TestModuleMap map;
    CHECK_FALSE(map.Parse("engine/rhi\n", &error));
    REQUIRE(map.Parse("engine 1\nengine/rhi 3,4\nengine/rhi/null -\n", &error));
    vsebuild::List<vse::u32> phases;
    CHECK(map.Lookup("engine/rhi/device.h", &phases) == vsebuild::TestModuleMap::Result::Phases);
    CHECK(phases.Size() == 2);
    CHECK(map.Lookup("engine/rhi/null/x.cpp", &phases) == vsebuild::TestModuleMap::Result::Nothing);
    CHECK(map.Lookup("game/x.cpp", &phases) == vsebuild::TestModuleMap::Result::Unmapped);
    CHECK(map.Lookup("engine/rhix.cpp", &phases) ==
          vsebuild::TestModuleMap::Result::Phases);  // covered by engine, not rhi
}
