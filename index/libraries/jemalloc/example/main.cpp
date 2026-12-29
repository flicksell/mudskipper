#include <cstddef>
#define JEMALLOC_MANGLE // its names have a prefix on macOS
#include <jemalloc/jemalloc.h>

int main() {
    unsigned arenas = 0;
    size_t size = sizeof(arenas);
    return mallctl("arenas.narenas", &arenas, &size, nullptr, 0) == 0 && arenas > 0 ? 0 : 1;
}
