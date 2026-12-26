#include <cstdint>
#include <tinycbor/cbor.h>

int main() {
    uint8_t buffer[16];
    CborEncoder encoder;
    cbor_encoder_init(&encoder, buffer, sizeof(buffer), 0);
    if (cbor_encode_int(&encoder, 42) != CborNoError) return 1;
    return cbor_encoder_get_buffer_size(&encoder, buffer) == 2 ? 0 : 1;
}
