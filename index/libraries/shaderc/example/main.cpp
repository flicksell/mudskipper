#include <cstdint>
#include <fstream>
#include <iterator>
#include <string>
#include <shaderc/shaderc.hpp>

static const std::uint32_t built[] = {
#include "shader.inc"
};

int main() {
    std::ifstream file(SHADER);
    const std::string text(std::istreambuf_iterator<char>(file), {});
    shaderc::Compiler compiler;
    shaderc::CompileOptions options;
    options.SetTargetEnvironment(shaderc_target_env_vulkan, shaderc_env_version_vulkan_1_3);
    const auto plain = compiler.CompileGlslToSpv(text, shaderc_compute_shader, "shader.comp", options);
    options.SetOptimizationLevel(shaderc_optimization_level_performance);
    const auto small = compiler.CompileGlslToSpv(text, shaderc_compute_shader, "shader.comp", options);
    if (plain.GetCompilationStatus() != shaderc_compilation_status_success) return 1;
    if (small.GetCompilationStatus() != shaderc_compilation_status_success) return 2;
    if (small.end() - small.begin() >= plain.end() - plain.begin()) return 3;
    return built[0] == 0x07230203u && std::size(built) < std::size_t(plain.end() - plain.begin()) ? 0 : 4;
}
