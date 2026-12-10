#include "exec/executor.h"

#include "deps/depfile.h"
#include "exec/build_state.h"
#include "exec/files.h"

#include "containers/hash.h"
#include "jobs/counter.h"
#include "jobs/job.h"
#include "jobs/scheduler.h"
#include "jobs/topology.h"
#include "lang/initializer_list.h"
#include "log/output.h"
#include "os/console.h"
#include "os/os.h"
#include "os/process.h"
#include "os/signal.h"
#include "string/string.h"
#include "sync/mutex.h"
#include "sync/thread.h"

namespace vsebuild
{
namespace
{

// How a command ended, for a failure message: `exit status <n>` or `ended by signal <n>`.
void AppendExit(const vse::os::ProcessExit& exit, Text* out)
{
    vse::StringBuilder<vse::HeapAllocator> b(vse::HeapAllocator::Default());
    if (exit.signaled)
    {
        b.Append("ended by signal ").AppendInt(exit.signal);
    }
    else
    {
        b.Append("exit status ").AppendInt(exit.code);
    }
    out->Append(b.View());
}

using vse::StringView;
using vse::usize;

constexpr vse::u64 kSecondSeed = vse::kFnv1a64Basis ^ 0x9e3779b97f4a7c15ull;
constexpr vse::i64 kAbsent = -1;  // the modification time a record keeps for a file that was not there
constexpr vse::u64 kHeaderMarginMs = 20;

// A path with its `.` and `..` parts folded away, by the text alone (no file system): `a/b/../c` is `a/c`. A command
// reports a header as the compiler found it (`src/host/../../gen/x.h`), the graph names the file by its own path.
Text CollapseDots(StringView path)
{
    List<Text> parts;
    usize start = 0;
    for (usize i = 0; i <= path.Length(); ++i)
    {
        if (i != path.Length() && path[i] != '/')
        {
            continue;
        }
        const StringView part = path.Substring(start, i - start);
        start = i + 1;
        if (part == StringView(".") && i != path.Length())
        {
            continue;
        }
        if (part == StringView("..") && parts.Size() > 1 && parts[parts.Size() - 1].View() != StringView(".."))
        {
            parts.Pop();
            continue;
        }
        parts.Push(MakeText(part));
    }
    Text out = MakeText("");
    for (usize k = 0; k < parts.Size(); ++k)
    {
        if (k > 0)
        {
            out.Append('/');
        }
        out.Append(parts[k].View());
    }
    return out;
}

// `/` for every `\`: `cl` reports a header with backslashes, and the graph (which says whether a command of this build
// wrote it) names files with forward slashes.
Text ForwardSlashes(StringView path)
{
    Text out = MakeText("");
    for (usize i = 0; i < path.Length(); ++i)
    {
        out.Append(path[i] == '\\' ? '/' : path[i]);
    }
    return out;
}

enum class Outcome : vse::u8
{
    Ran,
    UpToDate,
    Group,
    Failed,
    Skipped,
    Interrupted,
};

void AddHashed(vse::Fnv1a64Builder* a, vse::Fnv1a64Builder* b, StringView text)
{
    a->AddText(text).AddByte(0);
    b->AddText(text).AddByte(0);
}

void AddHashedList(vse::Fnv1a64Builder* a, vse::Fnv1a64Builder* b, const List<Text>& list)
{
    for (const Text& t : list)
    {
        AddHashed(a, b, t);
    }
    a->AddByte(1);
    b->AddByte(1);
}

// Whether a shell would read an argument differently unquoted: anything but letters, digits and `_-+=/.,:@%`.
bool NeedsQuotes(StringView arg)
{
    if (arg.Length() == 0)
    {
        return true;
    }
    for (usize i = 0; i < arg.Length(); ++i)
    {
        const char c = arg[i];
        const bool safe = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
                          c == '-' || c == '+' || c == '=' || c == '/' || c == '.' || c == ',' || c == ':' ||
                          c == '@' || c == '%';
        if (!safe)
        {
            return true;
        }
    }
    return false;
}

void Stamp(StringView path, bool header, StampedFile* out)
{
    out->path = MakeText(path);
    out->header = header;
    if (!StatFile(path, &out->size, &out->modified_ns))
    {
        out->size = 0;
        out->modified_ns = kAbsent;
    }
}

bool StampUnchanged(const StampedFile& f)
{
    vse::u64 size = 0;
    vse::i64 modified = kAbsent;
    if (!StatFile(f.path, &size, &modified))
    {
        return f.modified_ns == kAbsent;
    }
    return size == f.size && modified == f.modified_ns;
}

// The state of one build, shared by the jobs that run it.
class Run
{
public:
    Run(const BuildGraph& graph, const ExecOptions& options, BuildResult* result)
        : graph_(graph), options_(options), result_(result)
    {
    }

