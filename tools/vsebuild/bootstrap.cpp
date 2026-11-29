// The whole of vsebuild in one translation unit, for bootstrap.sh and bootstrap.ps1: one compiler command builds the
// tool with no other build tool. It names the tool's sources and exactly the engine sources the tool needs, file by
// file; tests/vsebuild/bootstrap_sources.sh computes that list (as a static linker would pull objects from the engine's
// libraries) and the ctest bootstrap_sources_check fails when this file and the list differ. Platform-only sources are
// in <platform>/bootstrap_<platform>.cpp.
#include "build_defs.h"

// The tool.
#include "cli.cpp"
#include "main.cpp"

// The engine sources the tool needs.
#include "../../engine/foundation/log/log.cpp"
#include "../../engine/foundation/log/output.cpp"
#include "../../engine/foundation/log/tty_log_device.cpp"
#include "../../engine/foundation/os/terminal.cpp"

// The engine's per-platform sources the tool needs, in the tool's own platform directories (the dependency gate lets
// only an owner directory include a platform directory's files).
#if ENGINE_PLATFORM_LINUX
#include "linux/bootstrap_linux.cpp"
#elif ENGINE_PLATFORM_MACOS
#include "macos/bootstrap_macos.cpp"
#elif ENGINE_PLATFORM_WINDOWS
#include "windows/bootstrap_windows.cpp"
#endif
