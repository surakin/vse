// The base `vsebuild test --affected` compares with, in a scratch git repository: the rules of
// the base of `--affected`, one case each.
#include "exec/files.h"
#include "io/directory.h"
#include "os/os.h"
#include "test/catalog.h"
#include "test/git_state.h"

#include <catch2/catch_test_macros.hpp>
#include "build_paths.h"

namespace
{

using vsebuild::MakeText;
using vsebuild::Text;

struct Repo
{
    vsebuild::GitCheckout git;

    Repo()
    {
        git.root = vsebuild::Concat({vse::build_paths::GIT_STATE_TMP_DIR, "/repo-",
                                     vsebuild::DecimalText(vse::os::MonotonicTimeNanos()).View()});
        git.scratch_dir = vsebuild::Concat({git.root.View(), "-out"});
        REQUIRE(vsebuild::MakeDirectories(git.root.View()));
        Run({"init", "-q"});
        Run({"symbolic-ref", "HEAD", "refs/heads/master"});
    }

    ~Repo()
    {
        for (const Text* dir : {&git.root, &git.scratch_dir})
        {
            vse::io::Path path;
            if (vse::io::Path::Parse(dir->View(), vse::io::NativePathStyle(), &path))
            {
                vse::io::Directory::RemoveAll(path);
            }
        }
    }

    // Runs git in the repository with the user's hooks, signing and templates out of the way.
    Text Run(vse::InitializerList<vse::StringView> words)
    {
        vsebuild::List<Text> args;
        for (const vse::StringView s : {"-c", "user.name=test", "-c", "user.email=test@invalid", "-c",
                                        "commit.gpgsign=false", "-c", "core.hooksPath=/nonexistent"})
        {
            args.Push(MakeText(s));
        }
        for (const vse::StringView w : words)
        {
            args.Push(MakeText(w));
        }
        Text out = MakeText("");
        const bool ok = vsebuild::RunGit(git, args, &out);
        INFO(out.CStr());
        REQUIRE(ok);
        return out;
    }

    // Appends a line to a file and commits it; returns the commit.
    Text Commit(const char* message, const char* file, const char* line)
    {
        const Text path = vsebuild::JoinPath(git.root, file);
        Text before = MakeText("");
        vsebuild::ReadWholeFile(path.View(), &before);
        before.Append(line);
        before.Append('\n');
        REQUIRE(vsebuild::MakeParentDirectories(path.View()));
        REQUIRE(vsebuild::WriteFileReplacing(path.View(), before.View()));
        Run({"add", file});
        Run({"commit", "-q", "-m", message});
        Text head = Run({"rev-parse", "HEAD"});
        return MakeText(head.View().Substring(0, 40));
    }
};

Text Short(const Text& commit)
{
    return MakeText(commit.View().Substring(0, 12));
}

}  // namespace

TEST_CASE("vsebuild test --affected: the base is chosen by the rules of the script", "[vsebuild]")
{
    Repo repo;
    const Text c_old = repo.Commit("old", "engine/jobs/a.cpp", "old");
    const Text c_phase = repo.Commit("phase", "CURRENT_PHASE", "6");
    const Text c1 = repo.Commit("one", "engine/jobs/a.cpp", "one");
    repo.Run({"checkout", "-q", "-b", "side"});
    const Text c_side = repo.Commit("side", "engine/jobs/a.cpp", "side");
    repo.Run({"checkout", "-q", "master"});
    const Text c2 = repo.Commit("two", "engine/jobs/a.cpp", "two");
    vsebuild::DiffBase base;

    // No day start and no upstream: the last commit that changed CURRENT_PHASE.
    vsebuild::ChooseDiffBase(repo.git, "", &base);
    CHECK(base.commit == c_phase);
    CHECK(base.why.View().Contains("the last commit that changed CURRENT_PHASE"));

    // An upstream: the merge-base with it.
    repo.Run({"branch", "-q", "up", c1.CStr()});
    repo.Run({"config", "branch.master.remote", "."});
    repo.Run({"config", "branch.master.merge", "refs/heads/up"});
    base = vsebuild::DiffBase();
    vsebuild::ChooseDiffBase(repo.git, "", &base);
    CHECK(base.commit == c1);
    CHECK(base.why.View().Contains("the merge-base with the upstream branch"));

    // A recorded day start wins.
    Text commit = MakeText("");
    Text subject = MakeText("");
    Text record = MakeText("");
    Text error = MakeText("");
    REQUIRE(vsebuild::RecordDayStart(repo.git, c2.View(), &commit, &subject, &record, &error));
    CHECK(commit == c2);
    CHECK(subject.View() == "two");
    base = vsebuild::DiffBase();
    vsebuild::ChooseDiffBase(repo.git, "", &base);
    CHECK(base.commit == c2);
    CHECK(base.why.View().Contains("the day start recorded by --start-day"));

    // A day start that is not an ancestor of HEAD is ignored, with a note.
    REQUIRE(vsebuild::RecordDayStart(repo.git, c_side.View(), &commit, &subject, &record, &error));
    base = vsebuild::DiffBase();
    vsebuild::ChooseDiffBase(repo.git, "", &base);
    CHECK(base.note.View().Contains(
        vsebuild::Concat({"recorded day start ", Short(c_side).View(), " is not an ancestor"}).View()));
    CHECK(base.commit == c1);

    // A day start older than the phase's start is ignored too.
    REQUIRE(vsebuild::RecordDayStart(repo.git, c_old.View(), &commit, &subject, &record, &error));
    base = vsebuild::DiffBase();
    vsebuild::ChooseDiffBase(repo.git, "", &base);
    CHECK(base.note.View().Contains("is older than the phase's start"));
    CHECK(base.commit == c1);

    // --since wins over the record.
    REQUIRE(vsebuild::RecordDayStart(repo.git, "", &commit, &subject, &record, &error));
    CHECK(commit == c2);
    base = vsebuild::DiffBase();
    vsebuild::ChooseDiffBase(repo.git, c_old.View(), &base);
    CHECK(base.commit == c_old);
    CHECK(base.why.View() == "--since");

    // Pushed with no day start: the base is HEAD, and the note says the day's pushed commits are left out.
    repo.Run({"branch", "-q", "-f", "up", c2.CStr()});
    REQUIRE(vsebuild::WriteFileReplacing(record.View(), "\n"));
    base = vsebuild::DiffBase();
    vsebuild::ChooseDiffBase(repo.git, "", &base);
    CHECK(base.note.View().Contains("HEAD is pushed and no day start is recorded"));
    CHECK(base.commit == c2);

    // Something that is not a commit is refused.
    CHECK_FALSE(vsebuild::RecordDayStart(repo.git, "no-such-commit", &commit, &subject, &record, &error));
    CHECK(error.View().Contains("'no-such-commit' is not a commit"));
}

