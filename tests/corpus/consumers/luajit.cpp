#include <lua.hpp>
#include <luajit.h>

int main() {
    lua_State *L = luaL_newstate();
    if (!L) return 1;
    luaL_openlibs(L);
    int rc = luaL_dostring(L, "assert(jit ~= nil)");
    lua_close(L);
    return rc == 0 ? 0 : 1;
}
