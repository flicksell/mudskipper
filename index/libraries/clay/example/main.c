#define CLAY_IMPLEMENTATION
#include <clay.h>

int main(void) {
    return Clay_MinMemorySize() > 0 ? 0 : 1;
}
