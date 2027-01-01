#pragma once

#include <volk.h>

#include <string>

namespace render {

// Vulkan, as far as it starts on this machine.
class Gpu {
 public:
  explicit Gpu(const char* application);
  ~Gpu();
  Gpu(const Gpu&) = delete;
  Gpu& operator=(const Gpu&) = delete;
  // "2 devices", or why there are none.
  std::string describe() const;

 private:
  VkInstance instance_ = VK_NULL_HANDLE;
  VkResult result_ = VK_SUCCESS;
};

// How many bytes of a block of 1024 the allocator gives for `wanted`, aligned to 256.
unsigned place(unsigned wanted);

}  // namespace render
