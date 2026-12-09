// What `vsebuild clean` deletes (tools/vsebuild/exec/clean): the files a plan names inside the tree, once each, nothing
// outside it (links are covered by clean_check.sh: the file layer has no way to make one), and for everything but the
// configuration.
#include "exec/clean.h"
#include "exec/files.h"

#include "io/file.h"
#include "lang/initializer_list.h"
#include "io/file_system.h"
#include "io/path.h"
#include "string/string.h"

#include <catch2/catch_test_macros.hpp>
#include "build_paths.h"

namespace
{

using vse::StringView;
using vsebuild::List;
using vsebuild::MakeText;
using vsebuild::Text;

// A tree of its own per test case, emptied first, with a directory beside it for what must not be touched.
struct Tree
{
    explicit Tree(StringView name)
    {
        base = MakeText(vse::build_paths::EXECUTOR_TEST_TMP_DIR);
        base.Append("/clean_");
        base.Append(name);
        vse::io::Path p;
        REQUIRE(vse::io::Path::Parse(base.View(), vse::io::NativePathStyle(), &p));
        vse::io::RemoveAll(p);
        REQUIRE(vsebuild::MakeDirectories(At("tree").View()));
        REQUIRE(vsebuild::MakeDirectories(At("outside").View()));
    }

    Text At(StringView name) const
    {
        Text path = MakeText(base);
        path.Append('/');
        path.Append(name);
        return path;
    }

    void Write(StringView name, StringView text) const
    {
        vse::io::Path p;
        const Text path = At(name);
        REQUIRE(vsebuild::MakeParentDirectories(path.View()));
        REQUIRE(vse::io::Path::Parse(path.View(), vse::io::NativePathStyle(), &p));
        REQUIRE(vse::io::WriteFile(p, text.Data(), text.Length()).Ok());
    }

    bool Exists(StringView name) const { return vsebuild::PathExists(vsebuild::View(At(name))); }

    Text base = MakeText("");
};

List<Text> Paths(const Tree& tree, vse::InitializerList<const char*> names)
{
    List<Text> out;
    for (const char* n : names)
    {
        out.Push(tree.At(n));
    }
    return out;
}

TEST_CASE("clean removes the files a plan names, counts each once, and leaves the others", "[vsebuild][clean]")
{
    Tree tree("files");
    tree.Write("tree/a/x.o", "xx");
    tree.Write("tree/a/y.o", "yyyy");
    tree.Write("tree/a/keep.txt", "k");
    tree.Write("tree/config", "c");
    // x.o is named twice (an output and a temporary name), y.o is named and absent files are named too.
    const List<Text> names = Paths(tree, {"tree/a/x.o", "tree/a/x.o", "tree/a/y.o", "tree/a/never_built.o"});
    vsebuild::CleanResult result;
    REQUIRE(vsebuild::CleanFiles(tree.At("tree").View(), names, false, &result));
    CHECK(result.files == 2);
    CHECK(result.bytes == 6);
    CHECK(result.failed.Size() == 0);
    CHECK_FALSE(tree.Exists("tree/a/x.o"));
    CHECK_FALSE(tree.Exists("tree/a/y.o"));
    CHECK(tree.Exists("tree/a/keep.txt"));
    CHECK(tree.Exists("tree/config"));
    // The second run finds nothing.
    vsebuild::CleanResult again;
    REQUIRE(vsebuild::CleanFiles(tree.At("tree").View(), names, false, &again));
    CHECK(again.files == 0);
}

TEST_CASE("clean --dry-run lists and removes nothing", "[vsebuild][clean]")
{
    Tree tree("dry");
    tree.Write("tree/x.o", "x");
    vsebuild::CleanResult result;
    REQUIRE(vsebuild::CleanFiles(tree.At("tree").View(), Paths(tree, {"tree/x.o"}), true, &result));
    CHECK(result.files == 1);
    CHECK(result.removed.Size() == 1);
    CHECK(tree.Exists("tree/x.o"));
}

TEST_CASE("clean never removes a file outside the tree", "[vsebuild][clean]")
{
    Tree tree("outside");
    tree.Write("outside/file", "keep");
    tree.Write("tree/x.o", "x");
    vsebuild::CleanResult result;
    REQUIRE(vsebuild::CleanFiles(tree.At("tree").View(), Paths(tree, {"outside/file", "tree/x.o"}), false, &result));
    CHECK(result.files == 1);
    CHECK(result.outside.Size() == 1);
    CHECK(tree.Exists("outside/file"));
    CHECK_FALSE(tree.Exists("tree/x.o"));
}

TEST_CASE("clean removes a directory output with what is in it", "[vsebuild][clean]")
{
    Tree tree("dsym");
    tree.Write("tree/app.dSYM/Contents/x", "x");
    vsebuild::CleanResult result;
    REQUIRE(vsebuild::CleanFiles(tree.At("tree").View(), Paths(tree, {"tree/app.dSYM"}), false, &result));
    CHECK(result.files == 1);
    CHECK_FALSE(tree.Exists("tree/app.dSYM"));
}

TEST_CASE("clean everything keeps the configuration and drops the state", "[vsebuild][clean]")
{
    Tree tree("everything");
    tree.Write("tree/vsebuild.conf", "configuration x\n");
    tree.Write("tree/.vsebuild/state", "records");
    tree.Write("tree/.vsebuild/state.journal", "more");
    tree.Write("tree/.vsebuild/probes", "kept");
    tree.Write("tree/engine/libx.a", "a");
    tree.Write("tree/Testing/log", "l");
    List<Text> keep;
    keep.Push(MakeText("vsebuild.conf"));
    vsebuild::CleanResult dry;
    REQUIRE(vsebuild::CleanEverything(tree.At("tree").View(), keep, true, &dry));
    CHECK(tree.Exists("tree/engine/libx.a"));
    vsebuild::CleanResult result;
    REQUIRE(vsebuild::CleanEverything(tree.At("tree").View(), keep, false, &result));
    CHECK(tree.Exists("tree/vsebuild.conf"));
    CHECK(tree.Exists("tree/.vsebuild/probes"));
    CHECK_FALSE(tree.Exists("tree/.vsebuild/state"));
    CHECK_FALSE(tree.Exists("tree/.vsebuild/state.journal"));
    CHECK_FALSE(tree.Exists("tree/engine"));
    CHECK_FALSE(tree.Exists("tree/Testing"));
}

}  // namespace
