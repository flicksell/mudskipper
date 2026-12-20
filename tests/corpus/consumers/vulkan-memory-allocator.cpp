#define VMA_IMPLEMENTATION
#define VMA_STATIC_VULKAN_FUNCTIONS 0
#define VMA_DYNAMIC_VULKAN_FUNCTIONS 0
#include <vk_mem_alloc.h>

int main() {
    VmaVirtualBlockCreateInfo info{};
    info.size = 1024;
    VmaVirtualBlock block = nullptr;
    if (vmaCreateVirtualBlock(&info, &block) != VK_SUCCESS || !block) return 1;
    vmaDestroyVirtualBlock(block);
    return 0;
}
