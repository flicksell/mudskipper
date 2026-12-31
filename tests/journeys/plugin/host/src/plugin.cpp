#include "plugin.hpp"

#include <algorithm>
#include <stdexcept>

#include <effect/effect.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

Plugin::Plugin(const std::filesystem::path& file) {
#ifdef _WIN32
  library_ = {LoadLibraryW(file.c_str()), [](void* library) {
                if (library) FreeLibrary(static_cast<HMODULE>(library));
              }};
#else
  library_ = {dlopen(file.c_str(), RTLD_NOW | RTLD_LOCAL), [](void* library) {
                if (library) dlclose(library);
              }};
#endif
  if (!library_) throw std::runtime_error("cannot load " + file.string());
}

void* Plugin::find(const char* function) const {
#ifdef _WIN32
  void* found = reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(library_.get()), function));
#else
  void* found = dlsym(library_.get(), function);
#endif
  if (!found) throw std::runtime_error(std::string("no plugin: it has no ") + function);
  return found;
}

std::string Plugin::name() const { return reinterpret_cast<decltype(&effect_name)>(find("effect_name"))(); }

std::string Plugin::apply(const std::string& text) const {
  std::string out(text.size() + 1, '\0');
  reinterpret_cast<decltype(&effect_apply)>(find("effect_apply"))(text.c_str(), out.data(), text.size());
  out.resize(text.size());
  return out;
}

std::vector<Plugin> load_all(const std::filesystem::path& folder) {
  std::vector<std::filesystem::path> files;
  for (const auto& entry : std::filesystem::directory_iterator(folder)) {
    const std::filesystem::path kind = entry.path().extension();
    if (kind == ".so" || kind == ".dylib" || kind == ".dll") files.push_back(entry.path());
  }
  std::sort(files.begin(), files.end());
  return {files.begin(), files.end()};
}
