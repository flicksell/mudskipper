#define VOLK_IMPLEMENTATION
#include <volk.h>

int main() {
    return volkGetInstanceVersion() == 0 ? 0 : 1;
}