    BuildState state;
    usize token_limit = 1;

    void Prepare()
    {
        const usize n = graph_.Size();
        waiting_.Resize(n);
        blocked_.Resize(n);
        weight_.Resize(n);
        ended_ns_.Resize(n);
        for (usize i = 0; i < n; ++i)
        {
            waiting_[i] = graph_.DependencyCount(i);
            blocked_[i] = 0;
            ended_ns_[i] = 0;
        }
        // The longest remaining path from each node, by the recorded durations (1 ms when unknown), so the slow
        // chain starts first.
        const List<usize>& order = graph_.Order();
        for (usize k = order.Size(); k > 0; --k)
        {
            const usize i = order[k - 1];
            vse::u64 own = graph_.IsGroup(i) ? 0 : 1;
            if (!graph_.IsGroup(i))
            {
                const NodeRecord* r = state.Find(graph_.Node(i).outputs[0]);
                if (r != nullptr && r->duration_ms > 0)
                {
                    own = r->duration_ms;
                }
            }
            vse::u64 longest = 0;
            for (const usize d : graph_.Dependents(i))
            {
                longest = weight_[d] > longest ? weight_[d] : longest;
            }
            weight_[i] = own + longest;
        }
        for (usize i = 0; i < n; ++i)
        {
            if (waiting_[i] == 0)
            {
                Push(i);
            }
        }
    }

    // Starts the first tokens (main thread, before it helps).
    void StartTokens(vse::jobs::Counter& counter)
    {
        counter_ = &counter;
        vse::LockGuard<vse::Mutex> lock(mutex_);
        SpawnTokensLocked();
    }

    static vse::jobs::Job Token(Run* run)
    {
        run->TokenLoop();
        co_return;
    }

private:
    // A token runs ready nodes until none is left; tokens are at most `token_limit`, so a node with many dependents
    // never floods the scheduler's queues.
    void TokenLoop()
    {
        for (;;)
        {
            usize node = 0;
            bool run = false;
            {
                vse::LockGuard<vse::Mutex> lock(mutex_);
                if (heap_.Size() == 0)
                {
                    --tokens_;
                    return;
                }
                node = Pop();
                run = !stopping_ && !StopRequested();
                if (!run && StopRequested())
                {
                    result_->interrupted = true;
                }
            }
            const Outcome outcome = run ? Execute(node) : Outcome::Skipped;
            Finish(node, outcome);
            if (options_.node_done != nullptr)
            {
                options_.node_done(options_.node_done_user, node);
            }
        }
    }

    bool StopRequested() const
    {
        return options_.stop != nullptr && options_.stop->Load(vse::MemoryOrder::Acquire) > 0;
    }

    void SpawnTokensLocked()
    {
        while (tokens_ < token_limit && tokens_ < heap_.Size())
        {
            ++tokens_;
            vse::jobs::Spawn(*counter_, Token(this));
        }
    }

    // A max-heap of ready nodes by weight (the lower index first on a tie).
    bool Before(usize a, usize b) const { return weight_[a] > weight_[b] || (weight_[a] == weight_[b] && a < b); }

    void Push(usize node)
    {
        heap_.Push(node);
        usize i = heap_.Size() - 1;
        while (i > 0 && Before(heap_[i], heap_[(i - 1) / 2]))
        {
            const usize parent = (i - 1) / 2;
            const usize t = heap_[i];
            heap_[i] = heap_[parent];
            heap_[parent] = t;
            i = parent;
        }
    }

