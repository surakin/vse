// The executor of vsebuild (tools/vsebuild/exec): the build graph, the build state with its journal, and builds run
// with the fake compiler (fake_compiler.cpp): what reruns after a change, failures, renames, interruption, damaged
// state and graphs of 10,000 nodes.
#include "exec/build_graph.h"
#include "exec/build_state.h"
#include "exec/executor.h"
#include "exec/files.h"

#include "io/file.h"
#include "io/file_system.h"
#include "io/path.h"
#include "lang/initializer_list.h"
#include "os/os.h"
#include "string/string.h"
#include "sync/mutex.h"
#include "sync/thread.h"

#include <catch2/catch_test_macros.hpp>
#include "build_defs.h"
#include "build_paths.h"

namespace
{

using vse::StringView;
using vse::usize;
using vsebuild::BuildGraph;
using vsebuild::BuildNode;
using vsebuild::BuildResult;
using vsebuild::DepsKind;
using vsebuild::ExecOptions;
using vsebuild::List;
using vsebuild::MakeText;
using vsebuild::Text;

// A directory of its own per test case, emptied first.
struct Sandbox
{
    explicit Sandbox(StringView name)
    {
        dir = MakeText(vse::build_paths::EXECUTOR_TEST_TMP_DIR);
        dir.Append('/');
        dir.Append(name);
        vse::io::Path p;
        REQUIRE(vse::io::Path::Parse(dir, vse::io::NativePathStyle(), &p));
        vse::io::RemoveAll(p);
        REQUIRE(vsebuild::MakeDirectories(dir));
    }

    Text At(StringView name) const
    {
        Text path = MakeText(dir);
        path.Append('/');
        path.Append(name);
        return path;
    }

    void Write(StringView name, StringView text) const
    {
        vse::io::Path p;
        const Text path = At(name);
        REQUIRE(vsebuild::MakeParentDirectories(path));
        REQUIRE(vse::io::Path::Parse(path, vse::io::NativePathStyle(), &p));
        REQUIRE(vse::io::WriteFile(p, text.Data(), text.Length()).Ok());
        // A header written in the last 20 ms before a command starts is stamped so that it runs again next time
        // (it may have changed after the command read it); the tests' writes are older than that.
        vse::ThisThread::SleepForMilliseconds(30);
    }

    Text Read(StringView name) const
    {
        Text text = MakeText("");
        vsebuild::ReadWholeFile(vsebuild::View(At(name)), &text);
        return text;
    }

    bool Exists(StringView name) const { return vsebuild::PathExists(vsebuild::View(At(name))); }

    // The --out lines the fake compiler logged: one per run.
    usize Runs() const
    {
        const Text log = Read("runs.log");
        usize lines = 0;
        for (usize i = 0; i < log.Length(); ++i)
        {
            lines += log.View()[i] == '\n' ? 1 : 0;
        }
        return lines;
    }

    usize RunsOf(StringView output) const
    {
        const Text log = Read("runs.log");
        Text wanted = At(output);
        wanted.Append('\n');
        usize count = 0;
        StringView rest = log.View();
        for (usize at = rest.Find(wanted); at != rest.Length() && at < rest.Length(); at = rest.Find(wanted))
        {
            ++count;
            rest = rest.Substring(at + wanted.Length());
        }
        return count;
    }

    Text dir = MakeText("");
};

// A fake compile: `out` from `inputs`, reporting `deps` through a depfile, logging the run.
BuildNode Compile(const Sandbox& s, StringView out, vse::InitializerList<StringView> inputs,
                  vse::InitializerList<StringView> deps = {}, vse::InitializerList<StringView> extra = {})
{
    BuildNode n;
    n.description = MakeText("compile ");
    n.description.Append(out);
    n.command.Push(MakeText(vse::build_paths::FAKE_COMPILER_PATH));
    n.command.Push(MakeText("--out"));
    n.command.Push(s.At(out));
    for (const StringView in : inputs)
    {
        n.command.Push(MakeText("--in"));
        n.command.Push(s.At(in));
        n.inputs.Push(s.At(in));
    }
    for (const StringView d : deps)
    {
        n.command.Push(MakeText("--dep"));
        n.command.Push(s.At(d));
    }
    if (deps.size() > 0)
    {
        Text depfile = MakeText(out);
        depfile.Append(".d");
        n.deps = DepsKind::Depfile;
        n.depfile = s.At(depfile);
        n.command.Push(MakeText("--depfile"));
        n.command.Push(MakeText(n.depfile));
    }
    n.command.Push(MakeText("--log"));
    n.command.Push(s.At("runs.log"));
    for (const StringView e : extra)
    {
        n.command.Push(MakeText(e));
    }
    n.outputs.Push(s.At(out));
    return n;
}

struct Captured
{
    vse::Mutex mutex;
    Text text = MakeText("");
};

void Capture(void* user, StringView text)
{
    Captured* c = static_cast<Captured*>(user);
    vse::LockGuard<vse::Mutex> lock(c->mutex);
    c->text.Append(text);
}

ExecOptions Options(const Sandbox& s, Captured* captured, usize jobs = 4)
{
    ExecOptions o;
    o.jobs = jobs;
    o.state_dir = s.At(".vsebuild");
    o.tool_version = MakeText("test");
    o.print = &Capture;
    o.print_user = captured;
    return o;
}

BuildResult Build(const BuildGraph& g, const ExecOptions& o)
{
    BuildResult r;
    Text error = MakeText("");
    const bool ok = vsebuild::RunBuild(g, o, &r, &error);
    INFO(error.CStr());
    REQUIRE(ok);
    return r;
}

// a.o from a.c (and h.h through its depfile), b.o from b.c, app from both.
void SmallProgram(const Sandbox& s, BuildGraph* g, StringView b_flag = "one")
{
    g->Add(Compile(s, "obj/a.o", {"a.c"}, {"h.h"}));
    Text flag = MakeText("--flag=");
    flag.Append(b_flag);
    g->Add(Compile(s, "obj/b.o", {"b.c"}, {}, {flag}));
    g->Add(Compile(s, "app", {"obj/a.o", "obj/b.o"}));
    Text error = MakeText("");
    const bool ok = g->Finalize(&error);
    INFO(error.CStr());
    REQUIRE(ok);
}

void Sources(const Sandbox& s)
{
    s.Write("a.c", "a\n");
    s.Write("b.c", "b\n");
    s.Write("h.h", "h\n");
}

}  // namespace

