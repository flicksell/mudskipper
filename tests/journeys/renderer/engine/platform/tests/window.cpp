#include <platform/window.hpp>

int main() { return platform::Window(320, 200, "test", true).width() == 320 ? 0 : 1; }