    usize Pop()
    {
        const usize top = heap_[0];
        heap_[0] = heap_[heap_.Size() - 1];
        heap_.Pop();
        usize i = 0;
        for (;;)
        {
            const usize l = 2 * i + 1;
            const usize r = l + 1;
            usize best = i;
            if (l < heap_.Size() && Before(heap_[l], heap_[best]))
            {
                best = l;
            }
            if (r < heap_.Size() && Before(heap_[r], heap_[best]))
            {
                best = r;
            }
            if (best == i)
            {
                break;
            }
            const usize t = heap_[i];
            heap_[i] = heap_[best];
            heap_[best] = t;
            i = best;
        }
        return top;
    }

    void Finish(usize node, Outcome outcome)
    {
        vse::LockGuard<vse::Mutex> lock(mutex_);
        switch (outcome)
        {
        case Outcome::Ran: ++result_->ran; break;
        case Outcome::UpToDate: ++result_->up_to_date; break;
        case Outcome::Group: break;
        case Outcome::Failed:
            ++result_->failed;
            result_->failures.Push(MakeText(graph_.Node(node).description));
            if (options_.keep_going != 0 && result_->failed >= options_.keep_going)
            {
                stopping_ = true;
            }
            break;
        case Outcome::Skipped: ++result_->skipped; break;
        case Outcome::Interrupted:
            ++result_->skipped;
            result_->interrupted = true;
            break;
        }
        finished_.FetchAdd(1);
        ended_ns_[node] = vse::os::MonotonicTimeNanos();
        const bool good = outcome == Outcome::Ran || outcome == Outcome::UpToDate || outcome == Outcome::Group;
        // Release the dependents; a node that did not succeed blocks them, and a blocked node is skipped once
        // everything it waits for has ended (so the counts stay whole).
        List<usize> skipped;
        Release(node, !good, &skipped);
        for (usize k = 0; k < skipped.Size(); ++k)
        {
            ++result_->skipped;
            finished_.FetchAdd(1);
            Release(skipped[k], true, &skipped);
        }
        SpawnTokensLocked();
    }

    void Release(usize node, bool block, List<usize>* skipped)
    {
        for (const usize d : graph_.Dependents(node))
        {
            if (block)
            {
                blocked_[d] = 1;
            }
            if (--waiting_[d] == 0)
            {
                if (blocked_[d] != 0)
                {
                    skipped->Push(d);
                }
                else
                {
                    Push(d);
                }
            }
        }
    }

    void Print(StringView text)
    {
        if (text.Length() == 0)
        {
            return;
        }
        if (options_.print != nullptr)
        {
            options_.print(options_.print_user, text);
            return;
        }
        const Text copy = MakeText(text);
        vse::out::PrintText(copy.CStr());
    }

    // Everything one node prints, as one piece; on a terminal the progress line is cleared first.
    void PrintWhole(StringView text)
    {
        vse::LockGuard<vse::Mutex> lock(print_mutex_);
        if (options_.progress && progress_shown_)
        {
            Print("\r\x1b[K");
            progress_shown_ = false;
        }
        Print(text);
    }

    void ShowStart(usize node)
    {
        const BuildNode& n = graph_.Node(node);
        vse::LockGuard<vse::Mutex> lock(print_mutex_);
        if (options_.verbose)
        {
            Text line = MakeText("");
            AppendCommandLine(n.command, &line);
            line.Append('\n');
            if (progress_shown_)
            {
                Print("\r\x1b[K");
                progress_shown_ = false;
            }
            Print(line);
        }
        else if (options_.progress)
        {
            vse::StringBuilder<vse::HeapAllocator> b(vse::HeapAllocator::Default());
            b.Append("\r[").AppendUInt(finished_.Load()).Append('/').AppendUInt(graph_.Size()).Append("] ");
            b.Append(n.description).Append("\x1b[K");
            Print(b.View());
            progress_shown_ = true;
        }
    }

