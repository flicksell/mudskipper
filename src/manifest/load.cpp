// The disk-reading wrapper, kept apart from the parser so the parser links without util.
#include "manifest/manifest.hpp"

#include <system_error>

#include "util/fs.hpp"

namespace mud {

Result<Manifest> load_manifest(const std::filesystem::path& path) {
  auto text = read_file(path);
  if (!text) return std::unexpected(text.error());
  return parse_manifest(*text, as_named(path).string());
}

std::filesystem::path as_named(const std::filesystem::path& path) {
  std::error_code error;
  const std::filesystem::path here = std::filesystem::current_path(error);
  const std::filesystem::path relative = error ? std::filesystem::path() : path.lexically_relative(here);
  const bool below = !relative.empty() && *relative.begin() != "..";
  return below ? relative : path;
}

Result<std::filesystem::path> resolve_toolchain(const std::filesystem::path& project_root,
                                                std::string_view toolchain) {
  std::string text(toolchain);
  if (text.starts_with("$env{")) {
    const std::size_t close = text.find('}');
    const std::string name = text.substr(5, close - 5);
    const auto value = get_env(name);
    if (!value || value->empty()) {
      return fail("`cmake.toolchain` names `$env{" + name + "}`, which is not set",
                  "set " + name + " to the folder it stands for, as for a plain CMake build",
                  exit_usage);
    }
    text = *value + text.substr(close + 1);
  }
  std::filesystem::path path(text);
  if (path.is_relative()) {
    path = project_root / path;
  }
  path = path.lexically_normal();
  std::error_code error;
  if (!std::filesystem::is_regular_file(path, error)) {
    return fail("the file named by `cmake.toolchain` does not exist: `" + path.generic_string() +
                    "`",
                "", exit_usage);
  }
  return path;
}

} // namespace mud
