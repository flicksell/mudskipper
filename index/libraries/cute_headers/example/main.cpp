#define CUTE_C2_IMPLEMENTATION
#include <cute_c2.h>

int main() {
    c2Circle a = {{0, 0}, 1};
    c2Circle b = {{1, 0}, 1};
    return c2CircletoCircle(a, b) ? 0 : 1;
}