    enum class RunState : vse::u8
    {
        Ended,    // the command ran to its end (`exit` says how)
        Failed,   // it could not start, or waiting for it failed (`why` says which)
        Stopped,  // a stop request killed it
    };

    // Runs one command with its output in `output_file`, polling so a stop request is seen while it runs (the Process
    // is used by this thread only).
    RunState RunCommand(const List<Text>& command, const Text& output_file, vse::os::ProcessExit* exit, Text* why)
    {
        if (command.Size() == 3 && command[0].View() == StringView(kCopyCommand))
        {
            // The executor's own copy (no program runs): the file as it is, under the new name.
            Text bytes = MakeText("");
            if (!ReadWholeFile(command[1], &bytes) || !WriteFileReplacing(command[2], bytes.View()))
            {
                *why = Concat({"cannot copy ", command[1].View(), " to ", command[2].View()});
                return RunState::Failed;
            }
            WriteFileReplacing(output_file, "");
            *exit = vse::os::ProcessExit{};
            return RunState::Ended;
        }
        List<StringView> arguments;
        for (usize i = 1; i < command.Size(); ++i)
        {
            arguments.Push(command[i]);
        }
        vse::os::ProcessOptions po;
        po.program = command[0];
        po.search_path = command[0].View().IndexOf('/') == command[0].Length() &&
                         command[0].View().IndexOf('\\') == command[0].Length();
        po.arguments = vse::Span<const StringView>(arguments.Data(), arguments.Size());
        po.stdout_to = vse::os::ProcessOutput::File;
        po.stdout_file = output_file;
        po.stderr_to = vse::os::ProcessOutput::Stdout;
        vse::os::Process process;
        const vse::os::SpawnError spawn = vse::os::Process::Spawn(po, &process);
        if (spawn != vse::os::SpawnError::None)
        {
            *why = MakeText("cannot start ");
            why->Append(command[0]);
            why->Append(": ");
            why->Append(vse::os::SpawnErrorName(spawn));
            return RunState::Failed;
        }
        bool ended = false;
        vse::u64 nap_us = 100;
        for (;;)
        {
            if (!process.TryWait(&ended, exit))
            {
                process.Kill();
                process.Wait(exit);
                RemoveFile(output_file);
                *why = MakeText("lost track of the command (waiting for it failed)");
                return RunState::Failed;
            }
            if (ended)
            {
                return RunState::Ended;
            }
            if (StopRequested())
            {
                process.Kill();
                process.Wait(exit);
                RemoveFile(output_file);
                return RunState::Stopped;
            }
            vse::ThisThread::SleepForMicroseconds(nap_us);
            nap_us = nap_us < 8000 ? nap_us * 2 : nap_us;
        }
    }

    bool UpToDate(usize node, vse::u64 low, vse::u64 high)
    {
        const BuildNode& n = graph_.Node(node);
        const NodeRecord* r = state.Find(n.outputs[0]);
        if (r == nullptr || r->hash_low != low || r->hash_high != high)
        {
            return false;
        }
        for (const Text& out : n.outputs)
        {
            if (!PathExists(out))
            {
                return false;
            }
        }
        for (const StampedFile& f : r->files)
        {
            if (!StampStillMatches(f))
            {
                return false;
            }
        }
        return true;
    }

    // A file no command of this build writes (a source, a system header) is asked of the file system once per build,
    // not once by every command that lists it: a command lists about 380 headers, most of them the SDK's. The answer
    // holds for the whole build, so a source edited while the build runs is seen by the next build, not by commands
    // checked later in this one (the same as a command that read it before the edit). A file a command writes is asked
    // each time, whatever way its path is spelled (a compiler reports `src/../gen/x.h`).
    bool StampStillMatches(const StampedFile& f)
    {
        {
            vse::LockGuard<vse::Mutex> lock(stat_mutex_);
            const SeenFile* found = seen_.Find(f.path);  // only files nothing of this build writes are ever kept
            if (found != nullptr)
            {
                return Matches(*found, f);
            }
        }
        if (ProducerOf(f.path) != BuildGraph::kNoNode)
        {
            return StampUnchanged(f);
        }
        SeenFile now;
        now.present = StatFile(f.path, &now.size, &now.modified_ns);
        {
            vse::LockGuard<vse::Mutex> lock(stat_mutex_);
            const SeenFile* found = seen_.Find(f.path);  // another thread may have answered first: one answer per file
            if (found != nullptr)
            {
                now = *found;
            }
            else
            {
                seen_.Insert(MakeText(f.path), now);
            }
        }
        return Matches(now, f);
    }

