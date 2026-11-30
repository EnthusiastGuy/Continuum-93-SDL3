// Continuum 93 Lua compiler: a .lua file -> C for the machine's own C compiler (docs/LUA.md, D-46).
// Integer-only Lua 5.4 subset; the guest runtime it calls is Data/os/lua/luart.c.
#pragma once
#include <string>
#include <string_view>

namespace c93 {

struct LuaResult {
    std::string cText;   // the program's C, without the runtime; empty on error
    std::string error;   // "<file>:<line>: <message>", empty when it compiled
    int lines = 0;       // Lua source lines
};

LuaResult compileLua(std::string_view source, const std::string& fileName);

} // namespace c93
