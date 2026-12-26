#include <zlib.h>

int main() {
    return zlibVersion() != nullptr ? 0 : 1;
}
