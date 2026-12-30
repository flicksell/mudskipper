#include "vulkan_files.hpp"

#include <cstdlib>

#ifdef _WIN32
#include <windows.h>
#endif

[[maybe_unused]] static void set_variable(const char* name, const char* value) {
#ifdef _WIN32
  SetEnvironmentVariableA(name, value);
#else
  setenv(name, value, 1);
#endif
}

void name_vulkan_files() {
#ifdef VALIDATION_LAYER
  set_variable("VK_ADD_LAYER_PATH", VALIDATION_LAYER);
#endif
#ifdef VULKAN_DRIVER
  set_variable("VK_ADD_DRIVER_FILES", VULKAN_DRIVER);
#endif
}
