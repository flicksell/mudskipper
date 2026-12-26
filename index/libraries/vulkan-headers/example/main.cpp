#include <vulkan/vulkan.h>

int main() {
    VkApplicationInfo info{};
    info.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    info.apiVersion = VK_API_VERSION_1_0;
    return info.apiVersion == VK_API_VERSION_1_0 ? 0 : 1;
}
