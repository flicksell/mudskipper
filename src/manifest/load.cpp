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

EnvPath expand_env_path(std::string_view path) {
  if (!path.starts_with("$env{")) return {std::string(path), {}};
  const std::size_t close = path.find('}');
  const std::string name(path.substr(5, close - 5));
  const auto value = get_env(name);
  if (!value || value->empty()) return {{}, name};
  return {*value + std::string(path.substr(close + 1)), {}};
}

Result<std::filesystem::path> resolve_toolchain(const std::filesystem::path& project_root,
                                                std::string_view toolchain) {
  const auto [text, unset] = expand_env_path(toolchain);
  if (!unset.empty()) {
    return fail("`cmake.toolchain` names `$env{" + unset + "}`, which is not set",
                "set " + unset + " to the folder it stands for, as for a plain CMake build",
                exit_usage);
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
