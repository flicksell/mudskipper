#include <cstdint>
#include <vector>
#include <bitsery/bitsery.h>
#include <bitsery/adapter/buffer.h>
#include <bitsery/traits/vector.h>

int main() {
    std::vector<uint8_t> buffer;
    bitsery::Serializer<bitsery::OutputBufferAdapter<std::vector<uint8_t>>> out{buffer};
    out.value4b(uint32_t{7});
    out.adapter().flush();
    return out.adapter().writtenBytesCount() == 4 ? 0 : 1;
}