TEST_CASE("Build graph: links, order, two writers and cycles", "[vsebuild][exec]")
{
    BuildGraph g;
    BuildNode a;
    a.description = MakeText("A");
    a.command.Push(MakeText("x"));
    a.outputs.Push(MakeText("a"));
    a.inputs.Push(MakeText("c"));
    BuildNode b;
    b.description = MakeText("B");
    b.command.Push(MakeText("x"));
    b.outputs.Push(MakeText("b"));
    b.inputs.Push(MakeText("a"));
    b.order_only.Push(MakeText("a"));  // the same producer twice: counted once
    BuildNode c;
    c.description = MakeText("C");
    c.command.Push(MakeText("x"));
    c.outputs.Push(MakeText("c"));
    c.inputs.Push(MakeText("source.c"));
    g.Add(vse::Move(a));
    g.Add(vse::Move(b));
    g.Add(vse::Move(c));
    Text error = MakeText("");
    REQUIRE(g.Finalize(&error));
    CHECK(g.DependencyCount(1) == 1);
    CHECK(g.Producer("a") == 0);
    CHECK(g.Producer("source.c") == BuildGraph::kNoNode);
    REQUIRE(g.Order().Size() == 3);
    CHECK(g.Order()[0] == 2);
    CHECK(g.Order()[2] == 1);

    // B now writes c too: A reads c, so A -> B? No: two writers of c.
    BuildGraph twice;
    BuildNode w1;
    w1.description = MakeText("first");
    w1.outputs.Push(MakeText("same"));
    BuildNode w2;
    w2.description = MakeText("second");
    w2.outputs.Push(MakeText("same"));
    twice.Add(vse::Move(w1));
    twice.Add(vse::Move(w2));
    CHECK_FALSE(twice.Finalize(&error));
    CHECK(error.View().Contains("two commands write same: 'first' and 'second'"));

    BuildGraph cycle;
    for (const char* spec : {"P:p:r", "Q:q:p", "R:r:q", "S:s:p"})
    {
        BuildNode n;
        n.description = MakeText(StringView(spec, 1));
        n.outputs.Push(MakeText(StringView(spec + 2, 1)));
        n.inputs.Push(MakeText(StringView(spec + 4, 1)));
        cycle.Add(vse::Move(n));
    }
    CHECK_FALSE(cycle.Finalize(&error));
    CHECK(error.View().StartsWith("a cycle: "));
    CHECK(error.View().Contains("'P' -> 'Q' -> 'R' -> 'P'"));
    CHECK_FALSE(error.View().Contains("'S'"));  // it waits for the cycle; it is not on it

    BuildGraph self;
    BuildNode loop;
    loop.description = MakeText("L");
    loop.outputs.Push(MakeText("l"));
    loop.inputs.Push(MakeText("l"));
    self.Add(vse::Move(loop));
    CHECK_FALSE(self.Finalize(&error));
    CHECK(error.View().Contains("'L' reads l, which it writes"));
}

TEST_CASE("Build state: records round-trip; damage, cut records and another version are refused", "[vsebuild][exec]")
{
    vsebuild::NodeRecord r;
    r.key = MakeText("obj/a b.o");
    r.hash_low = 0x0123456789abcdefull;
    r.hash_high = 0xfedcba9876543210ull;
    r.duration_ms = 42;
    vsebuild::StampedFile f;
    f.path = MakeText("dir/with\ttab.h");
    f.size = 7;
    f.modified_ns = -1;
    f.header = true;
    r.files.Push(vse::Move(f));
    Text text = MakeText("");
    vsebuild::PathTable written;
    vsebuild::WriteNodeRecord(r, &written, &text);
    const usize one_record = text.Length();
    vsebuild::WriteNodeRecord(r, &written, &text);
    CHECK(text.Length() - one_record < one_record);  // the second names the path by its number: it does not repeat it
    CHECK(written.Size() == 1);
    List<vsebuild::NodeRecord> read;
    Text error = MakeText("");
    vsebuild::PathTable table;
    REQUIRE(vsebuild::ReadNodeRecords(text, &read, &table, &error));
    CHECK(table.Size() == 1);
    REQUIRE(read.Size() == 2);
    CHECK(read[1].files[0].path == StringView("dir/with\ttab.h"));
    CHECK(read[0].key == StringView("obj/a b.o"));
    CHECK(read[0].hash_low == r.hash_low);
    CHECK(read[0].hash_high == r.hash_high);
    CHECK(read[0].duration_ms == 42);
    REQUIRE(read[0].files.Size() == 1);
    CHECK(read[0].files[0].path == StringView("dir/with\ttab.h"));
    CHECK(read[0].files[0].modified_ns == -1);
    CHECK(read[0].files[0].header);

    // One byte changed inside a record: its checksum no longer matches.
    Text changed = MakeText(text);
    const usize at = changed.View().Find("42");
    Text tampered = MakeText(changed.View().Substring(0, at));
    tampered.Append("43");
    tampered.Append(changed.View().Substring(at + 2));
    read.Clear();
    vsebuild::PathTable damaged_table;
    CHECK_FALSE(vsebuild::ReadNodeRecords(tampered, &read, &damaged_table, &error));
    CHECK(error.View().Contains("checksum"));
    // A file naming a path number the table does not have is damage, not a crash.
    {
        Text bad = MakeText(text);
        const usize file_line = bad.View().Find("\nh\t0\t");
        REQUIRE(file_line < bad.Length());
        Text out_of_range = MakeText(bad.View().Substring(0, file_line));
        out_of_range.Append("\nh\t9\t");
        out_of_range.Append(bad.View().Substring(file_line + 6));
        read.Clear();
        vsebuild::PathTable t;
        CHECK_FALSE(vsebuild::ReadNodeRecords(out_of_range, &read, &t, &error));
        CHECK(read.Size() == 0);
    }
    // Cut short anywhere: never read as whole.
    for (usize cut = 1; cut < text.Length() / 2; cut += 7)
    {
        read.Clear();
        vsebuild::PathTable cut_table;
        const bool ok = vsebuild::ReadNodeRecords(text.View().Substring(0, text.Length() / 2 - cut), &read, &cut_table,
                                                  &error);
        CHECK((!ok || read.Size() == 0));
    }

    Sandbox s("state");
    {
        vsebuild::BuildState state;
        Text note = MakeText("");
        REQUIRE(state.Open(vsebuild::View(s.At(".vsebuild")), "1.0", &note, &error));
        CHECK(note.Length() == 0);
        vsebuild::NodeRecord copy;
        copy.key = MakeText("k");
        REQUIRE(state.Append(vse::Move(copy)));
        // No Compact: as a build that was killed, the journal holds the record.
    }
    {
        vsebuild::BuildState state;
        Text note = MakeText("");
        REQUIRE(state.Open(vsebuild::View(s.At(".vsebuild")), "1.0", &note, &error));
        CHECK(state.Find("k") != nullptr);
        REQUIRE(state.Compact(&error));
        CHECK_FALSE(s.Exists(".vsebuild/state.journal"));
    }
    {
        vsebuild::BuildState state;
        Text note = MakeText("");
        REQUIRE(state.Open(vsebuild::View(s.At(".vsebuild")), "2.0", &note, &error));
        CHECK(state.Find("k") == nullptr);
        CHECK(note.View().Contains("another version"));
    }
}

