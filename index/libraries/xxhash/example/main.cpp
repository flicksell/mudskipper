#include <xxhash.h>

int main() {
    return XXH_versionNumber() > 0 && XXH64("ok", 2, 0) != 0 ? 0 : 1;
}
