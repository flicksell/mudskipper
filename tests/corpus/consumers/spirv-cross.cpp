#include <cstdint>
#include <vector>
#include <spirv_cross.hpp>

int main() {
    std::vector<uint32_t> spv = {
        0x07230203u, 0x00010000u, 0u, 5u, 0u,
        (2u << 16) | 17u, 1u,
        (3u << 16) | 14u, 0u, 1u,
        (5u << 16) | 15u, 0u, 1u, 0x6E69616Du, 0u,
        (2u << 16) | 19u, 2u,
        (3u << 16) | 33u, 3u, 2u,
        (5u << 16) | 54u, 2u, 1u, 0u, 3u,
        (2u << 16) | 248u, 4u,
        (1u << 16) | 253u,
        (1u << 16) | 56u,
    };
    spirv_cross::Compiler compiler(spv);
    return compiler.get_entry_points_and_stages().size() == 1 ? 0 : 1;
}
