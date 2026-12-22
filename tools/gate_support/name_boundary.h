#pragma once
// The gate of a third-party library's boundary (json_boundary_check, luajit_boundary_check, sqlite_boundary_check): the
// library's headers and names appear in one home only, and its library is linked by one module only. Three programs
// over this one function.
#include "gate_support.h"

namespace gates
{

/// What one library's gate looks for and says.
struct NameBoundary
{
    const char* gate;                        ///< The program's name, as the messages and the usage name it.
    bool (*is_home)(StringView file);        ///< Files that may name the library (not scanned).
    bool (*is_build_home)(StringView file);  ///< Build files that may link it (not scanned).
    bool (*is_name)(StringView token);       ///< A whole identifier that is the library's own name.
    bool (*is_header)(StringView basename);  ///< The file name of one of the library's headers.
    bool (*is_target)(StringView token);     ///< A link item that is the library.
    const char* problem;                     ///< After `file:line: `, up to the line itself.
    const char* stale;                       ///< After `stale entry <path>: `.
};

/// The files the boundary gates read, in the order of `file(GLOB_RECURSE)` over `engine`, `game`, `tools` and `tests`:
/// `.h .hpp .cpp .cc .inl .mm .c` files and the files named `build.conf`, not those under fixtures or generated
/// code. False when the tree cannot be read.
bool ListBoundaryFiles(const vse::io::Path& root, List<Text>* files);

/// Runs the gate over the tree on the command line (`--root <tree> [--allowlist <file>]`) and returns the exit status:
/// 0 clean, 1 problems, 2 a file could not be read, 64 wrong arguments. Reads `.h .hpp .cpp .cc .inl .mm .c` files and
/// `build.conf` under engine, game, demos, benches, tools and tests, skipping fixtures and generated code.
int RunNameBoundary(const NameBoundary& gate, int argc, char** argv);

}  // namespace gates
