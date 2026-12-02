#include "test/git_state.h"

#include "algorithm.h"
#include "exec/files.h"
#include "os/os.h"
#include "test/catalog.h"
#include "test/process_run.h"

namespace vsebuild
{

namespace
{

Text GitTrim(vse::StringView text)
{
    vse::usize a = 0;
    vse::usize b = text.Length();
    while (a < b && (text[a] == ' ' || text[a] == '\t' || text[a] == '\r' || text[a] == '\n'))
    {
        ++a;
    }
    while (b > a && (text[b - 1] == ' ' || text[b - 1] == '\t' || text[b - 1] == '\r' || text[b - 1] == '\n'))
    {
        --b;
    }
    return MakeText(text.Substring(a, b - a));
}

List<Text> Args(vse::InitializerList<vse::StringView> words)
{
    List<Text> out;
    for (const vse::StringView w : words)
    {
        out.Push(MakeText(w));
    }
    return out;
}

// The lines of a text without empty ones.
void GitLines(vse::StringView text, List<Text>* out)
{
    vse::usize start = 0;
    while (start < text.Length())
    {
        vse::usize end = start;
        while (end < text.Length() && text[end] != '\n')
        {
            ++end;
        }
        const Text line = GitTrim(text.Substring(start, end - start));
        if (line.Length() > 0)
        {
            out->Push(MakeText(line.View()));
        }
        start = end + 1;
    }
}

bool IsAncestor(const GitCheckout& git, vse::StringView older, vse::StringView newer)
{
    Text out = MakeText("");
    return RunGit(git, Args({"merge-base", "--is-ancestor", older, newer}), &out);
}

bool IsCommit(const GitCheckout& git, vse::StringView name)
{
    Text out = MakeText("");
    const Text spec = Concat({name, "^{commit}"});
    return RunGit(git, Args({"rev-parse", "-q", "--verify", spec.View()}), &out);
}

Text ShortCommit(vse::StringView commit)
{
    return MakeText(commit.Substring(0, commit.Length() < 12 ? commit.Length() : 12));
}

// The record's path in this checkout's own git directory.
bool DayRecordPath(const GitCheckout& git, Text* path)
{
    Text out = MakeText("");
    if (!RunGit(git, Args({"rev-parse", "--git-path", "test-phase-base"}), &out))
    {
        return false;
    }
    const Text p = GitTrim(out.View());
    if (p.Length() == 0)
    {
        return false;
    }
    const bool absolute = p.View()[0] == '/' || (p.Length() > 1 && p.View()[1] == ':');
    *path = absolute ? MakeText(p.View()) : JoinPath(git.root, p.View());
    return true;
}

}  // namespace

bool RunGit(const GitCheckout& git, const List<Text>& arguments, Text* out)
{
    ProgramRun run;
    run.program = MakeText("git");
    run.search_path = true;
    run.arguments.Push(MakeText("-C"));
    run.arguments.Push(MakeText(git.root.View()));
    for (const Text& a : arguments)
    {
        run.arguments.Push(MakeText(a.View()));
    }
    run.working_directory = MakeText(git.root.View());
    static vse::Atomic<vse::u64> counter(0);
    run.output_file = Concat({git.scratch_dir.View(), "/git-", DecimalText(vse::os::MonotonicTimeNanos()).View(), "-",
                              DecimalText(counter.FetchAdd(1)).View(), ".out"});
    run.stderr_file = Concat({run.output_file.View(), ".err"});  // git's messages are not its answers
    run.timeout_seconds = 120;
    if (!MakeDirectories(git.scratch_dir.View()))
    {
        return false;
    }
    const ProgramResult result = RunProgram(run);
    *out = MakeText("");
    ReadWholeFile(run.output_file.View(), out);
    RemoveFile(run.output_file.View());
    RemoveFile(run.stderr_file.View());
    return result.started && !result.timed_out && result.exit.Succeeded();
}

void ChooseDiffBase(const GitCheckout& git, vse::StringView since, DiffBase* out)
{
    Text phase_start_text = MakeText("");
    const Text phase_start = RunGit(git, Args({"log", "-1", "--format=%H", "--", "CURRENT_PHASE"}), &phase_start_text)
                                 ? GitTrim(phase_start_text.View())
                                 : MakeText("");
    if (since.Length() > 0)
    {
        out->commit = MakeText(since);
        out->why = MakeText("--since");
        return;
    }
    Text record_path = MakeText("");
    Text recorded_text = MakeText("");
    if (DayRecordPath(git, &record_path) && ReadWholeFile(record_path.View(), &recorded_text))
    {
        const Text recorded = GitTrim(recorded_text.View());
        if (!IsCommit(git, recorded.View()) || !IsAncestor(git, recorded.View(), "HEAD"))
        {
            out->note = Concat({"the recorded day start ", ShortCommit(recorded.View()).View(),
                                " is not an ancestor of HEAD (a rebase or another branch); ignored"});
        }
        else if (phase_start.Length() > 0 && !IsAncestor(git, phase_start.View(), recorded.View()))
        {
            out->note = Concat({"the recorded day start ", ShortCommit(recorded.View()).View(),
                                " is older than the phase's start; ignored"});
        }
        else
        {
            out->commit = MakeText(recorded.View());
            out->why = MakeText("the day start recorded by --start-day");
            return;
        }
    }
    Text upstream_text = MakeText("");
    const Text upstream = RunGit(git, Args({"merge-base", "HEAD", "@{upstream}"}), &upstream_text)
                              ? GitTrim(upstream_text.View())
                              : MakeText("");
    if (upstream.Length() > 0 && (phase_start.Length() == 0 || IsAncestor(git, phase_start.View(), upstream.View())))
    {
        out->commit = MakeText(upstream.View());
        out->why = MakeText(
            "the merge-base with the upstream branch (no day start recorded: scripts/test-phase.sh --start-day)");
        Text head = MakeText("");
        RunGit(git, Args({"rev-parse", "HEAD"}), &head);
        if (GitTrim(head.View()).View() == upstream.View())
        {
            out->note = MakeText(
                "HEAD is pushed and no day start is recorded, so only the working tree counts: commits of this day "
                "that are already pushed are left out (record the day's start with --start-day REF)");
        }
        return;
    }
    if (phase_start.Length() > 0)
    {
        out->commit = MakeText(phase_start.View());
        out->why = MakeText("the last commit that changed CURRENT_PHASE (the start of the phase)");
    }
    else
    {
        out->commit = MakeText("HEAD");
        out->why = MakeText("HEAD (no commit changed CURRENT_PHASE)");
    }
}

bool ChangedPaths(const GitCheckout& git, vse::StringView base, List<Text>* out)
{
    Text diff = MakeText("");
    Text others = MakeText("");
    if (!RunGit(git, Args({"diff", "--name-only", "--no-renames", base, "--"}), &diff) ||
        !RunGit(git, Args({"ls-files", "--others", "--exclude-standard"}), &others))
    {
        return false;
    }
    List<Text> lines;
    GitLines(diff.View(), &lines);
    GitLines(others.View(), &lines);
    vse::Sort(vse::Span<Text>(lines.Data(), lines.Size()),
              [](const Text& a, const Text& b) { return a.View() < b.View(); });
    for (const Text& l : lines)
    {
        if (out->Size() == 0 || (*out)[out->Size() - 1].View() != l.View())
        {
            out->Push(MakeText(l.View()));
        }
    }
    return true;
}

bool OnlyAddedLines(const GitCheckout& git, vse::StringView base, vse::StringView path)
{
    Text tracked = MakeText("");
    if (!RunGit(git, Args({"ls-files", "--error-unmatch", "--", path}), &tracked))
    {
        return true;  // untracked: a new file
    }
    Text patch = MakeText("");
    if (!RunGit(git, Args({"diff", "-U0", "--no-renames", base, "--", path}), &patch))
    {
        return false;
    }
    // The lines as they are: a removed line of blanks still starts with `-`.
    List<Text> lines;
    vse::usize at = 0;
    while (at < patch.Length())
    {
        vse::usize end = at;
        while (end < patch.Length() && patch.View()[end] != '\n')
        {
            ++end;
        }
        vse::usize stop = end;
        if (stop > at && patch.View()[stop - 1] == '\r')
        {
            --stop;
        }
        lines.Push(MakeText(patch.View().Substring(at, stop - at)));
        at = end + 1;
    }
    for (const Text& l : lines)
    {
        const vse::StringView line = l.View();
        if (line.Length() > 0 && line[0] == '-' && !line.StartsWith("---"))
        {
            return false;
        }
        if (path == "CMakeLists.txt" && line.Length() > 0 && line[0] == '+' && !line.StartsWith("+++"))
        {
            vse::StringView rest = line.Substring(1);
            while (rest.Length() > 0 && (rest[0] == ' ' || rest[0] == '\t'))
            {
                rest = rest.Substring(1);
            }
            if (!(rest.Length() == 0 || rest[0] == '#' || rest.StartsWith("add_subdirectory(")))
            {
                return false;
            }
        }
    }
    return true;
}

bool RecordDayStart(const GitCheckout& git, vse::StringView ref, Text* commit, Text* subject, Text* record, Text* error)
{
    const vse::StringView name = ref.Length() > 0 ? ref : vse::StringView("HEAD");
    Text out = MakeText("");
    const Text spec = Concat({name, "^{commit}"});
    if (!RunGit(git, Args({"rev-parse", "-q", "--verify", spec.View()}), &out))
    {
        *error = Concat({"--start-day: '", name, "' is not a commit"});
        return false;
    }
    *commit = GitTrim(out.View());
    if (!DayRecordPath(git, record))
    {
        *error = Concat({"--start-day: not in a git checkout (", git.root.View(), ")"});
        return false;
    }
    Text line = MakeText("");
    RunGit(git, Args({"log", "-1", "--format=%s", commit->View()}), &line);
    *subject = GitTrim(line.View());
    if (!WriteFileReplacing(record->View(), Concat({commit->View(), "\n"}).View()))
    {
        *error = Concat({"cannot write ", record->View()});
        return false;
    }
    return true;
}

}  // namespace vsebuild
