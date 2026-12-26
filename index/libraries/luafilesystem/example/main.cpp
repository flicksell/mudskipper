#include <lua.hpp>
extern "C" {
#include <lfs.h>
}

int main() {
    lua_State *L = luaL_newstate();
    if (!L) return 1;
    luaL_openlibs(L);
    luaL_requiref(L, "lfs", luaopen_lfs, 1);
    lua_pop(L, 1);
    int rc = luaL_dostring(L, "assert(type(lfs.currentdir()) == 'string')");
    lua_close(L);
    return rc == LUA_OK ? 0 : 1;
}
