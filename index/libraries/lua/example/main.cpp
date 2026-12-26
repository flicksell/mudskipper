#include <lua.hpp>

int main() {
    lua_State *L = luaL_newstate();
    if (!L) return 1;
    luaL_openlibs(L);
    int rc = luaL_dostring(L, "return 1 + 1");
    lua_close(L);
    return rc == LUA_OK ? 0 : 1;
}
