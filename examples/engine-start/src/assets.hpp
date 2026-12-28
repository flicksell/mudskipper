#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

struct Vertex {
  glm::vec3 position;
  glm::vec2 uv;
};

struct Mesh {
  std::vector<Vertex> vertices;
  std::vector<std::uint32_t> indices;
};

struct Image {
  int width = 0;
  int height = 0;
  std::vector<std::uint8_t> rgba;
};

struct Model {
  Mesh mesh;
  Image base_color;
};

// The first primitive of a glTF file and its image. The indices are in an order that suits a GPU.
Model load_model(const std::filesystem::path& file);

// Packs the image as a KTX 2 texture in Basis Universal's format, as a file on disk would hold it.
std::vector<std::uint8_t> pack_texture(const Image& image);

// The bytes of that texture for a GPU, as BC7 blocks.
std::vector<std::uint8_t> unpack_texture(const std::vector<std::uint8_t>& ktx2);
