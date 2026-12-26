#include <sol/sol.hpp>

int main() {
    sol::state lua;
    lua.script("x = 1 + 2");
    return lua.get<int>("x") == 3 ? 0 : 1;
}
