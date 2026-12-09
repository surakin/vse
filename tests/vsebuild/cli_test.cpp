// vsebuild's command layer: names, availability and the text of `version` and `help`.
#include "cli.h"

#include "build_defs.h"

#include <catch2/catch_test_macros.hpp>

namespace
{

using vsebuild::Command;

vse::StringView ViewOf(const vsebuild::Text& text)
{
    return vse::StringView(text.CStr(), text.Length());
}

bool Contains(const vsebuild::Text& text, const char* needle)
{
    const vse::StringView view = ViewOf(text);
    return view.Find(vse::StringView(needle)) != view.Length();
}

}  // namespace

TEST_CASE("vsebuild: every command name parses back to its command", "[vsebuild]")
{
    const Command all[] = {Command::Configure,    Command::Build,   Command::Test,   Command::Clean,
                           Command::Install,      Command::Compdb,  Command::Vscode, Command::Explain,
                           Command::CompareCmake, Command::Version, Command::Help};
    for (Command command : all)
    {
        CHECK(vsebuild::ParseCommand(vse::StringView(vsebuild::CommandName(command))) == command);
        CHECK(vse::StringView(vsebuild::CommandSummary(command)).Length() > 0);
    }
    CHECK(vse::StringView(vsebuild::CommandName(Command::CompareCmake)) == vse::StringView("compare-cmake"));
}

TEST_CASE("vsebuild: an unknown or near-miss command name is Unknown", "[vsebuild]")
{
    CHECK(vsebuild::ParseCommand(vse::StringView("frob")) == Command::Unknown);
    CHECK(vsebuild::ParseCommand(vse::StringView("")) == Command::Unknown);
    CHECK(vsebuild::ParseCommand(vse::StringView("Build")) == Command::Unknown);
    CHECK(vsebuild::ParseCommand(vse::StringView("build ")) == Command::Unknown);
    CHECK(vsebuild::ParseCommand(vse::StringView("compare_cmake")) == Command::Unknown);
    CHECK(vse::StringView(vsebuild::CommandName(Command::Unknown)) == vse::StringView("unknown"));
}

TEST_CASE("vsebuild: the written commands are available, the others not yet", "[vsebuild]")
{
    CHECK(vsebuild::IsAvailable(Command::Version));
    CHECK(vsebuild::IsAvailable(Command::Help));
    CHECK(vsebuild::IsAvailable(Command::Explain));
    CHECK(vsebuild::IsAvailable(Command::Configure));
    CHECK(vsebuild::IsAvailable(Command::Build));
    CHECK(vsebuild::IsAvailable(Command::Compdb));
    CHECK(vsebuild::IsAvailable(Command::Test));
    CHECK(vsebuild::IsAvailable(Command::Install));
    CHECK(vsebuild::IsAvailable(Command::Vscode));
    CHECK(vsebuild::IsAvailable(Command::Clean));
    CHECK_FALSE(vsebuild::IsAvailable(Command::Unknown));
}

TEST_CASE("vsebuild: version names the tool version and the compiler", "[vsebuild]")
{
    vsebuild::Text text(vse::HeapAllocator::Default());
    vsebuild::AppendVersionText(&text);
    CHECK(Contains(text, "vsebuild 0.1.0\n"));
    CHECK(Contains(text, "compiler: " ENGINE_COMPILER_NAME " ("));
    CHECK(vse::StringView(ENGINE_COMPILER_NAME) != vse::StringView("unknown"));
}

TEST_CASE("vsebuild: help lists every command and marks the unwritten ones", "[vsebuild]")
{
    vsebuild::Text text(vse::HeapAllocator::Default());
    vsebuild::AppendHelpText(&text);
    CHECK(Contains(text, "usage: vsebuild <command>"));
    CHECK(Contains(text, "  compare-cmake  compare this build's commands"));
    CHECK(Contains(text, "  build          build targets (all of them by default)\n"));
    CHECK(Contains(text, "  test           build and run tests, selected by label (Catch2 cases so far)\n"));
    CHECK(Contains(text, "  clean          remove what a build tree built, keeping its configuration\n"));
    CHECK(Contains(text, "  version        print the tool's version and the compiler it was built with\n"));
}
