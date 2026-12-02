#include "test/runner.h"
#include "algorithm.h"
#include "exec/files.h"
#include "build_defs.h"
#include "test/process_run.h"
#include "test/regex.h"
#include "toolchain/host.h"
#include "os/os.h"
#include "sync/mutex.h"
#include "sync/thread.h"

namespace vsebuild
{

const char* TestOutcomeName(TestOutcome outcome)
{
    switch (outcome)
    {
    case TestOutcome::Passed: return "Passed";
    case TestOutcome::Failed: return "Failed";
    case TestOutcome::Skipped: return "Skipped";
    case TestOutcome::TimedOut: return "Timeout";
    case TestOutcome::NotRun: return "Not Run";
    }
    return "?";
}

#if !ENGINE_PLATFORM_WINDOWS
void PrepareTestChildren() {}
#endif

bool LabelsSelected(const List<Text>& labels, const Regex* include, const Regex* exclude)
{
    bool included = include == nullptr;
    for (const Text& l : labels)
    {
        included = included || include->Search(l.View());
        if (exclude != nullptr && exclude->Search(l.View()))
        {
            return false;
        }
    }
    return included;
}

namespace
{

// What the test's exit says, with ctest's rules: the skip code is a skip, 0 a pass, anything else (a signal, a timeout)
// a failure; `will_fail` turns a pass into a failure and a failure into a pass.
void Judge(const TestItem& test, const ProgramResult& run, TestResult* result)
{
    const vse::StringView output = result->output.View();
    if (!run.started)
    {
        result->outcome = TestOutcome::Failed;
        result->detail = MakeText(run.why.View());
        return;
    }
    if (run.failed)
    {
        result->outcome = TestOutcome::Failed;
        result->detail = MakeText(run.why.View());
        return;
    }
    if (run.stopped)
    {
        result->outcome = TestOutcome::NotRun;
        return;
    }
    if (run.timed_out)
    {
        result->outcome = TestOutcome::TimedOut;
        result->detail = Concat({"timed out after ", DecimalText(test.timeout_seconds).View(), " s"});
        return;
    }
    if (run.exit.signaled)
    {
        result->outcome = TestOutcome::Failed;
        result->detail = Concat({"signal ", DecimalText(static_cast<vse::u64>(run.exit.signal)).View()});
        if (test.will_fail)
        {
            result->outcome = TestOutcome::Passed;
        }
        return;
    }
    // The output rules, in ctest's order: a skip pattern, then a fail pattern, then a pass pattern (which makes the
    // exit code irrelevant).
    if (test.skip_return_code >= 0 && run.exit.code == test.skip_return_code)
    {
        result->outcome = TestOutcome::Skipped;
        result->detail = Concat({"exit code ", DecimalText(static_cast<vse::u64>(run.exit.code)).View()});
        return;
    }
    Regex rule;
    Text why = MakeText("");
    if (test.skip_regex.Length() > 0 && rule.Compile(test.skip_regex.View(), &why) && rule.Search(output))
    {
        result->outcome = TestOutcome::Skipped;
        result->detail = MakeText("the output matches skip_regex");
        return;
    }
    if (test.fail_regex.Length() > 0 && rule.Compile(test.fail_regex.View(), &why) && rule.Search(output))
    {
        result->outcome = test.will_fail ? TestOutcome::Passed : TestOutcome::Failed;
        result->detail = MakeText(test.will_fail ? "the output matches fail_regex, as expected"
                                                 : "the output matches fail_regex");
        return;
    }
    if (test.pass_regex.Length() > 0 && rule.Compile(test.pass_regex.View(), &why))
    {
        const bool matched = rule.Search(output);
        result->outcome = matched != test.will_fail ? TestOutcome::Passed : TestOutcome::Failed;
        if (matched && test.will_fail)
        {
            result->detail = MakeText("the output matches pass_regex, and it was expected to fail");
        }
        else if (!matched && !test.will_fail)
        {
            result->detail = MakeText("the output does not match pass_regex");
        }
        return;
    }
    const bool passed = run.exit.code == 0;
    if (!passed)
    {
        result->detail = Concat(
            {"exit code ", DecimalText(static_cast<vse::u64>(static_cast<vse::u32>(run.exit.code))).View()});
    }
    result->outcome = passed != test.will_fail ? TestOutcome::Passed : TestOutcome::Failed;
    if (test.will_fail && passed)
    {
        result->detail = MakeText("passed, and it was expected to fail");
    }
}

/// Hands out the tests to the worker threads, keeping the locks and the serial tests.
class Schedule
{
public:
    Schedule(const List<TestItem>& tests, const List<vse::usize>& selected) : tests_(tests), selected_(selected)
    {
        started_.Resize(selected.Size());
    }

