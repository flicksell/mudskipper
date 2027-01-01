#include "util/library_names.hpp"

#include <algorithm>
#include <string_view>

namespace mud {

std::string without_version(std::string name) {
  for (std::size_t dot = name.rfind('.');
       dot != std::string::npos && dot > 0 && dot + 1 < name.size() &&
       name.find_first_not_of("0123456789", dot + 1) == std::string::npos;
       dot = name.rfind('.')) {
    name.resize(dot);
  }
  return name;
}

std::optional<std::string> library_name(const std::filesystem::path& file) {
  std::string name = file.filename().string();
  std::string small = name; // Windows' files have any case: WS2_32.LIB
  std::ranges::transform(small, small.begin(), [](char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
  });
  const auto cut = [&](std::size_t size) {
    name.resize(size);
    small.resize(size);
  };
  std::size_t so = small.find(".so");
  while (so != std::string::npos && so + 3 != small.size() && small[so + 3] != '.') {
    so = small.find(".so", so + 1);
  }
  if (so != std::string::npos && so > 0) {
    cut(so);
  } else {
    cut(without_version(small).size());
    const auto ends = [&](std::string_view extension) {
      return small.size() > extension.size() && small.ends_with(extension);
    };
    if (ends(".dylib") || ends(".tbd")) {
      cut(small.rfind('.'));
      cut(without_version(small).size());
    } else if (ends(".a") || ends(".lib") || ends(".dll")) {
      cut(small.rfind('.'));
      if (ends(".dll")) cut(small.rfind('.')); // libz.dll.a, for linking with libz.dll
    } else {
      return std::nullopt;
    }
  }
  if (name.starts_with("lib") && name.size() > 3) name.erase(0, 3);
  return name;
}

std::optional<std::string> link_name(const std::filesystem::path& file) {
  const std::string name = file.filename().string();
  if (name.ends_with(".lib") && name.size() > 4) return name.substr(0, name.size() - 4);
  if (!name.starts_with("lib")) return std::nullopt;
  for (const std::string_view extension : {".a", ".so", ".dylib", ".tbd"}) {
    if (name.ends_with(extension) && name.size() > extension.size() + 3) {
      return name.substr(3, name.size() - extension.size() - 3);
    }
  }
  return std::nullopt;
}

} // namespace mud