    // The node that writes the file, however its path is spelled (`a/b/../c` is `a/c`), or `kNoNode`.
    usize ProducerOf(StringView path) const
    {
        const usize producer = graph_.Producer(path);
        if (producer != BuildGraph::kNoNode || !(path.Contains("/./") || path.Contains("/../")))
        {
            return producer;
        }
        return graph_.Producer(CollapseDots(path).View());
    }

    // True when a command of this build wrote the file and had ended before `moment` (monotonic ns): the file was
    // whole when the command that reads it started, however recent its time is, so the margin above does not apply.
    bool WrittenBefore(StringView path, vse::u64 moment)
    {
        const usize producer = ProducerOf(path);
        if (producer == BuildGraph::kNoNode)
        {
            return false;
        }
        vse::LockGuard<vse::Mutex> lock(mutex_);
        return ended_ns_[producer] != 0 && ended_ns_[producer] <= moment;
    }

    bool IsGroupOutput(StringView path) const
    {
        const usize producer = graph_.Producer(path);
        return producer != BuildGraph::kNoNode && graph_.IsGroup(producer);
    }

    void RemoveOutputs(const BuildNode& n)
    {
        for (const Text& out : n.outputs)
        {
            RemoveFile(out);
        }
        for (usize i = 0; i + 1 < n.renames.Size(); i += 2)
        {
            RemoveFile(n.renames[i]);
        }
    }

    Outcome Fail(usize node, StringView why, StringView output)
    {
        const BuildNode& n = graph_.Node(node);
        RemoveOutputs(n);
        Text text = MakeText("FAILED: ");
        text.Append(n.description);
        text.Append('\n');
        if (n.command.Size() > 0)
        {
            AppendCommandLine(n.command, &text);
            text.Append('\n');
        }
        text.Append(output);
        if (output.Length() > 0 && !output.EndsWith("\n"))
        {
            text.Append('\n');
        }
        if (why.Length() > 0)
        {
            text.Append(why);
            text.Append('\n');
        }
        PrintWhole(text);
        return Outcome::Failed;
    }