    // Takes the next test that may run now; false when none is left.
    bool Take(vse::usize* position)
    {
        vse::UniqueLock<vse::Mutex> guard(mutex_);
        for (;;)
        {
            bool left = false;
            for (vse::usize p = 0; p < selected_.Size(); ++p)
            {
                if (started_[p])
                {
                    continue;
                }
                left = true;
                const TestItem& t = tests_[selected_[p]];
                if (serial_running_ || (t.serial && running_ > 0) || (t.lock.Length() > 0 && Held(t.lock.View())))
                {
                    continue;
                }
                started_[p] = true;
                ++running_;
                serial_running_ = t.serial;
                if (t.lock.Length() > 0)
                {
                    held_.Push(MakeText(t.lock.View()));
                }
                *position = p;
                return true;
            }
            if (!left)
            {
                return false;
            }
            changed_.Wait(guard);
        }
    }

    void Release(vse::usize position)
    {
        vse::UniqueLock<vse::Mutex> guard(mutex_);
        const TestItem& t = tests_[selected_[position]];
        --running_;
        serial_running_ = false;
        if (t.lock.Length() > 0)
        {
            for (vse::usize i = 0; i < held_.Size(); ++i)
            {
                if (held_[i].View() == t.lock.View())
                {
                    held_.Remove(i);
                    break;
                }
            }
        }
        changed_.NotifyAll();
    }

private:
    bool Held(vse::StringView lock) const
    {
        for (const Text& h : held_)
        {
            if (h.View() == lock)
            {
                return true;
            }
        }
        return false;
    }

