// The SPIR-V made during the build is what the code expects of it.
#include "shaders.hpp"

#include "check.hpp"
#include "gpu.hpp"

int main() {
  const ShaderInfo vertex = reflect(mesh_vertex_shader);
  CHECK(vertex.bindings.empty());
  CHECK(vertex.push_constants == sizeof(DrawConstants));

  const ShaderInfo fragment = reflect(mesh_fragment_shader);
  CHECK(fragment.bindings == std::vector<std::string>{"0.0 base_color"});
  CHECK(fragment.push_constants == sizeof(DrawConstants));
}