TEST_CASE("Build state: paths are named once; the journal of a killed build and an older format", "[vsebuild][exec]")
{
    Sandbox s("state_paths");
    Text error = MakeText("");
    auto record = [](StringView key, StringView extra)
    {
        vsebuild::NodeRecord r;
        r.key = MakeText(key);
        for (const StringView path : {StringView("/usr/include/stdio.h"), extra})
        {
            vsebuild::StampedFile f;
            f.path = MakeText(path);
            f.size = 5;
            f.modified_ns = 99;
            f.header = true;
            r.files.Push(vse::Move(f));
        }
        return r;
    };
    {
        vsebuild::BuildState state;
        Text note = MakeText("");
        REQUIRE(state.Open(vsebuild::View(s.At(".vsebuild")), "1.0", &note, &error));
        REQUIRE(state.Append(record("a", "/src/a.h")));
        REQUIRE(state.Append(record("b", "/src/b.h")));
        // killed: the journal holds both, the second naming the shared path by number
    }
    {
        vsebuild::BuildState state;
        Text note = MakeText("");
        REQUIRE(state.Open(vsebuild::View(s.At(".vsebuild")), "1.0", &note, &error));
        CHECK(note.Length() == 0);
        REQUIRE(state.Find("b") != nullptr);
        CHECK(state.Find("b")->files[0].path == StringView("/usr/include/stdio.h"));
        CHECK(state.Find("b")->files[1].path == StringView("/src/b.h"));
        // A record appended to the journal read back whole continues its numbers.
        REQUIRE(state.Append(record("c", "/src/a.h")));
    }
    {
        vsebuild::BuildState state;
        Text note = MakeText("");
        REQUIRE(state.Open(vsebuild::View(s.At(".vsebuild")), "1.0", &note, &error));
        CHECK(note.Length() == 0);
        REQUIRE(state.Find("c") != nullptr);
        CHECK(state.Find("c")->files[1].path == StringView("/src/a.h"));
        CHECK(state.Find("a")->files[1].path == StringView("/src/a.h"));
        REQUIRE(state.Compact(&error));
    }
    {
        // Compacted: the state names each path once.
        Text text = MakeText("");
        REQUIRE(vsebuild::ReadWholeFile(vsebuild::View(s.At(".vsebuild/state")), &text));
        usize count = 0;
        StringView rest = text.View();
        for (usize at = rest.Find("/usr/include/stdio.h"); at < rest.Length(); at = rest.Find("/usr/include/stdio.h"))
        {
            ++count;
            rest = rest.Substring(at + 1);
        }
        CHECK(count == 1);
    }
    {
        // A state of the first format (the path on every file line) is dropped, and the tool goes on.
        Text old = MakeText("vsebuild-state\t1\t1.0\n");
        REQUIRE(vsebuild::WriteFileReplacing(vsebuild::View(s.At(".vsebuild/state")), old));
        vsebuild::BuildState state;
        Text note = MakeText("");
        REQUIRE(state.Open(vsebuild::View(s.At(".vsebuild")), "1.0", &note, &error));
        CHECK(note.Length() > 0);
        CHECK(state.Find("a") == nullptr);
    }
}

TEST_CASE("Executor: a second build runs nothing; a header, a flag, a deleted output rerun only their users",
          "[vsebuild][exec]")
{
    Sandbox s("incremental");
    Sources(s);
    Captured captured;
    {
        BuildGraph g;
        SmallProgram(s, &g);
        const BuildResult first = Build(g, Options(s, &captured));
        CHECK(first.ran == 3);
        CHECK(first.Succeeded());
        CHECK(s.Read("app") == StringView("a\nh\nb\nflag one\n"));
        CHECK_FALSE(s.Exists("obj/a.o.d"));  // read and removed
        const BuildResult second = Build(g, Options(s, &captured));
        CHECK(second.ran == 0);
        CHECK(second.up_to_date == 3);
        CHECK(s.Runs() == 3);

        s.Write("h.h", "h changed\n");  // the header a.o read: a.o and app, not b.o
        const BuildResult header = Build(g, Options(s, &captured));
        CHECK(header.ran == 2);
        CHECK(s.RunsOf("obj/b.o") == 1);
        CHECK(s.Read("app") == StringView("a\nh changed\nb\nflag one\n"));

        vsebuild::RemoveFile(vsebuild::View(s.At("obj/a.o")));  // a deleted output is made again
        const BuildResult deleted = Build(g, Options(s, &captured));
        CHECK(s.RunsOf("obj/a.o") == 3);
        CHECK(deleted.ran >= 1);
        CHECK(s.RunsOf("obj/b.o") == 1);
    }
    {
        BuildGraph g;
        SmallProgram(s, &g, "two");  // b.o's command changed: b.o and app
        const usize before_a = s.RunsOf("obj/a.o");
        const BuildResult flag = Build(g, Options(s, &captured));
        CHECK(flag.ran == 2);
        CHECK(s.RunsOf("obj/a.o") == before_a);
        CHECK(s.Read("app").View().Contains("flag two"));
    }
}

