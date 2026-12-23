// The disk-reading wrapper, kept apart from resolve_package so that links without util.
#include "model/package.hpp"

#include <system_error>

#include "util/fs.hpp"
#include "util/names.hpp"

namespace mud {

Result<Package> load_package(const std::filesystem::path& project_root) {
  std::error_code error;
  if (!std::filesystem::exists(project_root / names::manifest, error) &&
      std::filesystem::is_regular_file(project_root / "CMakeLists.txt", error)) {
    Package package;
    package.manifest.name = project_root.filename().string();
    package.manifest.root = "CMakeLists.txt";
    package.manifest.from_machine = {"*"};
    return package;
  }
  auto manifest = load_manifest(project_root / names::manifest);
  if (!manifest) return std::unexpected(manifest.error());
  return resolve_package(*manifest, list_files(project_root));
}

} // namespace mud
