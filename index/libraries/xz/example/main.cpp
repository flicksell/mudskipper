#include <lzma.h>

int main() {
    return lzma_version_number() > 0 ? 0 : 1;
}
