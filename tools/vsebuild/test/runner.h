#pragma once
// Running tests: each in its own process, in parallel, with the timeout, environment and lock of its markers, the way
// ctest runs them; and the report of how it went.
#include "test/catalog.h"

namespace vsebuild
{

/// How one test ended.
enum class TestOutcome : vse::u8
{
    Passed,
    Failed,
    Skipped,   ///< It exited with its skip code.
    TimedOut,  ///< Killed at its timeout.
    NotRun,    ///< A stop request came first.
};

/// What running one test gave.
struct TestResult
{
    TestOutcome outcome = TestOutcome::NotRun;
    vse::u64 nanoseconds = 0;
    Text output = MakeText("");  ///< Everything it wrote.
    Text detail = MakeText("");  ///< `exit code 1`, `signal 11`, `timed out after 60 s`, why it could not start.
};

/// How to run.
struct RunOptions
{
    vse::usize jobs = 1;
    Text build_dir = MakeText("");  ///< Where `Testing/` (the log and the output files) and `test-tmp/` are made.
    const vse::Atomic<int>* stop = nullptr;
    /// Called, from the thread that ran it, as each test ends (`done` of `total` have ended).
    void (*progress)(void* user, vse::usize index, const TestResult& result, vse::usize done,
                     vse::usize total) = nullptr;
    void* progress_user = nullptr;
};

/// Sets how the runner's children start, where the system has a say (Windows: no fault or error dialog); nothing
/// elsewhere. Called once before the first test starts.
void PrepareTestChildren();

/// Runs the tests at `selected` (indices into `tests`).
///
/// - Param results: receives one result per selected test, in the order of `selected`.
/// - Returns: false with `error` when the directories for the output cannot be made.
bool RunTests(const List<TestItem>& tests, const List<vse::usize>& selected, const RunOptions& options,
              List<TestResult>* results, Text* error);

/// The counts of a run.
struct Summary
{
    vse::usize passed = 0;
    vse::usize failed = 0;
    vse::usize skipped = 0;
    vse::usize timed_out = 0;
    vse::usize not_run = 0;

    /// Whether every selected test passed or was skipped.
    bool Succeeded() const { return failed == 0 && timed_out == 0 && not_run == 0; }
};

/// Counts the results.
Summary Summarize(const List<TestResult>& results);

/// Appends the report: the counts, the names of the failed tests, the ten slowest, and the output of each failed test.
void AppendReport(const List<TestItem>& tests, const List<vse::usize>& selected, const List<TestResult>& results,
                  Text* out);

/// Appends one test's entry of the log (`Testing/test-output.log`): name, outcome, time, output.
void AppendLogEntry(const TestItem& test, const TestResult& result, Text* out);

/// The word for an outcome (`Passed`, `Failed`, `Skipped`, `Timeout`, `Not Run`).
const char* TestOutcomeName(TestOutcome outcome);

/// Whether a label matches the regular expression filters of ctest's `-L` and `-LE` (a test is selected when
/// `include` is null or one of its labels matches it, and `exclude` is null or none does).
class Regex;
bool LabelsSelected(const List<Text>& labels, const Regex* include, const Regex* exclude);

}  // namespace vsebuild
