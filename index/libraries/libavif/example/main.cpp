#include <avif/avif.h>

int main() {
    return avifVersion() != nullptr ? 0 : 1;
}
