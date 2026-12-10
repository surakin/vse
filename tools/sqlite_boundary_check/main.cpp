// sqlite_boundary_check: the SQLite boundary gate (Phase 19 Day 251). A C++ program since Phase 29 Day 528 (it was
// check.cmake, run with cmake -P; the two gave the same report on the tree and on every fixture before the script was
// deleted).
//
//   sqlite_boundary_check --root <tree> [--allowlist <file>]
//
// Only the files under engine/database/sqlite/ may include sqlite3.h or name SQLite: an `sqlite3_` function, an
// `sqlite3` type, a `SQLITE_` macro. Everything else reaches SQLite through the database interface. A build file
// outside engine/database/ and third_party/ may not link the `sqlite3` target either. Exempt: comments, string
// literals and the files in the allow list (`path|reason`). A stale allow-list entry fails the gate, so the list only
// shrinks.
//
// Exit status: 0 clean; 1 problems; 2 a file or directory could not be read; 64 wrong arguments.
#include "name_boundary.h"

namespace
{

using gates::StringView;

bool IsHome(StringView file)
{
    return file.StartsWith("engine/database/sqlite/");
}

bool IsBuildHome(StringView file)
{
    return file.StartsWith("engine/database/");
}

// `sqlite3[A-Za-z0-9_]*` or `SQLITE_[A-Z0-9_]+`, as a whole identifier.
bool IsName(StringView token)
{
    if (token.StartsWith("sqlite3"))
    {
        return true;
    }
    if (!token.StartsWith("SQLITE_") || token.Length() == 7)
    {
        return false;
    }
    for (vse::usize i = 7; i < token.Length(); ++i)
    {
        const char c = token[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'))
        {
            return false;
        }
    }
    return true;
}

// `sqlite3[A-Za-z0-9_]*\.h`
bool IsHeader(StringView name)
{
    if (!name.StartsWith("sqlite3") || !name.EndsWith(".h"))
    {
        return false;
    }
    for (vse::usize i = 7; i + 2 < name.Length(); ++i)
    {
        if (!gates::IsIdentifierChar(name[i]))
        {
            return false;
        }
    }
    return name.Length() >= 9;
}

bool IsTarget(StringView token)
{
    return token == "sqlite3";
}

}  // namespace

int main(int argc, char** argv)
{
    static const gates::NameBoundary gate = {
        "sqlite_boundary_check",
        &IsHome,
        &IsBuildHome,
        &IsName,
        &IsHeader,
        &IsTarget,
        "SQLite named outside engine/database/sqlite/; use the database interface (or add the file to "
        "tools/sqlite_boundary_check/allowlist.txt with a reason): ",
        "nothing in it names SQLite any more; remove it"};
    return gates::RunNameBoundary(gate, argc, argv);
}
