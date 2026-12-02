// The Windows engine sources the bootstrapped vsebuild needs (included by ../bootstrap.cpp). Written on Linux by
// analogy with linux/bootstrap_linux.cpp (the os and io backends); the PC confirms the list.
#include "../../../engine/foundation/os/windows/os.cpp"
#include "../../../engine/foundation/os/windows/process.cpp"
#include "../../../engine/foundation/os/windows/utf16.cpp"
#include "../../../engine/foundation/io/windows/directory.cpp"
#include "../../../engine/foundation/io/windows/error.cpp"
#include "../../../engine/foundation/io/windows/file_operations.cpp"
#include "../../../engine/foundation/io/windows/file_system.cpp"
#include "../../../engine/foundation/io/windows/local_file.cpp"
#include "../../../engine/foundation/io/windows/win_path.cpp"

// The tool's own Windows source (the registry reads of the compiler discovery).
#include "../../../engine/jobs/windows/thread_platform.cpp"
#include "registry_windows.cpp"
#include "test_mode_windows.cpp"
