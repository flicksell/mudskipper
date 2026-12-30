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
    CHECK(gpu->mistakes == 0);
    if (gpu->validated) {
      // The layer finds a buffer without a size, which Vulkan does not allow.
      std::printf("a mistake on purpose, for the validation layer:\n");
      VkBufferCreateInfo info{};
      info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
      info.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
      VkBuffer buffer = VK_NULL_HANDLE;
      if (vkCreateBuffer(gpu->device.device, &info, nullptr, &buffer) == VK_SUCCESS) {
        vkDestroyBuffer(gpu->device.device, buffer, nullptr);
      }
      CHECK(gpu->mistakes > 0);
    } else {
      std::printf("without the validation layer\n");
    }
  } else {
    std::printf("%s\n", what.c_str());
    CHECK(!what.empty());
  }
  CHECK(try_direct3d(what));
  std::printf("%s\n", what.c_str());
}