    Outcome Execute(usize node)
    {
        const BuildNode& n = graph_.Node(node);
        if (graph_.IsGroup(node))
        {
            return Outcome::Group;
        }
        // Every input must be there by now (built, or a source); a group's outputs are names.
        for (const List<Text>* files : {&n.inputs, &n.order_only})
        {
            for (const Text& in : *files)
            {
                if (!IsGroupOutput(in) && !PathExists(in))
                {
                    Text why = MakeText("missing input ");
                    why.Append(in);
                    why.Append(graph_.Producer(in) == BuildGraph::kNoNode ? " (and no command makes it)" : "");
                    return Fail(node, why, "");
                }
            }
        }
        vse::u64 low = 0;
        vse::u64 high = 0;
        HashNode(n, options_.tool_version, &low, &high);
        if (UpToDate(node, low, high))
        {
            return Outcome::UpToDate;
        }

        // The inputs as they are now: a change while the command runs reruns it next time.
        NodeRecord record;
        record.key = MakeText(n.outputs[0]);
        record.hash_low = low;
        record.hash_high = high;
        for (const Text& in : n.inputs)
        {
            if (!IsGroupOutput(in))
            {
                StampedFile f;
                Stamp(in, false, &f);
                record.files.Push(vse::Move(f));
            }
        }
        for (const Text& out : n.outputs)
        {
            MakeParentDirectories(out);
        }
        for (const Text& r : n.renames)
        {
            MakeParentDirectories(r);
        }
        if (n.deps == DepsKind::Depfile)
        {
            MakeParentDirectories(n.depfile);
            RemoveFile(n.depfile);  // never read a stale one
        }
        for (usize i = 0; i + 1 < n.renames.Size(); i += 2)
        {
            RemoveFile(n.renames[i]);  // an archiver appends to what a killed run left
        }

        ShowStart(node);
        vse::StringBuilder<vse::HeapAllocator> out_name(vse::HeapAllocator::Default());
        out_name.Append(options_.state_dir).Append("/out/").AppendUInt(node).Append(".txt");
        const Text output_file = MakeText(out_name.View());
        MakeParentDirectories(output_file);

        const vse::u64 started = vse::os::MonotonicTimeNanos();
        // A header the command reports is stamped after it ends; one changed after this moment may have been read
        // before the change (the margin covers file systems whose times lag the clock by a tick).
        const vse::u64 wall_ms = vse::os::WallClockUnixMillis();
        const vse::i64 changed_since_ns = static_cast<vse::i64>(wall_ms > kHeaderMarginMs ? wall_ms - kHeaderMarginMs
                                                                                          : 0) *
                                          1000000;
        vse::os::ProcessExit exit;
        Text why = MakeText("");
        const RunState ran = RunCommand(n.command, output_file, &exit, &why);
        if (ran == RunState::Stopped)
        {
            RemoveOutputs(n);
            return Outcome::Interrupted;
        }
        if (ran == RunState::Failed)
        {
            return Fail(node, why, "");
        }
        record.duration_ms = (vse::os::MonotonicTimeNanos() - started) / 1000000;
        Text output = MakeText("");
        ReadWholeFile(output_file, &output);
        RemoveFile(output_file);

        List<Text> headers;
        if (n.deps == DepsKind::ShowIncludes)
        {
            Text rest = MakeText("");
            ParseShowIncludes(output, n.show_includes_prefix, &headers, &rest);
            for (Text& h : headers)
            {
                h = ForwardSlashes(h.View());
            }
            output = vse::Move(rest);
        }
        if (!exit.Succeeded() && StopRequested())
        {
            // Stopped by the same Ctrl-C (on Windows the console sends it to the children too): not a failure.
            RemoveOutputs(n);
            return Outcome::Interrupted;
        }
        if (!exit.Succeeded())
        {
            Text exit_why = MakeText("");
            AppendExit(exit, &exit_why);
            return Fail(node, exit_why, output);
        }
        for (usize i = 0; i + 1 < n.renames.Size(); i += 2)
        {
            if (!RenameFile(n.renames[i], n.renames[i + 1]))
            {
                Text rename_why = MakeText("cannot rename ");
                rename_why.Append(n.renames[i]);
                rename_why.Append(" to ");
                rename_why.Append(n.renames[i + 1]);
                return Fail(node, rename_why, output);
            }
        }
        for (const List<Text>& post : n.post_commands)
        {
            vse::os::ProcessExit post_exit;
            Text post_why = MakeText("");
            const RunState post_ran = RunCommand(post, output_file, &post_exit, &post_why);
            Text post_output = MakeText("");
            ReadWholeFile(output_file, &post_output);
            RemoveFile(output_file);
            output.Append(post_output);
            if (post_ran == RunState::Stopped ||
                (post_ran == RunState::Ended && !post_exit.Succeeded() && StopRequested()))
            {
                // Stopped, or ended by the same Ctrl-C before the wait noticed the stop: not a failure.
                RemoveOutputs(n);
                return Outcome::Interrupted;
            }
            if (post_ran == RunState::Failed || !post_exit.Succeeded())
            {
                if (post_ran == RunState::Ended)
                {
                    post_why = MakeText("");
                    AppendCommandLine(post, &post_why);
                    post_why.Append(": ");
                    AppendExit(post_exit, &post_why);
                }
                return Fail(node, post_why, output);
            }
        }
        for (const Text& o : n.outputs)
        {
            if (!PathExists(o))
            {
                Text missing_why = MakeText("the command did not write ");
                missing_why.Append(o);
                return Fail(node, missing_why, output);
            }
        }
        if (n.deps == DepsKind::Depfile)
        {
            Text text = MakeText("");
            List<Text> targets;
            Text depfile_why = MakeText("");
            if (!ReadWholeFile(n.depfile, &text) || !ParseDepfile(text, &targets, &headers, &depfile_why))
            {
                Text message = MakeText("cannot read the depfile ");
                message.Append(n.depfile);
                if (depfile_why.Length() > 0)
                {
                    message.Append(": ");
                    message.Append(depfile_why);
                }
                return Fail(node, message, output);
            }
            RemoveFile(n.depfile);
        }
        for (const Text& h : headers)
        {
            bool listed = false;
            for (const StampedFile& f : record.files)
            {
                listed = listed || f.path == h.View();
            }
            if (!listed)
            {
                StampedFile f;
                Stamp(h, true, &f);
                if (f.modified_ns >= changed_since_ns && !WrittenBefore(h, started))
                {
                    f.modified_ns = kAbsent;  // never matches a file that is there: the next build runs it again
                }
                record.files.Push(vse::Move(f));
            }
        }
        if (!state.Append(vse::Move(record)))
        {
            PrintWhole("warning: the build state's journal could not be written; this command runs again next time\n");
        }
        if (output.Length() > 0)
        {
            Text text = MakeText(n.description);
            text.Append('\n');
            text.Append(output);
            if (!output.View().EndsWith("\n"))
            {
                text.Append('\n');
            }
            PrintWhole(text);
        }
        return Outcome::Ran;
    }

