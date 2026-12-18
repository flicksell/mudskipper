#include <bzlib.h>

int main() {
    return BZ2_bzlibVersion() != nullptr ? 0 : 1;
}
