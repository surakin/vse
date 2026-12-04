// json_boundary_check: the yyjson boundary gate (Phase 22 Day 335). A C++ program since Phase 29 Day 528 (it was
// check.cmake, run with cmake -P; the two gave the same report on the tree and on every fixture before the script was
// deleted).
//
//   json_boundary_check --root <tree> [--allowlist <file>]
//
// Only engine/asset_import/json_view.cpp may include yyjson.h or name yyjson: a `yyjson_` function, a `yyjson` type, a
// `YYJSON_` macro. Everything else reaches the JSON of a glTF through `asset::JsonValue`. A CMake file outside
// engine/asset_import/ and third_party/ may not link the `yyjson` target either. Exempt: comments, string literals and
// the files in the allow list (`path|reason`). A stale allow-list entry fails the gate, so the list only shrinks.
//
// Exit status: 0 clean; 1 problems; 2 a file or directory could not be read; 64 wrong arguments.
#include "name_boundary.h"

namespace
{

using gates::StringView;

bool IsHome(StringView file)
{
    return file == "engine/asset_import/json_view.cpp";
}

bool IsCMakeHome(StringView file)
{
    return file.StartsWith("engine/asset_import/");
}

// `yyjson[A-Za-z0-9_]*` or `YYJSON_[A-Z0-9_]+`, as a whole identifier.
bool IsName(StringView token)
{
    if (token.StartsWith("yyjson"))
    {
        return true;
    }
    if (!token.StartsWith("YYJSON_") || token.Length() == 7)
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

// `yyjson[A-Za-z0-9_]*\.h`
bool IsHeader(StringView name)
{
    if (!name.StartsWith("yyjson") || !name.EndsWith(".h"))
    {
        return false;
    }
    for (vse::usize i = 6; i + 2 < name.Length(); ++i)
    {
        if (!gates::IsIdentifierChar(name[i]))
        {
            return false;
        }
    }
    return name.Length() >= 8;
}

bool IsTarget(StringView token)
{
    return token == "yyjson";
}

}  // namespace

int main(int argc, char** argv)
{
    static const gates::NameBoundary gate = {
        "json_boundary_check",
        &IsHome,
        &IsCMakeHome,
        &IsName,
        &IsHeader,
        &IsTarget,
        "yyjson named outside engine/asset_import/json_view.cpp; use asset::JsonValue from asset_import/json_view.h (or "
        "add the file to tools/json_boundary_check/allowlist.txt with a reason): ",
        "nothing in it names yyjson any more; remove it"};
    return gates::RunNameBoundary(gate, argc, argv);
}
