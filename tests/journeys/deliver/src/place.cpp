#include "place.hpp"

#if defined(_WIN32)
#include <windows.h>

std::filesystem::path program_folder() {
  wchar_t path[32768];
  GetModuleFileNameW(nullptr, path, 32768);
  return std::filesystem::path(path).parent_path();
}
#elif defined(__APPLE__)
#include <mach-o/dyld.h>

std::filesystem::path program_folder() {
  char path[4096];
  uint32_t size = sizeof path;
  _NSGetExecutablePath(path, &size);
  return std::filesystem::canonical(path).parent_path();
}
#else
std::filesystem::path program_folder() { return std::filesystem::canonical("/proc/self/exe").parent_path(); }
#endif
