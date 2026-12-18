#include "util/embedded.hpp"

#include <algorithm>
#include <cstddef>

namespace mud {

// Defined in the source file the bootstrap build generates (CMakeLists.txt). `files` has
// `file_count` entries.
namespace embedded_data {
struct File {
  const unsigned char* name;
  std::size_t name_size;
  const unsigned char* data;
  std::size_t data_size;
};
extern const File files[];
extern const std::size_t file_count;
} // namespace embedded_data

namespace {

std::string_view text(const unsigned char* bytes, std::size_t size) {
  return {reinterpret_cast<const char*>(bytes), size};
}

} // namespace

std::optional<std::string_view> embedded_file(std::string_view name) {
  for (std::size_t index = 0; index < embedded_data::file_count; ++index) {
    const embedded_data::File& file = embedded_data::files[index];
    if (text(file.name, file.name_size) == name) {
      return text(file.data, file.data_size);
    }
  }
  return std::nullopt;
}

std::vector<std::string_view> embedded_files(std::string_view prefix) {
  std::vector<std::string_view> names;
  for (std::size_t index = 0; index < embedded_data::file_count; ++index) {
    const embedded_data::File& file = embedded_data::files[index];
    const std::string_view name = text(file.name, file.name_size);
    if (name.starts_with(prefix)) {
      names.push_back(name);
    }
  }
  std::sort(names.begin(), names.end());
  return names;
}

} // namespace mud
