#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

// The shaders of shaders/, compiled to SPIR-V during the build.
extern const std::span<const std::uint32_t> mesh_vertex_shader;
extern const std::span<const std::uint32_t> mesh_fragment_shader;

struct ShaderInfo {
  std::vector<std::string> bindings;  // "set.binding name"
  std::size_t push_constants = 0;     // bytes
};

// What a pipeline layout for this shader needs, read from its SPIR-V.
ShaderInfo reflect(std::span<const std::uint32_t> spirv);
