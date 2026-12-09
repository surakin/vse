// The whole of vsebuild in one translation unit, for bootstrap.sh and bootstrap.ps1: one compiler command builds the
// tool with no other build tool. It names the tool's sources and exactly the engine sources the tool needs, file by
// file; tests/vsebuild/bootstrap_sources.sh computes that list (as a static linker would pull objects from the engine's
// libraries) and the ctest bootstrap_sources_check fails when this file and the list differ. Platform-only sources are
// in <platform>/bootstrap_<platform>.cpp.
#include "build_defs.h"

// The tool: every source under tools/vsebuild except the bootstrap files.
#include "buildfile/build_file.cpp"
#include "cli.cpp"
#include "text_fields.cpp"
#include "configurations.cpp"
#include "deps/depfile.cpp"
#include "graph/deps_check.cpp"
#include "graph/include_scan.cpp"
#include "graph/module_map.cpp"
#include "main.cpp"
#include "scan/scan.cpp"
#include "toolchain/host.cpp"
#include "toolchain/toolchain.cpp"
#include "probe/pc_file.cpp"
#include "probe/probes.cpp"
#include "probe/cache.cpp"
#include "probe/syslib_names.cpp"
#include "exec/build_graph.cpp"
#include "exec/build_state.cpp"
#include "exec/clean.cpp"
#include "exec/executor.cpp"
#include "exec/files.cpp"
#include "editor/vscode.cpp"
#include "install/install.cpp"
#include "rules/build_paths.cpp"
#include "rules/commands.cpp"
#include "rules/plan.cpp"
#include "compare/compare.cpp"
#include "test/catalog.cpp"
#include "test/git_state.cpp"
#include "test/phase_map.cpp"
#include "test/process_run.cpp"
#include "test/regex.cpp"
#include "test/runner.cpp"
#include "test/selection.cpp"

// The vendored regular expression (the one ctest uses).
#include "../../third_party/kwsys_regex/RegularExpression.cpp"

// The engine sources the tool needs.
#include "../../engine/foundation/io/directory.cpp"
#include "../../engine/foundation/io/error.cpp"
#include "../../engine/foundation/io/file.cpp"
#include "../../engine/foundation/io/path.cpp"
#include "../../engine/foundation/log/log.cpp"
#include "../../engine/foundation/log/output.cpp"
#include "../../engine/foundation/log/tty_log_device.cpp"
#include "../../engine/foundation/mem/arena_allocator.cpp"
#include "../../engine/foundation/os/process.cpp"
#include "../../engine/foundation/os/terminal.cpp"
#include "../../engine/foundation/settings/config_text.cpp"
#include "../../engine/foundation/settings/key.cpp"
#include "../../engine/foundation/string/utf8_codec.cpp"
#include "../../engine/jobs/async_io.cpp"
#include "../../engine/jobs/frame_pool.cpp"
#include "../../engine/jobs/scheduler.cpp"
#include "../../engine/jobs/topology.cpp"
#include "../../engine/jobs/worker_pool.cpp"

// The engine's per-platform sources the tool needs, in the tool's own platform directories (the dependency gate lets
// only an owner directory include a platform directory's files). On macOS they are in macos/bootstrap_macos.mm, which
// bootstrap.sh compiles as a second input of the same command (some of them are Objective-C++).
#if ENGINE_PLATFORM_LINUX
#include "linux/bootstrap_linux.cpp"
#elif ENGINE_PLATFORM_WINDOWS
#include "windows/bootstrap_windows.cpp"
#endif
