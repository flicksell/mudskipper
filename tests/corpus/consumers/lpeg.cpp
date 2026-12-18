#include <lua.hpp>

extern "C" int luaopen_lpeg(lua_State *L);

int main() {
    lua_State *L = luaL_newstate();
    if (!L) return 1;
    luaL_openlibs(L);
    luaL_requiref(L, "lpeg", luaopen_lpeg, 1);
    lua_pop(L, 1);
    int rc = luaL_dostring(L, "assert(lpeg.match(lpeg.P(\"ab\"), \"abc\") == 3)");
    lua_close(L);
    return rc == LUA_OK ? 0 : 1;
}
