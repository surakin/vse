// luajit_boundary_check: the LuaJIT boundary gate (Phase 27 Day 445). A C++ program since Phase 29 Day 528 (it was
// check.cmake, run with cmake -P; the two gave the same report on the tree and on every fixture before the script was
// deleted).
//
//   luajit_boundary_check --root <tree> [--allowlist <file>]
//
// Only the files under engine/script/luajit/ may include lua.h, lua.hpp, lualib.h, lauxlib.h, luaconf.h or luajit.h or
// name LuaJIT's API: a `lua_`, `luaL_`, `luaopen_` or `luaJIT_` function, a `LUA_` or `LUAJIT_` macro. Everything else
// reaches scripts through the script module's interface. A CMake file outside engine/script/ and third_party/ may not
// link the `luajit` target either. Exempt: comments, string literals and the files in the allow list (`path|reason`).
// A stale allow-list entry fails the gate, so the list only shrinks.
//
// Exit status: 0 clean; 1 problems; 2 a file or directory could not be read; 64 wrong arguments.
#include "name_boundary.h"

namespace
{

using gates::StringView;

bool IsHome(StringView file)
{
    return file.StartsWith("engine/script/luajit/");
}

bool IsCMakeHome(StringView file)
{
    return file.StartsWith("engine/script/");
}

bool IsUpperName(StringView token, StringView prefix)
{
    if (!token.StartsWith(prefix) || token.Length() == prefix.Length())
    {
        return false;
    }
    for (vse::usize i = prefix.Length(); i < token.Length(); ++i)
    {
        const char c = token[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'))
        {
            return false;
        }
    }
    return true;
}

bool HasIdentifierAfter(StringView token, StringView prefix)
{
    return token.StartsWith(prefix) && token.Length() > prefix.Length();
}

// `lua_X+`, `luaL_X+`, `luaopen_X+`, `luaJIT_X+` (X an identifier character), `LUA_[A-Z0-9_]+`, `LUAJIT_[A-Z0-9_]+`, as
// a whole identifier.
bool IsName(StringView token)
{
    return HasIdentifierAfter(token, "lua_") || HasIdentifierAfter(token, "luaL_") ||
           HasIdentifierAfter(token, "luaopen_") || HasIdentifierAfter(token, "luaJIT_") ||
           IsUpperName(token, "LUA_") || IsUpperName(token, "LUAJIT_");
}

// `(lua|lualib|lauxlib|luaconf|luajit)\.(h|hpp)`
bool IsHeader(StringView name)
{
    static const char* const kNames[] = {"lua.h",       "lua.hpp",   "lualib.h",    "lualib.hpp", "lauxlib.h",
                                         "lauxlib.hpp", "luaconf.h", "luaconf.hpp", "luajit.h",   "luajit.hpp"};
    for (const char* n : kNames)
    {
        if (name == n)
        {
            return true;
        }
    }
    return false;
}

bool IsTarget(StringView token)
{
    return token == "luajit";
}

}  // namespace

int main(int argc, char** argv)
{
    static const gates::NameBoundary gate = {
        "luajit_boundary_check",
        &IsHome,
        &IsCMakeHome,
        &IsName,
        &IsHeader,
        &IsTarget,
        "LuaJIT named outside engine/script/luajit/; use the script module's interface (or add the file to "
        "tools/luajit_boundary_check/allowlist.txt with a reason): ",
        "nothing in it names LuaJIT any more; remove it"};
    return gates::RunNameBoundary(gate, argc, argv);
}
