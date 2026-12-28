#include "util/update.hpp"

#include <algorithm>
#include <cctype>

#include "util/names.hpp"
#include "util/process.hpp"

namespace mud {

std::string how_to_update(std::string_view program) {
  std::string path(program);
  std::ranges::transform(path, path.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  const std::string tool(names::tool);
  if (path.find("/cellar/" + tool + "/") != std::string::npos) {
    return "brew upgrade " + tool;
  }
  if (path.find("/scoop/apps/" + tool + "/") != std::string::npos) {
    return "scoop update " + tool;
  }
  return std::string(names::releases);
}

std::string how_to_update() {
  const auto program = current_executable();
  return how_to_update(program ? program->generic_string() : std::string());
}

} // namespace mud
