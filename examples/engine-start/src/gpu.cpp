// volk and VulkanMemoryAllocator are headers whose code is compiled in one file, this one.
#define VOLK_IMPLEMENTATION
#define VMA_IMPLEMENTATION
#define VMA_STATIC_VULKAN_FUNCTIONS 0
#define VMA_DYNAMIC_VULKAN_FUNCTIONS 1

#include "gpu.hpp"

#include <cstdio>

#include "vulkan_files.hpp"

static VKAPI_ATTR VkBool32 VKAPI_CALL on_mistake(VkDebugUtilsMessageSeverityFlagBitsEXT,
                                                 VkDebugUtilsMessageTypeFlagsEXT,
                                                 const VkDebugUtilsMessengerCallbackDataEXT* data, void* mistakes) {
  std::fprintf(stderr, "%s\n", data->pMessage);
  ++*static_cast<std::atomic<int>*>(mistakes);
  return VK_FALSE;
}

std::unique_ptr<Gpu> Gpu::open(std::string& why) {
  name_vulkan_files();
  if (volkInitialize() != VK_SUCCESS) {
    why = "no Vulkan driver (the Vulkan loader is not installed)";
    return nullptr;
  }
  std::unique_ptr<Gpu> gpu(new Gpu);
  const auto system = vkb::SystemInfo::get_system_info(vkGetInstanceProcAddr);
#ifndef NDEBUG
  gpu->validated = system && system->validation_layers_available;
#endif
  const auto instance = vkb::InstanceBuilder(vkGetInstanceProcAddr)
                            .set_app_name("engine-start")
                            .require_api_version(1, 3)
                            .set_headless()
                            .request_validation_layers(gpu->validated)
                            .set_debug_messenger_severity(VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT)
                            .set_debug_messenger_type(VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT)
                            .set_debug_callback(on_mistake)
                            .set_debug_callback_user_data_pointer(&gpu->mistakes)
                            .build();
  if (!instance) {
    why = "no Vulkan driver (" + instance.error().message() + ")";
    return nullptr;
  }
  gpu->instance = *instance;
  volkLoadInstance(gpu->instance.instance);

  VkPhysicalDeviceVulkan13Features features{};
  features.dynamicRendering = VK_TRUE;
  features.synchronization2 = VK_TRUE;
  const auto physical = vkb::PhysicalDeviceSelector(gpu->instance)
                            .set_minimum_version(1, 3)
                            .set_required_features_13(features)
                            .select();
  if (!physical) {
    why = "no Vulkan 1.3 device: " + physical.error().message();
    return nullptr;
  }
  const auto device = vkb::DeviceBuilder(*physical).build();
  if (!device) {
    why = "the Vulkan device does not start: " + device.error().message();
    return nullptr;
  }
  gpu->device = *device;
  volkLoadDevice(gpu->device.device);
  gpu->queue = gpu->device.get_queue(vkb::QueueType::graphics).value();
  gpu->queue_family = gpu->device.get_queue_index(vkb::QueueType::graphics).value();

  VmaVulkanFunctions functions{};
  functions.vkGetInstanceProcAddr = vkGetInstanceProcAddr;
  functions.vkGetDeviceProcAddr = vkGetDeviceProcAddr;
  VmaAllocatorCreateInfo info{};
  info.instance = gpu->instance.instance;
  info.physicalDevice = gpu->device.physical_device.physical_device;
  info.device = gpu->device.device;
  info.vulkanApiVersion = VK_API_VERSION_1_3;
  info.pVulkanFunctions = &functions;
  if (vmaCreateAllocator(&info, &gpu->allocator) != VK_SUCCESS) {
    why = "VulkanMemoryAllocator does not start";
    return nullptr;
  }
  return gpu;
}

Gpu::~Gpu() {
  if (allocator != VK_NULL_HANDLE) vmaDestroyAllocator(allocator);
  vkb::destroy_device(device);
  vkb::destroy_instance(instance);
}

bool Gpu::upload(std::span<const std::byte> bytes) const {
  VkBufferCreateInfo buffer_info{};
  buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
  buffer_info.size = bytes.size();
  buffer_info.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
  VmaAllocationCreateInfo memory_info{};
  memory_info.usage = VMA_MEMORY_USAGE_AUTO;
  // Mapped for as long as it lives: vmaCopyMemoryToAllocation() otherwise unmaps memory before it flushes
  // it, which Vulkan does not allow and which shows where memory is not coherent.
  memory_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
  VkBuffer buffer = VK_NULL_HANDLE;
  VmaAllocation memory = VK_NULL_HANDLE;
  if (vmaCreateBuffer(allocator, &buffer_info, &memory_info, &buffer, &memory, nullptr) != VK_SUCCESS) return false;
  const bool copied = vmaCopyMemoryToAllocation(allocator, bytes.data(), memory, 0, bytes.size()) == VK_SUCCESS;
  vmaDestroyBuffer(allocator, buffer, memory);
  return copied;
}

bool Gpu::accepts(std::span<const std::uint32_t> spirv) const {
  VkShaderModuleCreateInfo info{};
  info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
  info.codeSize = spirv.size_bytes();
  info.pCode = spirv.data();
  VkShaderModule module = VK_NULL_HANDLE;
  if (vkCreateShaderModule(device.device, &info, nullptr, &module) != VK_SUCCESS) return false;
  vkDestroyShaderModule(device.device, module, nullptr);
  return true;
}