TEST_CASE("Executor: a header several commands read is asked once, and its change reruns all of them",
          "[vsebuild][exec]")
{
    Sandbox s("shared_header");
    s.Write("a.c", "a\n");
    s.Write("b.c", "b\n");
    s.Write("h.h", "h\n");
    Captured captured;
    BuildGraph g;
    g.Add(Compile(s, "obj/a.o", {"a.c"}, {"h.h"}));
    g.Add(Compile(s, "obj/b.o", {"b.c"}, {"h.h"}));
    Text error = MakeText("");
    REQUIRE(g.Finalize(&error));
    CHECK(Build(g, Options(s, &captured)).ran == 2);
    CHECK(Build(g, Options(s, &captured)).ran == 0);
    s.Write("h.h", "h changed\n");
    CHECK(Build(g, Options(s, &captured)).ran == 2);  // both read it, the cached answer is the same for both
    CHECK(Build(g, Options(s, &captured)).ran == 0);
    vsebuild::RemoveFile(
        vsebuild::View(s.At("h.h")));  // a deleted header reruns its users (the command reads it: they fail)
    const BuildResult deleted = Build(g, Options(s, &captured, 1));
    CHECK(deleted.up_to_date == 0);
    CHECK(deleted.failed >= 1);  // the first failure stops the build
}

TEST_CASE("Executor: a build that ran nothing does not write the state again", "[vsebuild][exec]")
{
    Sandbox s("state_untouched");
    Sources(s);
    Captured captured;
    BuildGraph g;
    SmallProgram(s, &g);
    REQUIRE(Build(g, Options(s, &captured)).ran == 3);
    const Text state_path = s.At(".vsebuild/state");
    vse::u64 size_before = 0;
    vse::i64 time_before = 0;
    REQUIRE(vsebuild::StatFile(vsebuild::View(state_path), &size_before, &time_before));
    const Text before = s.Read(".vsebuild/state");
    vse::ThisThread::SleepForMilliseconds(30);
    // Twice: the second finds the journal of the first gone and still writes nothing.
    for (int round = 0; round < 2; ++round)
    {
        const BuildResult again = Build(g, Options(s, &captured));
        CHECK(again.ran == 0);
        vse::u64 size_after = 0;
        vse::i64 time_after = 0;
        REQUIRE(vsebuild::StatFile(vsebuild::View(state_path), &size_after, &time_after));
        CHECK(time_after == time_before);
        CHECK(s.Read(".vsebuild/state") == before);
        CHECK_FALSE(s.Exists(".vsebuild/state.journal"));
    }
    // A header that changed makes a command run, and then the state is written.
    s.Write("h.h", "h changed\n");
    REQUIRE(Build(g, Options(s, &captured)).ran == 2);
    CHECK_FALSE(s.Read(".vsebuild/state") == before);
}

TEST_CASE("Executor: an output its command left untouched does not rerun what reads it (restat)", "[vsebuild][exec]")
{
    Sandbox s("restat");
    Sources(s);
    Captured captured;
    BuildGraph g;
    g.Add(Compile(s, "gen.h", {"a.c"}, {}, {"--write-if-changed"}));
    g.Add(Compile(s, "use.o", {"gen.h"}));
    Text error = MakeText("");
    REQUIRE(g.Finalize(&error));
    CHECK(Build(g, Options(s, &captured)).ran == 2);
    vse::ThisThread::SleepForMilliseconds(20);  // a later modification time, even on a coarse clock
    s.Write("a.c", "a\n");                      // the same text, written again: the generator runs
    const BuildResult same = Build(g, Options(s, &captured));
    CHECK(same.ran == 1);
    CHECK(s.RunsOf("gen.h") == 2);
    CHECK(s.RunsOf("use.o") == 1);  // gen.h kept its time: its reader is up to date
    s.Write("a.c", "other\n");
    CHECK(Build(g, Options(s, &captured)).ran == 2);
}

TEST_CASE("Executor: a killed build's journal is folded in: what finished does not run again", "[vsebuild][exec]")
{
    Sandbox s("journal");
    Sources(s);
    Captured captured;
    BuildGraph g;
    SmallProgram(s, &g);
    CHECK(Build(g, Options(s, &captured)).ran == 3);
    // As a build killed after its commands finished: the records only in the journal, no compacted state.
    s.Write(".vsebuild/state.journal", vsebuild::View(s.Read(".vsebuild/state")));
    REQUIRE(vsebuild::RemoveFile(vsebuild::View(s.At(".vsebuild/state"))));
    const BuildResult r = Build(g, Options(s, &captured));
    CHECK(r.ran == 0);
    CHECK(r.up_to_date == 3);
    CHECK(r.state_note.Length() == 0);
    CHECK(s.Exists(".vsebuild/state"));
    CHECK_FALSE(s.Exists(".vsebuild/state.journal"));
}

TEST_CASE("Executor: a journal with records beside an older state is written into the state", "[vsebuild][exec]")
{
    Sandbox s("journal_beside_state");
    Sources(s);
    Captured captured;
    BuildGraph g;
    SmallProgram(s, &g);
    CHECK(Build(g, Options(s, &captured)).ran == 3);
    // A killed build after an earlier one: `state` holds nothing, the journal holds the three records.
    const Text records = s.Read(".vsebuild/state");
    s.Write(".vsebuild/state.journal", vsebuild::View(records));
    const StringView text = records.View();
    s.Write(".vsebuild/state", text.Substring(0, text.IndexOf('\n') + 1));
    const BuildResult r = Build(g, Options(s, &captured));
    CHECK(r.ran == 0);
    CHECK(r.up_to_date == 3);
    CHECK(s.Read(".vsebuild/state") == records.View());  // the records are in `state` now
    CHECK_FALSE(s.Exists(".vsebuild/state.journal"));
}

TEST_CASE("Executor: a journal whose last record was cut short keeps the records before it", "[vsebuild][exec]")
{
    Sandbox s("journal_cut");
    Sources(s);
    Captured captured;
    BuildGraph g;
    SmallProgram(s, &g);
    CHECK(Build(g, Options(s, &captured)).ran == 3);
    // A build killed while it wrote its fourth record: the three whole ones, then part of another.
    Text journal = s.Read(".vsebuild/state");
    journal.Append("r\tobj/c.o\t0123");
    s.Write(".vsebuild/state.journal", vsebuild::View(journal));
    REQUIRE(vsebuild::RemoveFile(vsebuild::View(s.At(".vsebuild/state"))));
    const BuildResult r = Build(g, Options(s, &captured));
    CHECK(r.up_to_date == 3);
    CHECK(r.state_note.Length() == 0);
}

