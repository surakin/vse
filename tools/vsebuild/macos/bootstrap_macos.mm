// The macOS engine sources the bootstrapped vsebuild needs, compiled by bootstrap.sh as a second input beside
// ../bootstrap.cpp: an Objective-C++ file, because some of them are (io/macos/special_folders.mm). Written on Linux by
// analogy with linux/bootstrap_linux.cpp; tests/vsebuild/bootstrap_sources.sh --check on the Mac confirms the list.
#include "build_defs.h"

#include "../../../engine/foundation/io/macos/posix_hooks.cpp"
#include "../../../engine/foundation/io/macos/special_folders.mm"
#include "../../../engine/foundation/io/posix/file_system.cpp"
#include "../../../engine/foundation/io/posix/local_file.cpp"
#include "../../../engine/foundation/io/posix/posix_directory.cpp"
#include "../../../engine/foundation/io/posix/posix_error.cpp"
#include "../../../engine/foundation/os/macos/os.cpp"
#include "../../../engine/foundation/os/posix/os_posix.cpp"
#include "../../../engine/foundation/os/posix/posix_process.cpp"
#include "../../../engine/jobs/macos/thread_platform.cpp"
