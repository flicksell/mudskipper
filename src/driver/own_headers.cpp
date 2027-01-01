#include "driver/own_headers.hpp"

#include <system_error>

#include "util/names.hpp"

namespace mud {

std::string own_header_help(const std::vector<MissingFile>& missing,
                            const std::vector<std::filesystem::path>& folders) {
  for (const MissingFile& file : missing) {
    if (file.library) continue;
    for (const std::filesystem::path& folder : folders) {
      std::error_code error;
      if (!std::filesystem::is_regular_file(folder / "src" / file.name, error)) continue;
      return "`" + file.name + "` is in src/, where `#include <...>` does not look: write `#include \"" +
             file.name + "\"`, or add `private-include = [\"src\"]` to [lib] and `include = [\"src\"]` to "
             "each [[bin]] and [[test]] in " + std::string(names::manifest);
    }
  }
  return {};
}

} // namespace mud
