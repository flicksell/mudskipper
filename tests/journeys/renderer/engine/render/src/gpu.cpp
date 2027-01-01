#include "render/gpu.hpp"

#include <cstdint>
#include <cstdlib>
#include <vector>

namespace render {

Gpu::Gpu(const char* application) {
#ifdef VULKAN_DRIVER
  setenv("VK_ADD_DRIVER_FILES", VULKAN_DRIVER, 1);
#endif
  result_ = volkInitialize();
  if (result_ != VK_SUCCESS) return;
  VkApplicationInfo about{};
  about.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
  about.pApplicationName = application;
  about.apiVersion = VK_API_VERSION_1_1;
  VkInstanceCreateInfo info{};
  info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
  info.pApplicationInfo = &about;
#ifdef __APPLE__
  const char* const extensions[] = {VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME};
  info.flags = VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
  info.enabledExtensionCount = 1;
  info.ppEnabledExtensionNames = extensions;
#endif
  result_ = vkCreateInstance(&info, nullptr, &instance_);
  if (result_ == VK_SUCCESS) volkLoadInstance(instance_);
}

Gpu::~Gpu() {
  if (instance_ != VK_NULL_HANDLE) vkDestroyInstance(instance_, nullptr);
}

std::string Gpu::describe() const {
  if (instance_ == VK_NULL_HANDLE) return "no Vulkan driver (" + std::to_string(result_) + ")";
  std::uint32_t count = 0;
  vkEnumeratePhysicalDevices(instance_, &count, nullptr);
  return std::to_string(count) + " devices";
}

}  // namespace render
