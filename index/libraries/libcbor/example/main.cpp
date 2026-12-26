#include <cbor.h>

int main() {
    cbor_item_t *item = cbor_build_uint8(42);
    int ok = cbor_get_uint8(item) == 42;
    cbor_decref(&item);
    return ok ? 0 : 1;
}
