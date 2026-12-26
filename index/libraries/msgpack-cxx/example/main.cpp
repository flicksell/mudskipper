#include <msgpack.hpp>

int main() {
    msgpack::sbuffer buffer;
    msgpack::pack(buffer, 42);
    msgpack::object_handle handle = msgpack::unpack(buffer.data(), buffer.size());
    return handle.get().as<int>() == 42 ? 0 : 1;
}
