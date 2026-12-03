// The Linux engine sources the bootstrapped vsebuild needs (included by ../bootstrap.cpp; the list is checked by
// tests/vsebuild/bootstrap_sources.sh).
#include "../../../engine/foundation/io/linux/posix_hooks.cpp"
#include "../../../engine/foundation/io/linux/special_folders.cpp"
#include "../../../engine/foundation/io/posix/file_system.cpp"
#include "../../../engine/foundation/io/posix/local_file.cpp"
#include "../../../engine/foundation/io/posix/posix_directory.cpp"
#include "../../../engine/foundation/io/posix/posix_error.cpp"
#include "../../../engine/foundation/os/linux/os.cpp"
#include "../../../engine/foundation/os/posix/os_posix.cpp"
#include "../../../engine/foundation/os/posix/posix_process.cpp"
#include "../../../engine/jobs/linux/thread_platform.cpp"
