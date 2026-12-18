// The disk-reading wrapper, kept apart from resolve_package so that links without util.
#include "model/package.hpp"

#include "util/fs.hpp"
#include "util/names.hpp"

namespace mud {

Result<Package> load_package(const std::filesystem::path& project_root) {
  auto manifest = load_manifest(project_root / names::manifest);
  if (!manifest) return std::unexpected(manifest.error());
  return resolve_package(*manifest, list_files(project_root));
}

} // namespace mud
