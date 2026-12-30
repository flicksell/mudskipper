#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <vulkan/vulkan.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

// The loader opens the layer once there is a driver. A machine without one can still see that the
// loader finds the layer, and that the library is whole.
int main() {
#ifdef _WIN32
    // The loader heeds no environment variable in a program that runs as an administrator, as this
    // one may, so the layer is opened alone.
    const HMODULE layer = LoadLibraryA("VkLayer_khronos_validation.dll");
    return layer && GetProcAddress(layer, "vkGetInstanceProcAddr") ? 0 : 1;
#else
    setenv("VK_ADD_LAYER_PATH", LAYER_FOLDER, 1);
    std::uint32_t count = 0;
    if (vkEnumerateInstanceLayerProperties(&count, nullptr) != VK_SUCCESS) return 1;
    std::vector<VkLayerProperties> layers(count);
    if (vkEnumerateInstanceLayerProperties(&count, layers.data()) != VK_SUCCESS) return 2;
    bool found = false;
    for (const auto& one : layers) found = found || std::strcmp(one.layerName, "VK_LAYER_KHRONOS_validation") == 0;
    if (!found) return 3;
#ifdef __APPLE__
    void* layer = dlopen("libVkLayer_khronos_validation.dylib", RTLD_NOW);
#else
    void* layer = dlopen("libVkLayer_khronos_validation.so", RTLD_NOW);
#endif
    return layer && dlsym(layer, "vkGetInstanceProcAddr") ? 0 : 4;
#endif
}
