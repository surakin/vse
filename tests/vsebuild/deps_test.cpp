// The compilers' dependency output (tools/vsebuild/deps): Make-syntax depfiles and /showIncludes lines.
#include "deps/depfile.h"

#include "lang/initializer_list.h"

#include <catch2/catch_test_macros.hpp>

namespace
{

using vse::StringView;
using vse::usize;
using vsebuild::List;
using vsebuild::Text;

bool Same(const List<Text>& list, vse::InitializerList<StringView> expected)
{
    if (list.Size() != expected.size())
    {
        return false;
    }
    usize i = 0;
    for (StringView e : expected)
    {
        if (!(list[i++] == e))
        {
            return false;
        }
    }
    return true;
}

}  // namespace

TEST_CASE("Depfile: one rule over several lines, as Clang and GCC write it", "[vsebuild][deps]")
{
    List<Text> targets;
    List<Text> deps;
    Text error(vse::HeapAllocator::Default());
    REQUIRE(
        vsebuild::ParseDepfile("obj/a.o: src/a.cpp \\\n  include/a.h \\\n  include/b.h\n", &targets, &deps, &error));
    CHECK(Same(targets, {"obj/a.o"}));
    CHECK(Same(deps, {"src/a.cpp", "include/a.h", "include/b.h"}));
}

TEST_CASE("Depfile: escapes, dollars, CRLF, drive letters and the empty phony rules of -MP", "[vsebuild][deps]")
{
    List<Text> targets;
    List<Text> deps;
    Text error(vse::HeapAllocator::Default());
    REQUIRE(vsebuild::ParseDepfile("out\\ dir/a.o: my\\ src/a.cpp cost$$.h hash\\#.h \\\r\n"
                                   "  C:\\sdk\\include\\x.h C:/sdk/y.h\r\n"
                                   "\n"
                                   "my\\ src/a.cpp:\n"
                                   "cost$$.h:\n",
                                   &targets, &deps, &error));
    CHECK(Same(targets, {"out dir/a.o"}));
    CHECK(Same(deps, {"my src/a.cpp", "cost$.h", "hash#.h", "C:\\sdk\\include\\x.h", "C:/sdk/y.h"}));
}

TEST_CASE("Depfile: several targets and rules, each dependency once", "[vsebuild][deps]")
{
    List<Text> targets;
    List<Text> deps;
    Text error(vse::HeapAllocator::Default());
    REQUIRE(vsebuild::ParseDepfile("a.o a.d: a.cpp x.h\nb.o: b.cpp x.h\n", &targets, &deps, &error));
    CHECK(Same(targets, {"a.o", "a.d", "b.o"}));
    CHECK(Same(deps, {"a.cpp", "x.h", "b.cpp"}));
}

TEST_CASE("Depfile: a generated header that is a target is not a dependency", "[vsebuild][deps]")
{
    List<Text> targets;
    List<Text> deps;
    Text error(vse::HeapAllocator::Default());
    REQUIRE(vsebuild::ParseDepfile("a.o: a.c gen.h\ngen.h: gen.in\n", &targets, &deps, &error));
    CHECK(Same(targets, {"a.o", "gen.h"}));
    CHECK(Same(deps, {"a.c", "gen.in"}));
}

TEST_CASE("Depfile: a line without a colon is an error with its line, and nothing is appended", "[vsebuild][deps]")
{
    List<Text> targets;
    List<Text> deps;
    Text error(vse::HeapAllocator::Default());
    CHECK_FALSE(vsebuild::ParseDepfile("a.o: a.cpp\nnot a rule\n", &targets, &deps, &error));
    CHECK(targets.Size() == 0);
    CHECK(deps.Size() == 0);
    CHECK(error.View() == StringView("line 2: no ':' between the targets and the dependencies"));
    CHECK(vsebuild::ParseDepfile("", &targets, &deps, &error));  // empty: nothing, no error
}

TEST_CASE("showIncludes: the localized prefix is found from a probe, English and German", "[vsebuild][deps]")
{
    Text prefix(vse::HeapAllocator::Default());
    REQUIRE(vsebuild::DetectShowIncludesPrefix("probe.c\r\nNote: including file: C:\\probe\\known.h\r\n",
                                               "C:\\probe\\known.h", &prefix));
    CHECK(prefix.View() == StringView("Note: including file:"));
    REQUIRE(vsebuild::DetectShowIncludesPrefix("probe.c\nHinweis: Einlesen der Datei:   C:\\probe\\known.h\n",
                                               "C:\\probe\\known.h", &prefix));
    CHECK(prefix.View() == StringView("Hinweis: Einlesen der Datei:"));
    CHECK_FALSE(vsebuild::DetectShowIncludesPrefix("probe.c\nno includes\n", "C:\\probe\\known.h", &prefix));
}

TEST_CASE("showIncludes: headers are taken out of the output, diagnostics stay", "[vsebuild][deps]")
{
    List<Text> headers;
    Text rest(vse::HeapAllocator::Default());
    vsebuild::ParseShowIncludes("a.cpp\r\n"
                                "Note: including file: C:\\src\\a.h\r\n"
                                "Note: including file:  C:\\src\\b.h\r\n"
                                "Note: including file: C:\\src\\a.h\r\n"
                                "a.cpp(3): warning C4100: unused parameter\r\n",
                                "Note: including file:", &headers, &rest);
    CHECK(Same(headers, {"C:\\src\\a.h", "C:\\src\\b.h"}));
    CHECK(rest.View() == StringView("a.cpp\r\na.cpp(3): warning C4100: unused parameter\r\n"));
}