TEST_CASE("Executor: a dropped state is replaced at once, so a stopped build keeps its journal", "[vsebuild][exec]")
{
    Sandbox s("dropped");
    Text error = MakeText("");
    {
        vsebuild::BuildState state;
        Text note = MakeText("");
        REQUIRE(state.Open(vsebuild::View(s.At(".vsebuild")), "1.0", &note, &error));
        vsebuild::NodeRecord r;
        r.key = MakeText("old");
        REQUIRE(state.Append(vse::Move(r)));
        REQUIRE(state.Compact(&error));
    }
    {
        // A new tool version: the old state is dropped; this build finishes one command and is stopped (no Compact).
        vsebuild::BuildState state;
        Text note = MakeText("");
        REQUIRE(state.Open(vsebuild::View(s.At(".vsebuild")), "2.0", &note, &error));
        CHECK(note.View().Contains("another version"));
        vsebuild::NodeRecord r;
        r.key = MakeText("new");
        REQUIRE(state.Append(vse::Move(r)));
    }
    vsebuild::BuildState state;
    Text note = MakeText("");
    REQUIRE(state.Open(vsebuild::View(s.At(".vsebuild")), "2.0", &note, &error));
    CHECK(note.Length() == 0);
    CHECK(state.Find("new") != nullptr);
    CHECK(state.Find("old") == nullptr);
}

TEST_CASE("Executor: a header changed while its command ran makes the command run again", "[vsebuild][exec]")
{
    Sandbox s("header_race");
    Sources(s);
    Captured captured;
    BuildGraph g;
    // The compiler reads h.h, then h.h is edited before the compile ends.
    g.Add(Compile(s, "a.o", {"a.c"}, {"h.h"}, {"--modify", vsebuild::View(s.At("h.h"))}));
    Text error = MakeText("");
    REQUIRE(g.Finalize(&error));
    CHECK(Build(g, Options(s, &captured)).ran == 1);
    CHECK(Build(g, Options(s, &captured)).ran == 1);  // the edit was not compiled in: it runs again
}

TEST_CASE("Executor: a header a command of the build wrote just before is not a header changed while it ran",
          "[vsebuild][exec]")
{
    // A generated header is written a moment before the compile that reads it starts (inside the margin that guards
    // against an edit during the command): the next build still finds the compile up to date, also when the compiler
    // spells the header's path with `..`.
    for (const bool dots : {false, true})
    {
        Sandbox s(dots ? "generated_header_dots" : "generated_header");
        Sources(s);
        Captured captured;
        BuildGraph g;
        g.Add(Compile(s, "gen/h.h", {"a.c"}));
        g.Add(Compile(s, "a.o", {"b.c", "gen/h.h"}, {dots ? "gen/../gen/h.h" : "gen/h.h"}));
        Text error = MakeText("");
        REQUIRE(g.Finalize(&error));
        CHECK(Build(g, Options(s, &captured)).ran == 2);
        CHECK(Build(g, Options(s, &captured)).ran == 0);
    }
#if ENGINE_PLATFORM_WINDOWS
    // `cl` reports the header with backslashes, whatever the build's own spelling is.
    Sandbox s("generated_header_backslashes");
    Sources(s);
    Captured captured;
    BuildGraph g;
    g.Add(Compile(s, "gen/h.h", {"a.c"}));
    BuildNode reader = Compile(s, "a.o", {"b.c", "gen/h.h"});
    Text spelled = MakeText("");
    const Text header = s.At("gen/h.h");
    for (vse::usize i = 0; i < header.Length(); ++i)
    {
        spelled.Append(header.View()[i] == '/' ? '\\' : header.View()[i]);
    }
    reader.command.Push(MakeText("--dep"));
    reader.command.Push(vse::Move(spelled));
    reader.command.Push(MakeText("--show-includes=Note: including file:"));
    reader.deps = DepsKind::ShowIncludes;
    reader.show_includes_prefix = MakeText("Note: including file:");
    g.Add(vse::Move(reader));
    Text error = MakeText("");
    REQUIRE(g.Finalize(&error));
    CHECK(Build(g, Options(s, &captured)).ran == 2);
    CHECK(Build(g, Options(s, &captured)).ran == 0);
#endif
}

TEST_CASE("Executor: command lines are quoted for a shell; the progress counter counts every ended node",
          "[vsebuild][exec]")
{
    List<Text> command;
    for (const char* arg : {"cc", "-DLIST=a;b", "-DV=<1>", "x y", "it's", "plain/path.c", "*.c", "$HOME"})
    {
        command.Push(MakeText(arg));
    }
    Text line = MakeText("");
    vsebuild::AppendCommandLine(command, &line);
    CHECK(line == StringView("cc '-DLIST=a;b' '-DV=<1>' 'x y' 'it'\\''s' plain/path.c '*.c' '$HOME'"));

    Sandbox s("progress");
    Sources(s);
    Captured captured;
    BuildGraph g;
    SmallProgram(s, &g);
    CHECK(Build(g, Options(s, &captured, 1)).ran == 3);
    REQUIRE(vsebuild::RemoveFile(vsebuild::View(s.At("app"))));
    Captured progress;
    ExecOptions o = Options(s, &progress, 1);
    o.progress = true;
    CHECK(Build(g, o).ran == 1);
    INFO(progress.text.CStr());
    CHECK(progress.text.View().Contains("[2/3] compile app"));  // the two objects were up to date: ended all the same
}

TEST_CASE("Executor: a failed command leaves no output, skips its users and runs again", "[vsebuild][exec]")
{
    Sandbox s("failure");
    Sources(s);
    Captured captured;
    BuildGraph g;
    g.Add(Compile(s, "obj/a.o", {"a.c"}, {}, {"--fail", "--print=a.c:1: error: broken"}));
    g.Add(Compile(s, "obj/b.o", {"b.c"}));
    g.Add(Compile(s, "app", {"obj/a.o", "obj/b.o"}));
    Text error = MakeText("");
    REQUIRE(g.Finalize(&error));
    ExecOptions o = Options(s, &captured, 1);
    o.keep_going = 0;  // b.o still runs after a.o fails
    const BuildResult r = Build(g, o);
    CHECK(r.failed == 1);
    CHECK(r.skipped == 1);  // app
    CHECK_FALSE(r.Succeeded());
    CHECK_FALSE(s.Exists("obj/a.o"));  // the fake compiler wrote it, then failed: removed
    REQUIRE(r.failures.Size() == 1);
    CHECK(r.failures[0] == StringView("compile obj/a.o"));
    CHECK(captured.text.View().Contains("FAILED: compile obj/a.o\n"));
    CHECK(captured.text.View().Contains("--fail"));  // the full command line
    CHECK(captured.text.View().Contains("a.c:1: error: broken\n"));
    CHECK(captured.text.View().Contains("exit status 1"));

    const BuildResult again = Build(g, o);
    CHECK(again.failed == 1);  // a failed command is never recorded: it runs again
    CHECK(s.RunsOf("obj/a.o") == 2);
    CHECK(again.up_to_date == 1);  // b.o
}

