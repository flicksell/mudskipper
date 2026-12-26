#include <cstdint>
#include <zlib-ng.h>

int main() {
    const uint8_t text[] = "hello hello";
    return zng_crc32(0, text, sizeof(text)) != 0 && zlibng_version()[0] == '2' ? 0 : 1;
}
