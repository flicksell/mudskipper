#include <brotli/decode.h>

int main() {
    return BrotliDecoderVersion() > 0 ? 0 : 1;
}
