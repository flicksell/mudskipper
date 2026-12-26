#define RAYGUI_IMPLEMENTATION
#include <raylib.h>
#include <raygui.h>

int main() {
    GuiLock();
    return GuiIsLocked() ? 0 : 1;
}
