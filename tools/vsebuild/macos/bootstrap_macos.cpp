// The macOS engine sources the bootstrapped vsebuild needs (included by ../bootstrap.cpp). Written on Linux by analogy
// with linux/bootstrap_linux.cpp; tests/vsebuild/bootstrap_sources.sh --check on the Mac confirms the list.
#include "../../../engine/foundation/os/macos/os.cpp"
#include "../../../engine/foundation/os/posix/os_posix.cpp"
