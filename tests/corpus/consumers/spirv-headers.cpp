#include <spirv/unified1/spirv.hpp>

int main() {
    return spv::MagicNumber == 0x07230203u ? 0 : 1;
}
