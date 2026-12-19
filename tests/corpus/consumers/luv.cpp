#include <lua.hpp>
extern "C" {
#include <luv/luv.h>
}

int main() {
    lua_State *L = luaL_newstate();
    if (!L) return 1;
    luaL_openlibs(L);
    luaL_requiref(L, "luv", luaopen_luv, 1);
    lua_pop(L, 1);
    int rc = luaL_dostring(L, "assert(type(luv.version_string()) == 'string')");
    lua_close(L);
    return rc == LUA_OK ? 0 : 1;
}
