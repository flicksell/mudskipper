#include <cstring>
#include <vulkan/vulkan.h>
#include <vulkan/utility/vk_format_utils.h>
#include <vulkan/utility/vk_safe_struct.hpp>
#include <vulkan/vk_enum_string_helper.h>

int main() {
    vku::safe_VkApplicationInfo info;
    bool ok = std::strcmp(string_VkResult(VK_SUCCESS), "VK_SUCCESS") == 0 && info.apiVersion == 0;
    return ok && vkuFormatIsColor(VK_FORMAT_R8G8B8A8_UNORM) ? 0 : 1;
}
