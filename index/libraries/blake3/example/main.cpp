#include <cstdint>
#include <blake3.h>

int main() {
    blake3_hasher hasher;
    blake3_hasher_init(&hasher);
    blake3_hasher_update(&hasher, "", 0);
    uint8_t out[BLAKE3_OUT_LEN];
    blake3_hasher_finalize(&hasher, out, sizeof(out));
    return out[0] == 0xaf ? 0 : 1;
}
