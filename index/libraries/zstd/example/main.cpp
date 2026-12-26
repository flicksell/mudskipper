#include <zstd.h>

int main() {
    return ZSTD_versionNumber() > 0 ? 0 : 1;
}
