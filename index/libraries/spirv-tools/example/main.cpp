#include <cstdint>
#include <string>
#include <vector>
#include <spirv-tools/libspirv.hpp>
#include <spirv-tools/optimizer.hpp>

int main() {
    spvtools::SpirvTools tools(SPV_ENV_UNIVERSAL_1_3);
    std::vector<std::uint32_t> words;
    if (!tools.Assemble(std::string("OpCapability Shader\nOpCapability Linkage\nOpMemoryModel Logical GLSL450\n"), &words)) return 1;
    spvtools::Optimizer optimizer(SPV_ENV_UNIVERSAL_1_3);
    optimizer.RegisterPerformancePasses();
    std::vector<std::uint32_t> smaller;
    return optimizer.Run(words.data(), words.size(), &smaller) ? 0 : 2;
}
