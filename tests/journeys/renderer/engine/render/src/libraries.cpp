// volk and the allocator are headers whose code is compiled in one file, this one.
#define VOLK_IMPLEMENTATION
#include <volk.h>

#define VMA_IMPLEMENTATION
#define VMA_STATIC_VULKAN_FUNCTIONS 0
#define VMA_DYNAMIC_VULKAN_FUNCTIONS 1
#include <vk_mem_alloc.h>

#include "render/gpu.hpp"

unsigned render::place(unsigned wanted) {
  VmaVirtualBlockCreateInfo about{};
  about.size = 1024;
  VmaVirtualBlock block = VK_NULL_HANDLE;
  if (vmaCreateVirtualBlock(&about, &block) != VK_SUCCESS) return 0;
  VmaVirtualAllocationCreateInfo info{};
  info.size = wanted;
  info.alignment = 256;
  VmaVirtualAllocation place = VK_NULL_HANDLE;
  VkDeviceSize offset = 0;
  VmaVirtualAllocationInfo got{};
  if (vmaVirtualAllocate(block, &info, &place, &offset) == VK_SUCCESS) {
    vmaGetVirtualAllocationInfo(block, place, &got);
    vmaVirtualFree(block, place);
  }
  vmaDestroyVirtualBlock(block);
  return static_cast<unsigned>(got.size);
}
