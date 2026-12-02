// The error mode the test runner's children start with on Windows (test/runner.h, `PrepareTestChildren`): no Windows
// Error Reporting dialog for a fault, no "insert a disk" or file-open error box. Children inherit it from the runner.
// Written on Linux; the PC proves it, and finds what else ctest does that a direct run does not (a Debug CRT assertion
// dialog).
#include "test/runner.h"

#include "os/windows/win32.h"

namespace vsebuild
{

void PrepareTestChildren()
{
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
}

}  // namespace vsebuild