TEST_CASE("Executor: --keep-going counts failures before it stops starting commands", "[vsebuild][exec]")
{
    Sandbox s("keep_going");
    Sources(s);
    Captured captured;
    BuildGraph g;
    for (const char* out : {"x1", "x2", "x3"})
    {
        g.Add(Compile(s, out, {"a.c"}, {}, {"--fail"}));
    }
    Text error = MakeText("");
    REQUIRE(g.Finalize(&error));
    ExecOptions o = Options(s, &captured, 1);
    const BuildResult stop_first = Build(g, o);
    CHECK(stop_first.failed == 1);
    CHECK(stop_first.skipped == 2);
    o.keep_going = 0;
    const BuildResult all = Build(g, o);
    CHECK(all.failed == 3);
    o.keep_going = 2;
    const BuildResult two = Build(g, o);
    CHECK(two.failed == 2);
    CHECK(two.skipped == 1);
}

TEST_CASE("Executor: renamed outputs appear only when the command succeeds", "[vsebuild][exec]")
{
    Sandbox s("renames");
    Sources(s);
    Captured captured;
    for (const bool fail : {false, true})
    {
        BuildGraph g;
        BuildNode n = Compile(s, fail ? "lib-bad.a.tmp" : "lib.a.tmp", {"a.c"}, {}, {});
        if (fail)
        {
            n.command.Push(MakeText("--fail"));
        }
        n.outputs.Clear();
        n.outputs.Push(s.At(fail ? "lib-bad.a" : "lib.a"));
        n.renames.Push(s.At(fail ? "lib-bad.a.tmp" : "lib.a.tmp"));
        n.renames.Push(s.At(fail ? "lib-bad.a" : "lib.a"));
        g.Add(vse::Move(n));
        Text error = MakeText("");
        REQUIRE(g.Finalize(&error));
        const BuildResult r = Build(g, Options(s, &captured));
        CHECK(r.failed == (fail ? 1u : 0u));
    }
    CHECK(s.Read("lib.a") == StringView("a\n"));
    CHECK_FALSE(s.Exists("lib.a.tmp"));
    CHECK_FALSE(s.Exists("lib-bad.a"));
    CHECK_FALSE(s.Exists("lib-bad.a.tmp"));
}

TEST_CASE("Executor: /showIncludes lines are headers, not output", "[vsebuild][exec]")
{
    Sandbox s("show_includes");
    Sources(s);
    Captured captured;
    BuildGraph g;
    BuildNode n = Compile(s, "a.obj", {"a.c"}, {}, {});
    n.command.Push(MakeText("--dep"));
    n.command.Push(s.At("h.h"));
    n.command.Push(MakeText("--show-includes=Note: including file:"));
    n.command.Push(MakeText("--print=a.c(3): warning C4100"));
    n.deps = DepsKind::ShowIncludes;
    n.show_includes_prefix = MakeText("Note: including file:");
    g.Add(vse::Move(n));
    Text error = MakeText("");
    REQUIRE(g.Finalize(&error));
    CHECK(Build(g, Options(s, &captured)).ran == 1);
    CHECK(captured.text.View().Contains("a.c(3): warning C4100"));
    CHECK_FALSE(captured.text.View().Contains("Note: including file:"));
    CHECK(Build(g, Options(s, &captured)).ran == 0);
    s.Write("h.h", "other\n");
    CHECK(Build(g, Options(s, &captured)).ran == 1);
}

TEST_CASE("Executor: a missing input fails its command and names the file", "[vsebuild][exec]")
{
    Sandbox s("missing");
    Captured captured;
    BuildGraph g;
    g.Add(Compile(s, "a.o", {"nowhere.c"}));
    Text error = MakeText("");
    REQUIRE(g.Finalize(&error));
    const BuildResult r = Build(g, Options(s, &captured));
    CHECK(r.failed == 1);
    CHECK(captured.text.View().Contains("missing input"));
    CHECK(captured.text.View().Contains("nowhere.c (and no command makes it)"));
    CHECK(s.Runs() == 0);
}

namespace
{

struct StopAfter
{
    vse::Atomic<int>* stop;
    vse::Atomic<int> done{0};
    int after;
};

void CountAndStop(void* user, usize)
{
    StopAfter* s = static_cast<StopAfter*>(user);
    if (s->done.FetchAdd(1) + 1 >= s->after)
    {
        s->stop->Store(1);
    }
}

}  // namespace

TEST_CASE("Executor: a stopped build kills what runs, keeps what finished and resumes", "[vsebuild][exec]")
{
    Sandbox s("interrupt");
    Sources(s);
    Captured captured;
    // Two short commands, whose completion stops the build, and six that would take 20 s each: a build that waited for
    // the running ones instead of killing them could not end in time, on however loaded a machine. The six read their
    // delay from a file, so the resumed build runs the very same commands, quickly.
    s.Write("delay", "20000");
    const Text delay = s.At("delay");  // At() returns a temporary
    Text slow = MakeText("--sleep-ms-file=");
    slow.Append(delay.View());
    BuildGraph g;
    for (int i = 0; i < 8; ++i)
    {
        Text out = MakeText("slow");
        out.Append(static_cast<char>('0' + i));
        g.Add(Compile(s, out, {"a.c"}, {}, {i < 2 ? "--sleep-ms=300" : slow.CStr()}));
    }
    Text error = MakeText("");
    REQUIRE(g.Finalize(&error));
    vse::Atomic<int> stop{0};
    StopAfter hook{&stop, {}, 2};
    ExecOptions o = Options(s, &captured, 2);
    o.stop = &stop;
    o.node_done = &CountAndStop;
    o.node_done_user = &hook;
    const vse::u64 started = vse::os::MonotonicTimeNanos();
    const BuildResult first = Build(g, o);
    CHECK(first.interrupted);
    CHECK(first.ran >= 2);
    CHECK(first.ran < 8);
    CHECK(first.ran + first.skipped == 8);
    // Killed, not waited for.
    CHECK(vse::os::MonotonicTimeNanos() - started < 15000000000ull);
    // An output is whole or absent.
    for (usize i = 0; i < 8; ++i)
    {
        Text out = MakeText("slow");
        out.Append(static_cast<char>('0' + i));
        CHECK((!s.Exists(out) || s.Read(out) == StringView("a\n")));
    }

    o.stop = nullptr;
    o.node_done = nullptr;
    s.Write("delay", "10");
    const BuildResult resumed = Build(g, o);
    CHECK(resumed.up_to_date == first.ran);
    CHECK(resumed.ran == 8 - first.ran);
    CHECK(s.Runs() >= 8);
}

