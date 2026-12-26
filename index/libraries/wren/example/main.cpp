#include <wren.hpp>

int main() {
    WrenConfiguration config;
    wrenInitConfiguration(&config);
    WrenVM* vm = wrenNewVM(&config);
    WrenInterpretResult result = wrenInterpret(vm, "main", "var x = 1 + 2");
    wrenFreeVM(vm);
    return result == WREN_RESULT_SUCCESS ? 0 : 1;
}
