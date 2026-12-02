#pragma once
// Running one program to its end with its output in a file: what the runner does for a test and discovery does for a
// listing.
#include "common.h"
#include "os/process.h"
#include "sync/atomic.h"

namespace vsebuild
{

/// A program to run.
struct ProgramRun
{
    Text program = MakeText("");
    List<Text> arguments;
    List<Text> environment;  ///< `NAME=value`, added to the environment of this process.
    Text working_directory = MakeText("");
    Text output_file = MakeText("");         ///< Standard output and error go here.
    vse::u32 timeout_seconds = 0;            ///< Killed after this long; 0 never.
    const vse::Atomic<int>* stop = nullptr;  ///< A value above 0 kills the program.
    Text stderr_file = MakeText("");  ///< Not empty: standard error goes to this file instead of joining the output.
    bool search_path = false;         ///< A bare program name is looked up in `PATH`.
};

/// How the program ended.
struct ProgramResult
{
    bool started = false;  ///< False when it could not be started (`why` says why).
    Text why = MakeText("");
    bool failed = false;  ///< Waiting for it failed: how it ended is not known (`why` says so).
    bool timed_out = false;
    bool stopped = false;
    vse::os::ProcessExit exit;
    vse::u64 nanoseconds = 0;  ///< Time it ran.
};

/// Runs a program and waits for it, killing it (and what it started) at its timeout or on a stop request.
ProgramResult RunProgram(const ProgramRun& run);

}  // namespace vsebuild