    const BuildGraph& graph_;
    const ExecOptions& options_;
    BuildResult* result_;
    vse::jobs::Counter* counter_ = nullptr;
    vse::Mutex mutex_;  // guards everything below but the printing
    List<usize> heap_;
    List<usize> waiting_;
    List<vse::u8> blocked_;
    List<vse::u64> weight_;
    List<vse::u64> ended_ns_;  // when each node ended (monotonic ns, 0 while it has not)
    usize tokens_ = 0;
    vse::Atomic<usize> finished_{0};  // nodes ended, of any outcome (the progress counter reads it)
    bool stopping_ = false;
    vse::Mutex print_mutex_;
    bool progress_shown_ = false;

    struct SeenFile
    {
        bool present = false;
        vse::u64 size = 0;
        vse::i64 modified_ns = 0;
    };

    static bool Matches(const SeenFile& seen, const StampedFile& f)
    {
        return seen.present ? (seen.size == f.size && seen.modified_ns == f.modified_ns) : f.modified_ns == kAbsent;
    }

    vse::Mutex stat_mutex_;  // guards seen_
    vse::HashMap<Text, SeenFile, vse::HeapAllocator> seen_{vse::HeapAllocator::Default()};
};

vse::Atomic<int> g_interrupts{0};

// SIGNAL-SAFE-BEGIN
void OnInterrupt(int signal)
{
    // Again, for the C runtimes that reset a handler to the default before calling it (Windows).
    vse::os::SetSignalHandler(signal, &OnInterrupt);
    if (g_interrupts.FetchAdd(1) > 0)
    {
        vse::os::ExitNow(130);
    }
}
// SIGNAL-SAFE-END

}  // namespace

void HashNode(const BuildNode& node, StringView tool_version, vse::u64* low, vse::u64* high)
{
    vse::Fnv1a64Builder a;
    vse::Fnv1a64Builder b(kSecondSeed);
    AddHashed(&a, &b, tool_version);
    AddHashedList(&a, &b, node.command);
    AddHashedList(&a, &b, node.inputs);
    AddHashedList(&a, &b, node.outputs);
    AddHashedList(&a, &b, node.renames);
    for (const List<Text>& post : node.post_commands)
    {
        AddHashedList(&a, &b, post);
    }
    a.AddByte(2);
    b.AddByte(2);
    a.AddByte(static_cast<vse::u8>(node.deps));
    b.AddByte(static_cast<vse::u8>(node.deps));
    AddHashed(&a, &b, node.depfile);
    AddHashed(&a, &b, node.show_includes_prefix);
    AddHashed(&a, &b, node.hash_extra);
    *low = a.Value();
    *high = b.Value();
}

void AppendCommandLine(const List<Text>& command, Text* out)
{
    for (usize i = 0; i < command.Size(); ++i)
    {
        if (i > 0)
        {
            out->Append(' ');
        }
        const StringView arg = command[i];
        if (!NeedsQuotes(arg))
        {
            out->Append(arg);
            continue;
        }
        out->Append('\'');
        for (usize k = 0; k < arg.Length(); ++k)
        {
            if (arg[k] == '\'')
            {
                out->Append("'\\''");
            }
            else
            {
                out->Append(arg[k]);
            }
        }
        out->Append('\'');
    }
}

const vse::Atomic<int>* InstallInterruptHandlers()
{
    vse::os::SetSignalHandler(SIGINT, &OnInterrupt);
    vse::os::SetSignalHandler(SIGTERM, &OnInterrupt);
    return &g_interrupts;
}

bool RunBuild(const BuildGraph& graph, const ExecOptions& options, BuildResult* result, Text* error)
{
    *result = BuildResult();
    if (!graph.Finalized())
    {
        *error = MakeText("the build graph was not finalized");
        return false;
    }
    for (usize i = 0; i < graph.Size(); ++i)
    {
        if (!graph.IsGroup(i) && graph.Node(i).outputs.Size() == 0)
        {
            *error = MakeText("a command without an output: ");
            error->Append(graph.Node(i).description);
            return false;
        }
        if (graph.Node(i).renames.Size() % 2 != 0)
        {
            *error = MakeText("an odd list of renames: ");
            error->Append(graph.Node(i).description);
            return false;
        }
    }
    Run run(graph, options, result);
    vse::u64 mark = vse::os::MonotonicTimeNanos();
    const bool opened = run.state.Open(options.state_dir, options.tool_version, &result->state_note, error);
    result->state_load_ms = (vse::os::MonotonicTimeNanos() - mark) / 1000000;
    if (!opened)
    {
        return false;
    }
    mark = vse::os::MonotonicTimeNanos();
    if (result->state_note.Length() > 0)
    {
        Text line = MakeText("warning: ");
        line.Append(result->state_note);
        line.Append('\n');
        if (options.print != nullptr)
        {
            options.print(options.print_user, line);
        }
        else
        {
            vse::out::PrintText(line.CStr());
        }
    }
    if (graph.Size() > 0)
    {
        usize jobs = options.jobs != 0 ? options.jobs : vse::jobs::DefaultParticipantCount();
        jobs = jobs < vse::jobs::kMaxParticipants ? jobs : vse::jobs::kMaxParticipants;
        jobs = jobs == 0 ? 1 : jobs;
        run.token_limit = jobs;
        run.Prepare();
        // The main thread is one of the `jobs` participants: it runs commands too while it waits.
        vse::jobs::Scheduler::Config config;
        config.participants = jobs;
        config.pin = false;
        vse::jobs::Scheduler scheduler(config);
        vse::jobs::Counter counter(scheduler);
        run.StartTokens(counter);
        scheduler.HelpUntil(counter);
    }
    if (options.progress)
    {
        if (options.print != nullptr)
        {
            options.print(options.print_user, "\r\x1b[K");
        }
        else
        {
            vse::out::PrintText("\r\x1b[K");
        }
    }
    result->commands_ms = (vse::os::MonotonicTimeNanos() - mark) / 1000000;
    mark = vse::os::MonotonicTimeNanos();
    Text compact_error = MakeText("");
    if (options.known_outputs != nullptr)
    {
        vse::HashMap<Text, bool, vse::HeapAllocator> keep(vse::HeapAllocator::Default());
        for (const Text& o : *options.known_outputs)
        {
            keep.Insert(MakeText(o), true);
        }
        run.state.Retain(keep);
    }
    const bool compacted = run.state.Compact(&compact_error);
    result->state_write_ms = (vse::os::MonotonicTimeNanos() - mark) / 1000000;
    if (!compacted)
    {
        *error = vse::Move(compact_error);
        return false;
    }
    return true;
}

}  // namespace vsebuild
