// The disk-reading wrapper, kept apart from the parser so the parser links without util.
#include "manifest/manifest.hpp"

#include "util/fs.hpp"

namespace mud {

Result<Manifest> load_manifest(const std::filesystem::path& path) {
  auto text = read_file(path);
  if (!text) return std::unexpected(text.error());
  return parse_manifest(*text, path.string());
}

} // namespace mud
