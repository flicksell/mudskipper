// A model loads, and its image survives the way through a KTX 2 file to blocks for the GPU.
#include "assets.hpp"

#include "check.hpp"

int main() {
  const Model model = load_model("assets/floor.gltf");
  CHECK(model.mesh.vertices.size() == 4);
  CHECK(model.mesh.vertices[2].position == glm::vec3(1, 0, 1));
  CHECK(model.mesh.indices.size() == 6);
  CHECK(model.base_color.width == 64 && model.base_color.height == 64);

  const auto file = pack_texture(model.base_color);
  CHECK(file.size() > 12 && file[1] == 'K' && file[2] == 'T' && file[3] == 'X');
  CHECK(unpack_texture(file).size() == 64 * 64);  // BC7 has one byte for each pixel
}
