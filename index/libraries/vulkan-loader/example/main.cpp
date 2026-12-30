#include <cstdint>
#include <vulkan/vulkan.h>

// The loader answers this by itself, on a machine without a driver too.
int main() {
    std::uint32_t version = 0;
    return vkEnumerateInstanceVersion(&version) == VK_SUCCESS && version >= VK_API_VERSION_1_4 ? 0 : 1;
}
