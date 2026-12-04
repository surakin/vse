#pragma once
// The gate of a third-party library's boundary (json_boundary_check, luajit_boundary_check, sqlite_boundary_check): the
// library's headers and names appear in one home only, and its CMake target is linked by one module only. The three
// were one CMake script with three sets of patterns; they are three programs over this one function.
#include "gate_support.h"

namespace gates
{

/// What one library's gate looks for and says.
struct NameBoundary
{
    const char* gate;                        ///< The program's name, as the messages and the usage name it.
    bool (*is_home)(StringView file);        ///< Files that may name the library (not scanned).
    bool (*is_cmake_home)(StringView file);  ///< CMake files that may link its target (not scanned).
    bool (*is_name)(StringView token);       ///< A whole identifier that is the library's own name.
    bool (*is_header)(StringView basename);  ///< The file name of one of the library's headers.
    bool (*is_target)(StringView token);     ///< A word that is the library's CMake target.
    const char* problem;                     ///< After `file:line: `, up to the line itself.
    const char* stale;                       ///< After `stale entry <path>: `.
};

/// What the command line of a boundary gate gave.
struct BoundaryArguments
{
    vse::io::Path root;
    Text root_text = vsebuild::MakeText("");
    Text allowlist = vsebuild::MakeText("");  ///< The given `--allowlist`, else `<root>/tools/<gate>/allowlist.txt`.
};

/// Reads `--root <tree> [--allowlist <file>]`; false, with the exit status 64 in `status` and the usage printed, when
/// they are wrong.
bool ParseBoundaryArguments(const char* gate, int argc, char** argv, BoundaryArguments* out, int* status);

/// The files the boundary gates read, in the order of `file(GLOB_RECURSE)` over `engine`, `game`, `tools` and `tests`:
/// `.h .hpp .cpp .cc .inl .mm .c` files and the files named `CMakeLists.txt`, not those under fixtures or generated
/// code. False when the tree cannot be read.
bool ListBoundaryFiles(const vse::io::Path& root, List<Text>* files);

/// Runs the gate over the tree on the command line (`--root <tree> [--allowlist <file>]`) and returns the exit status:
/// 0 clean, 1 problems, 2 a file could not be read, 64 wrong arguments. Reads `.h .hpp .cpp .cc .inl .mm .c` files and
/// `CMakeLists.txt` under engine, game, tools and tests, skipping fixtures and generated code.
int RunNameBoundary(const NameBoundary& gate, int argc, char** argv);

}  // namespace gates
