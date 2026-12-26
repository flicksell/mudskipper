#include <lz4.h>

int main() {
    return LZ4_versionNumber() > 0 ? 0 : 1;
}
