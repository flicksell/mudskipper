#include <msgpack.h>

int main() {
    msgpack_sbuffer buffer;
    msgpack_sbuffer_init(&buffer);
    msgpack_packer packer;
    msgpack_packer_init(&packer, &buffer, msgpack_sbuffer_write);
    msgpack_pack_int(&packer, 42);
    msgpack_unpacked result;
    msgpack_unpacked_init(&result);
    const bool ok = msgpack_unpack_next(&result, buffer.data, buffer.size, nullptr) ==
                        MSGPACK_UNPACK_SUCCESS &&
                    result.data.via.i64 == 42;
    msgpack_unpacked_destroy(&result);
    msgpack_sbuffer_destroy(&buffer);
    return ok ? 0 : 1;
}