TEST_CASE("Executor: a damaged state rebuilds everything, with a warning", "[vsebuild][exec]")
{
    Sandbox s("damaged");
    Sources(s);
    Captured captured;
    BuildGraph g;
    SmallProgram(s, &g);
    CHECK(Build(g, Options(s, &captured)).ran == 3);
    Text state = s.Read(".vsebuild/state");
    REQUIRE(state.Length() > 40);
    s.Write(".vsebuild/state", state.View().Substring(0, state.Length() - 20));
    const BuildResult r = Build(g, Options(s, &captured));
    CHECK(r.ran == 3);
    CHECK(r.state_note.View().Contains("damaged"));
    CHECK(captured.text.View().Contains("warning: the build state was damaged"));
    CHECK(Build(g, Options(s, &captured)).ran == 0);

    ExecOptions other = Options(s, &captured);
    other.tool_version = MakeText("newer");
    CHECK(Build(g, other).ran == 3);
}

TEST_CASE("Executor: the results do not depend on the number of jobs", "[vsebuild][exec]")
{
    Text one = MakeText("");
    for (const usize jobs : {usize{1}, usize{8}})
    {
        Sandbox s(jobs == 1 ? "jobs1" : "jobs8");
        Sources(s);
        Captured captured;
        BuildGraph g;
        for (int i = 0; i < 12; ++i)
        {
            Text out = MakeText("o");
            out.Append(static_cast<char>('a' + i));
            g.Add(Compile(s, out, {i % 2 == 0 ? StringView("a.c") : StringView("b.c")}, {"h.h"}));
        }
        BuildNode all;
        all.description = MakeText("all");
        for (int i = 0; i < 12; ++i)
        {
            Text out = MakeText("o");
            out.Append(static_cast<char>('a' + i));
            all.inputs.Push(s.At(out));
        }
        all.outputs.Push(MakeText("all"));  // a group
        g.Add(vse::Move(all));
        Text error = MakeText("");
        REQUIRE(g.Finalize(&error));
        const BuildResult r = Build(g, Options(s, &captured, jobs));
        CHECK(r.ran == 12);
        Text joined = MakeText("");
        for (int i = 0; i < 12; ++i)
        {
            Text out = MakeText("o");
            out.Append(static_cast<char>('a' + i));
            joined.Append(vsebuild::View(s.Read(out)));
        }
        if (jobs == 1)
        {
            one = vse::Move(joined);
        }
        else
        {
            CHECK(joined == one.View());
        }
    }
}

TEST_CASE("Executor: 10,000 nodes are linked and scheduled without quadratic cost", "[vsebuild][exec]")
{
    Sandbox s("large");
    Captured captured;
    // Groups only (no processes): 100 layers of 100, each node waiting for 3 of the layer before, and one node that
    // 100 * 100 wait for at the end (a fan-in) after one with 10,000 dependents (a fan-out).
    BuildGraph g;
    BuildNode root;
    root.description = MakeText("root");
    root.outputs.Push(MakeText("root"));
    g.Add(vse::Move(root));
    for (usize layer = 0; layer < 100; ++layer)
    {
        for (usize k = 0; k < 100; ++k)
        {
            BuildNode n;
            vse::StringBuilder<vse::HeapAllocator> name(vse::HeapAllocator::Default());
            name.Append('n').AppendUInt(layer).Append('_').AppendUInt(k);
            n.description = MakeText(name.View());
            n.outputs.Push(MakeText(name.View()));
            n.inputs.Push(MakeText("root"));
            if (layer > 0)
            {
                for (usize d = 0; d < 3; ++d)
                {
                    vse::StringBuilder<vse::HeapAllocator> dep(vse::HeapAllocator::Default());
                    dep.Append('n').AppendUInt(layer - 1).Append('_').AppendUInt((k + d * 37) % 100);
                    n.inputs.Push(MakeText(dep.View()));
                }
            }
            g.Add(vse::Move(n));
        }
    }
    BuildNode last;
    last.description = MakeText("last");
    last.outputs.Push(MakeText("last"));
    for (usize k = 0; k < 100; ++k)
    {
        vse::StringBuilder<vse::HeapAllocator> dep(vse::HeapAllocator::Default());
        dep.Append("n99_").AppendUInt(k);
        last.inputs.Push(MakeText(dep.View()));
    }
    g.Add(vse::Move(last));
    const vse::u64 started = vse::os::MonotonicTimeNanos();
    Text error = MakeText("");
    REQUIRE(g.Finalize(&error));
    const BuildResult r = Build(g, Options(s, &captured, 8));
    const vse::u64 elapsed_ms = (vse::os::MonotonicTimeNanos() - started) / 1000000;
    CHECK(r.Succeeded());
    CHECK(r.ran == 0);
    INFO(elapsed_ms);
    // Linear work is a few milliseconds here; a quadratic step over 10,000 nodes (10^8) would take seconds, more
    // under the sanitizers.
    CHECK(elapsed_ms < 3000);
}

namespace
{

// The number of records a state directory holds, as the next build would load them.
usize StateRecords(const Sandbox& s)
{
    vsebuild::BuildState state;
    Text note = MakeText("");
    Text error = MakeText("");
    REQUIRE(state.Open(vsebuild::View(s.At(".vsebuild")), "test", &note, &error));
    const usize size = state.Size();
    REQUIRE(state.Compact(&error));
    return size;
}

}  // namespace

