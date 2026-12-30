#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <span>
#include <string>

#include <glm/mat4x4.hpp>
#include <glm/vec4.hpp>
#include <volk.h>

#include <VkBootstrap.h>
#include <vk_mem_alloc.h>

// The push constants of shaders/camera.glsl.
struct DrawConstants {
  glm::mat4 view_projection;
  glm::vec4 tint;
};

// A Vulkan 1.3 device with its queue and its memory allocator.
class Gpu {
 public:
  // Null when this machine has no usable Vulkan driver; `why` then says what is missing.
  static std::unique_ptr<Gpu> open(std::string& why);
  ~Gpu();
  Gpu(const Gpu&) = delete;
  Gpu& operator=(const Gpu&) = delete;

  // Copies the bytes into a buffer of the device, waits, and destroys it. True when all went well.
  bool upload(std::span<const std::byte> bytes) const;
  // True when the driver takes the SPIR-V.
  bool accepts(std::span<const std::uint32_t> spirv) const;

  const char* name() const { return device.physical_device.properties.deviceName; }

  // Whether the validation layer checks each call, and how many mistakes it has found so far.
  bool validated = false;
  std::atomic<int> mistakes = 0;

  vkb::Instance instance;
  vkb::Device device;
  VkQueue queue = VK_NULL_HANDLE;
  std::uint32_t queue_family = 0;
  VmaAllocator allocator = VK_NULL_HANDLE;

 private:
  Gpu() = default;
};
