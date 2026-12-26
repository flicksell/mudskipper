#include <miniz.h>

int main() {
    unsigned char packed[64], text[64];
    mz_ulong packed_size = sizeof(packed), size = sizeof(text);
    if (mz_compress(packed, &packed_size, reinterpret_cast<const unsigned char *>("hello"), 5) != MZ_OK) return 1;
    return mz_uncompress(text, &size, packed, packed_size) == MZ_OK && size == 5 ? 0 : 1;
}
