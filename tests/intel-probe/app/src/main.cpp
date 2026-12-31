// Makes an instance from the MoltenVK named by the first argument, as a loader would, and uses each device.
#include <dlfcn.h>
#include <vulkan/vulkan.h>
#include <cstdio>
#include <vector>
#define GET(name) auto name = (PFN_##name)get(instance, #name)
int main(int, char** argv) {
  setvbuf(stdout, nullptr, _IONBF, 0);
  void* library = dlopen(argv[1], RTLD_NOW);
  if (!library) return printf("dlopen: %s\n", dlerror()), 2;
  auto get = (PFN_vkGetInstanceProcAddr)dlsym(library, "vkGetInstanceProcAddr");
  VkInstance instance = VK_NULL_HANDLE;
  GET(vkCreateInstance);
  VkApplicationInfo application{VK_STRUCTURE_TYPE_APPLICATION_INFO};
  application.apiVersion = VK_API_VERSION_1_3;
  VkInstanceCreateInfo info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
  info.pApplicationInfo = &application;
  VkResult result = vkCreateInstance(&info, nullptr, &instance);
  printf("PROBE vkCreateInstance = %d\n", result);
  if (result) return 0;
  GET(vkEnumeratePhysicalDevices); GET(vkGetPhysicalDeviceProperties); GET(vkGetPhysicalDeviceQueueFamilyProperties);
  GET(vkCreateDevice); GET(vkDestroyDevice); GET(vkDestroyInstance); GET(vkCreateBuffer); GET(vkDestroyBuffer);
  uint32_t count = 0;
  result = vkEnumeratePhysicalDevices(instance, &count, nullptr);
  printf("PROBE devices = %u (%d)\n", count, result);
  std::vector<VkPhysicalDevice> devices(count);
  vkEnumeratePhysicalDevices(instance, &count, devices.data());
  for (VkPhysicalDevice physical : devices) {
    VkPhysicalDeviceProperties p; vkGetPhysicalDeviceProperties(physical, &p);
    printf("PROBE device %s, vendor %x, api %x, sets %u\n", p.deviceName, p.vendorID, p.apiVersion, p.limits.maxBoundDescriptorSets);
    float priority = 1;
    VkDeviceQueueCreateInfo queue{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    queue.queueCount = 1; queue.pQueuePriorities = &priority;
    VkDeviceCreateInfo d{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    d.queueCreateInfoCount = 1; d.pQueueCreateInfos = &queue;
    VkDevice device = VK_NULL_HANDLE;
    result = vkCreateDevice(physical, &d, nullptr, &device);
    printf("PROBE vkCreateDevice = %d\n", result);
    if (result) continue;
    VkBufferCreateInfo b{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    b.size = 256; b.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
    VkBuffer buffer = VK_NULL_HANDLE;
    printf("PROBE vkCreateBuffer = %d\n", vkCreateBuffer(device, &b, nullptr, &buffer));
    vkDestroyBuffer(device, buffer, nullptr);
    vkDestroyDevice(device, nullptr);
  }
  vkDestroyInstance(instance, nullptr);
  printf("PROBE done\n");
}