TEST_CASE("a build told the tree's outputs drops the records of outputs the tree no longer has", "[exec]")
{
    Sandbox s("prune");
    Sources(s);
    Captured captured;
    {
        BuildGraph g;
        SmallProgram(s, &g);
        const BuildResult r = Build(g, Options(s, &captured));
        REQUIRE(r.ran == 3);
    }
    REQUIRE(StateRecords(s) == 3);

    // b.c went away: the graph has a.o and the program; a build of a part of the tree keeps every record.
    BuildGraph part;
    part.Add(Compile(s, "obj/a.o", {"a.c"}, {"h.h"}));
    part.Add(Compile(s, "app", {"obj/a.o"}));
    Text error = MakeText("");
    REQUIRE(part.Finalize(&error));
    REQUIRE(Build(part, Options(s, &captured)).failed == 0);
    REQUIRE(StateRecords(s) == 3);

    // Told what the whole tree produces, the build drops obj/b.o's record.
    const List<Text> known = [&]
    {
        List<Text> k;
        k.Push(s.At("obj/a.o"));
        k.Push(s.At("app"));
        return k;
    }();
    ExecOptions o = Options(s, &captured);
    o.known_outputs = &known;
    REQUIRE(Build(part, o).failed == 0);
    REQUIRE(StateRecords(s) == 2);
    vsebuild::BuildState state;
    Text note = MakeText("");
    REQUIRE(state.Open(vsebuild::View(s.At(".vsebuild")), "test", &note, &error));
    CHECK(state.Find(vsebuild::View(s.At("obj/b.o"))) == nullptr);
    CHECK(state.Find(vsebuild::View(s.At("obj/a.o"))) != nullptr);
    REQUIRE(state.Compact(&error));
}

TEST_CASE("a copy node copies the file itself, and again only when the source changes", "[exec]")
{
    Sandbox s("copy");
    s.Write("src.bin", "abc\n");
    Captured captured;
    auto graph = [&](BuildGraph* g)
    {
        BuildNode n;
        n.description = MakeText("copy src.bin");
        n.command.Push(MakeText(vsebuild::kCopyCommand));
        n.command.Push(s.At("src.bin"));
        n.command.Push(s.At("out/dst.bin"));  // the directory is made
        n.inputs.Push(s.At("src.bin"));
        n.outputs.Push(s.At("out/dst.bin"));
        g->Add(vse::Move(n));
        Text error = MakeText("");
        REQUIRE(g->Finalize(&error));
    };
    {
        BuildGraph g;
        graph(&g);
        const BuildResult r = Build(g, Options(s, &captured));
        CHECK(r.ran == 1);
        Text copied = MakeText("");
        REQUIRE(vsebuild::ReadWholeFile(vsebuild::View(s.At("out/dst.bin")), &copied));
        CHECK(copied.View() == StringView("abc\n"));
    }
    {
        BuildGraph g;
        graph(&g);
        const BuildResult r = Build(g, Options(s, &captured));
        CHECK(r.ran == 0);
        CHECK(r.up_to_date == 1);
    }
    {
        s.Write("src.bin", "changed\n");
        BuildGraph g;
        graph(&g);
        const BuildResult r = Build(g, Options(s, &captured));
        CHECK(r.ran == 1);
        Text copied = MakeText("");
        REQUIRE(vsebuild::ReadWholeFile(vsebuild::View(s.At("out/dst.bin")), &copied));
        CHECK(copied.View() == StringView("changed\n"));
    }
    {
        // A source that is not there fails the node.
        BuildGraph g;
        BuildNode n;
        n.description = MakeText("copy nothing");
        n.command.Push(MakeText(vsebuild::kCopyCommand));
        n.command.Push(s.At("missing.bin"));
        n.command.Push(s.At("out/other.bin"));
        n.outputs.Push(s.At("out/other.bin"));
        g.Add(vse::Move(n));
        Text error = MakeText("");
        REQUIRE(g.Finalize(&error));
        const BuildResult r = Build(g, Options(s, &captured));
        CHECK(r.failed == 1);
        CHECK(captured.text.View().Contains("cannot copy"));
    }
}

TEST_CASE("a node's post commands run after it, and one that fails fails the node", "[exec]")
{
    Sandbox s("post");
    s.Write("a.c", "a\n");
    Captured captured;
    auto node = [&](vse::InitializerList<StringView> post)
    {
        BuildNode n = Compile(s, "app", {"a.c"});
        List<Text> command;
        for (const StringView a : post)
        {
            command.Push(MakeText(a));
        }
        n.post_commands.Push(vse::Move(command));
        return n;
    };
    {
        // The post command writes beside the output (as split-debug.sh writes <program>.debug).
        BuildGraph g;
        g.Add(node({vse::build_paths::FAKE_COMPILER_PATH, "--out", vsebuild::View(s.At("app.debug")), "--in",
                    vsebuild::View(s.At("app"))}));
        Text error = MakeText("");
        REQUIRE(g.Finalize(&error));
        const BuildResult r = Build(g, Options(s, &captured));
        CHECK(r.ran == 1);
        CHECK(s.Exists("app.debug"));
    }
    {
        // A post command that fails (the fake compiler's --fail: exit status 1; a program on every platform, unlike
        // /bin/sh).
        BuildGraph g;
        g.Add(node({vse::build_paths::FAKE_COMPILER_PATH, "--out", vsebuild::View(s.At("post.out")), "--fail"}));
        Text error = MakeText("");
        REQUIRE(g.Finalize(&error));
        const BuildResult r = Build(g, Options(s, &captured));
        CHECK(r.failed == 1);
        CHECK(captured.text.View().Contains("--fail: exit status 1"));
        CHECK_FALSE(s.Exists("app"));  // a failed node's outputs are deleted
    }
#if !ENGINE_PLATFORM_WINDOWS
    {
        // Ended by a signal: said so, not as an exit status.
        BuildGraph g;
        g.Add(node({"/bin/sh", "-c", "kill -TERM $$"}));
        Text error = MakeText("");
        REQUIRE(g.Finalize(&error));
        const BuildResult r = Build(g, Options(s, &captured));
        CHECK(r.failed == 1);
        CHECK(captured.text.View().Contains("ended by signal 15"));
    }
#endif  // a signal is POSIX's: Windows has no signal end to report
}
