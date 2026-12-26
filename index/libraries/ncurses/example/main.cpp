#include <curses.h>

int main() {
    return curses_version() != nullptr ? 0 : 1;
}
