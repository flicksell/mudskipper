// Each graphics interface opens and works, or says that this machine has no driver for it.
#include <cstdio>

#include "check.hpp"
#include "direct3d.hpp"
#include "gpu.hpp"
#include "shaders.hpp"

int main() {
  std::string what;
  if (const auto gpu = Gpu::open(what)) {
    std::printf("Vulkan on %s\n", gpu->name());
    CHECK(gpu->upload(std::as_bytes(mesh_vertex_shader)));
    CHECK(gpu->accepts(mesh_vertex_shader));
    CHECK(gpu->accepts(mesh_fragment_shader));
  } else {
    std::printf("%s\n", what.c_str());
    CHECK(!what.empty());
  }
  CHECK(try_direct3d(what));
  std::printf("%s\n", what.c_str());
}
