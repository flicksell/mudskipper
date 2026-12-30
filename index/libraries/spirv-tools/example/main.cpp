#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include <spirv-tools/libspirv.hpp>
#include <spirv-tools/optimizer.hpp>

// What spirv-opt wrote during the build has lost the variable that nothing reads, and the library
// makes the same of the text.
int main() {
    const auto read = [](const char* path) {
        std::ifstream file(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(file), {});
    };
    const std::string bytes = read(FOLDER "/shader.spv"), plain = read(FOLDER "/plain.spv");
    if (bytes.empty() || bytes.size() >= plain.size()) return 1;
    std::vector<std::uint32_t> words(plain.size() / 4), smaller;
    std::memcpy(words.data(), plain.data(), plain.size());

    spvtools::Optimizer optimizer(SPV_ENV_VULKAN_1_3);
    optimizer.RegisterPerformancePasses();
    if (!optimizer.Run(words.data(), words.size(), &smaller)) return 2;
    if (!spvtools::SpirvTools(SPV_ENV_VULKAN_1_3).Validate(smaller)) return 3;
    return smaller.size() < words.size() ? 0 : 4;
}
