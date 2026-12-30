#include "shaders.hpp"

#include <stdexcept>

#include <fmt/format.h>
#include <spirv_reflect.h>

static const std::uint32_t mesh_vert[] = {
#include "shaders/mesh.vert.inc"
};
static const std::uint32_t mesh_frag[] = {
#include "shaders/mesh.frag.inc"
};

const std::span<const std::uint32_t> mesh_vertex_shader = mesh_vert;
const std::span<const std::uint32_t> mesh_fragment_shader = mesh_frag;

ShaderInfo reflect(std::span<const std::uint32_t> spirv) {
  SpvReflectShaderModule module{};
  if (spvReflectCreateShaderModule(spirv.size_bytes(), spirv.data(), &module) != SPV_REFLECT_RESULT_SUCCESS) {
    throw std::runtime_error("not a SPIR-V shader");
  }
  ShaderInfo info;
  for (const auto& binding : std::span(module.descriptor_bindings, module.descriptor_binding_count)) {
    info.bindings.push_back(fmt::format("{}.{} {}", binding.set, binding.binding, binding.name));
  }
  for (const auto& block : std::span(module.push_constant_blocks, module.push_constant_block_count)) {
    info.push_constants += block.size;
  }
  spvReflectDestroyShaderModule(&module);
  return info;
}