    const List<TestItem>& tests_;
    const List<vse::usize>& selected_;
    List<bool> started_;
    List<Text> held_;
    vse::usize running_ = 0;
    bool serial_running_ = false;
    vse::Mutex mutex_;
    vse::ConditionVariable changed_;
};

struct Shared
{
    const List<TestItem>* tests;
    const List<vse::usize>* selected;
    const RunOptions* options;
    List<TestResult>* results;
    Schedule* schedule;
    vse::Mutex progress_mutex;
    vse::usize done = 0;
    Text run_id = MakeText("");  // makes the output files of this run's tests its own (runs may overlap in one tree)
};

void Work(Shared* shared)
{
    vse::usize position = 0;
    while (shared->schedule->Take(&position))
    {
        const TestItem& test = (*shared->tests)[(*shared->selected)[position]];
        TestResult result;
        if (shared->options->stop != nullptr && shared->options->stop->Load() > 0)
        {
            result.outcome = TestOutcome::NotRun;
        }
        else if (test.stub.Length() > 0)
        {
            result.outcome = TestOutcome::Skipped;
            result.detail = MakeText(test.stub.View());
        }
        else
        {
            ProgramRun run;
            run.program = MakeText(test.program.View());
            for (const Text& a : test.arguments)
            {
                run.arguments.Push(MakeText(a.View()));
            }
            for (const Text& e : test.environment)
            {
                run.environment.Push(MakeText(e.View()));
            }
            run.working_directory = MakeText(test.working_directory.View());
            run.output_file = Concat({shared->options->build_dir.View(), "/Testing/Temporary/", shared->run_id.View(),
                                      "-", DecimalText(position).View(), ".out"});
            run.timeout_seconds = test.timeout_seconds;
            run.stop = shared->options->stop;
            const ProgramResult ran = RunProgram(run);
            ReadWholeFile(run.output_file.View(), &result.output);
            RemoveFile(run.output_file.View());
            result.nanoseconds = ran.nanoseconds;
            Judge(test, ran, &result);
        }
        (*shared->results)[position] = vse::Move(result);
        shared->schedule->Release(position);
        vse::LockGuard<vse::Mutex> guard(shared->progress_mutex);
        ++shared->done;
        if (shared->options->progress != nullptr)
        {
            shared->options->progress(shared->options->progress_user, (*shared->selected)[position],
                                      (*shared->results)[position], shared->done, shared->selected->Size());
        }
    }
}

}  // namespace

bool RunTests(const List<TestItem>& tests, const List<vse::usize>& selected, const RunOptions& options,
              List<TestResult>* results, Text* error)
{
    for (const char* dir : {"/Testing/Temporary", "/test-tmp/pipeline-cache", "/test-tmp/screenshots"})
    {
        if (!MakeDirectories(Concat({options.build_dir.View(), dir}).View()))
        {
            *error = Concat({"cannot make ", options.build_dir.View(), dir});
            return false;
        }
    }
    PrepareTestChildren();
    results->Clear();
    results->Resize(selected.Size());
    Schedule schedule(tests, selected);
    Shared shared;
    shared.tests = &tests;
    shared.selected = &selected;
    shared.options = &options;
    shared.results = results;
    shared.schedule = &schedule;
    shared.run_id = DecimalText(vse::os::MonotonicTimeNanos());
    shared.run_id.Append('-');
    shared.run_id.Append(DecimalText(reinterpret_cast<vse::usize>(&shared)).View());
    const vse::usize jobs = options.jobs == 0 ? 1 : (options.jobs < selected.Size() ? options.jobs : selected.Size());
    List<vse::Thread> threads;
    for (vse::usize i = 1; i < jobs; ++i)
    {
        threads.Push(vse::Thread([&shared]() { Work(&shared); }));
    }
    Work(&shared);
    for (vse::Thread& t : threads)
    {
        t.Join();
    }
    return true;
}

Summary Summarize(const List<TestResult>& results)
{
    Summary s;
    for (const TestResult& r : results)
    {
        switch (r.outcome)
        {
        case TestOutcome::Passed: ++s.passed; break;
        case TestOutcome::Failed: ++s.failed; break;
        case TestOutcome::Skipped: ++s.skipped; break;
        case TestOutcome::TimedOut: ++s.timed_out; break;
        case TestOutcome::NotRun: ++s.not_run; break;
        }
    }
    return s;
}

namespace
{

Text SecondsText(vse::u64 nanoseconds)
{
    const vse::u64 hundredths = (nanoseconds + 5000000ULL) / 10000000ULL;
    Text out = DecimalText(hundredths / 100);
    out.Append('.');
    if (hundredths % 100 < 10)
    {
        out.Append('0');
    }
    out.Append(DecimalText(hundredths % 100).View());
    return out;
}

}  // namespace

void AppendLogEntry(const TestItem& test, const TestResult& result, Text* out)
{
    out->Append(Concat({"==== ", test.name.View(), " [", test.target.View(), "]: ", TestOutcomeName(result.outcome),
                        " (", SecondsText(result.nanoseconds).View(), " s)"})
                    .View());
    if (result.detail.Length() > 0)
    {
        out->Append(Concat({", ", result.detail.View()}).View());
    }
    out->Append('\n');
    out->Append(result.output.View());
    if (result.output.Length() > 0 && result.output.View()[result.output.Length() - 1] != '\n')
    {
        out->Append('\n');
    }
}

void AppendReport(const List<TestItem>& tests, const List<vse::usize>& selected, const List<TestResult>& results,
                  Text* out)
{
    const Summary s = Summarize(results);
    // The failed tests, each with its whole output.
    for (vse::usize p = 0; p < results.Size(); ++p)
    {
        const TestOutcome o = results[p].outcome;
        if (o == TestOutcome::Failed || o == TestOutcome::TimedOut)
        {
            AppendLogEntry(tests[selected[p]], results[p], out);
        }
    }
    // The ten slowest.
    List<vse::usize> order;
    for (vse::usize p = 0; p < results.Size(); ++p)
    {
        order.Push(p);
    }
    vse::Sort(vse::Span<vse::usize>(order.Data(), order.Size()),
              [&results](vse::usize a, vse::usize b) { return results[a].nanoseconds > results[b].nanoseconds; });
    if (order.Size() > 0)
    {
        out->Append("slowest:\n");
        for (vse::usize i = 0; i < order.Size() && i < 10; ++i)
        {
            const vse::usize p = order[i];
            out->Append(
                Concat({"  ", SecondsText(results[p].nanoseconds).View(), " s  ", tests[selected[p]].name.View(), "\n"})
                    .View());
        }
    }
    if (s.failed + s.timed_out + s.not_run > 0)
    {
        out->Append("failed:\n");
        for (vse::usize p = 0; p < results.Size(); ++p)
        {
            const TestOutcome o = results[p].outcome;
            if (o == TestOutcome::Failed || o == TestOutcome::TimedOut || o == TestOutcome::NotRun)
            {
                out->Append(Concat({"  ", tests[selected[p]].name.View(), " [", tests[selected[p]].target.View(), "] (",
                                    TestOutcomeName(o), ")\n"})
                                .View());
            }
        }
    }
    out->Append(
        Concat({"vsebuild test: ", DecimalText(s.passed).View(), " passed, ", DecimalText(s.failed).View(), " failed, ",
                DecimalText(s.skipped).View(), " skipped, ", DecimalText(s.timed_out).View(), " timed out",
                s.not_run > 0 ? Concat({", ", DecimalText(s.not_run).View(), " not run"}).View() : "", " of ",
                DecimalText(results.Size()).View(), "\n"})
            .View());
}

}  // namespace vsebuild