TEST_CASE("vsebuild test --affected: changed paths and additions", "[vsebuild]")
{
    Repo repo;
    repo.Commit("zero", "a.txt", "text");
    const Text first = repo.Commit("first", "build.conf", "links = a");
    // The working tree: an added line in a build file, a new file, an edited line in a tracked one.
    const Text conf = vsebuild::JoinPath(repo.git.root, "build.conf");
    REQUIRE(vsebuild::WriteFileReplacing(conf.View(), "links = a\nlinks_2 = b\n"));
    REQUIRE(vsebuild::WriteFileReplacing(vsebuild::JoinPath(repo.git.root, "new.cpp").View(), "x\n"));
    REQUIRE(vsebuild::WriteFileReplacing(vsebuild::JoinPath(repo.git.root, "a.txt").View(), "changed\n"));
    vsebuild::List<Text> changed;
    REQUIRE(vsebuild::ChangedPaths(repo.git, first.View(), &changed));
    REQUIRE(changed.Size() == 3);  // a.txt, build.conf, new.cpp, sorted
    CHECK(changed[0].View() == "a.txt");
    CHECK(changed[1].View() == "build.conf");
    CHECK(changed[2].View() == "new.cpp");
    CHECK(vsebuild::OnlyAddedLines(repo.git, first.View(), "build.conf"));
    CHECK(vsebuild::OnlyAddedLines(repo.git, first.View(), "new.cpp"));      // untracked: a new file
    CHECK_FALSE(vsebuild::OnlyAddedLines(repo.git, first.View(), "a.txt"));  // its one line was replaced
}

TEST_CASE("vsebuild test --affected: a removed line that starts with two dashes is a removal", "[vsebuild]")
{
    Repo repo;
    repo.Commit("zero", "tests/phases.txt", "a\n-- note\nb");
    const Text first = repo.Commit("first", "x.txt", "x");
    REQUIRE(vsebuild::WriteFileReplacing(vsebuild::JoinPath(repo.git.root, "tests/phases.txt").View(), "a\nb\n"));
    CHECK_FALSE(vsebuild::OnlyAddedLines(repo.git, first.View(), "tests/phases.txt"));
}

TEST_CASE("vsebuild test --affected: a removed blank line is a removal, and git's messages are not answers",
          "[vsebuild]")
{
    Repo repo;
    repo.Commit("zero", "tests/phases.txt", "a\n    \nb");
    const Text first = repo.Commit("first", "x.txt", "x");
    REQUIRE(vsebuild::WriteFileReplacing(vsebuild::JoinPath(repo.git.root, "tests/phases.txt").View(), "a\nb\n"));
    CHECK_FALSE(vsebuild::OnlyAddedLines(repo.git, first.View(), "tests/phases.txt"));
    // No CURRENT_PHASE commit and no upstream: the base is HEAD, not the text of git's complaint.
    vsebuild::DiffBase base;
    vsebuild::ChooseDiffBase(repo.git, "", &base);
    CHECK(base.commit.View() == "HEAD");
}
