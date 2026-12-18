#include "util/fs.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdlib>
#include <fstream>
#include <random>
#include <system_error>

#include "util/names.hpp"

namespace mud {
namespace {

std::string last_error() { return std::generic_category().message(errno); }

} // namespace

Result<std::string> read_file(const std::filesystem::path& path) {
  std::error_code ignored;
  if (std::filesystem::is_directory(path, ignored)) {
    return fail("cannot read " + path.string() + ": it is a folder");
  }
  errno = 0;
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    return fail("cannot read " + path.string() + ": " + last_error());
  }
  std::string content;
  std::array<char, 65536> buffer;
  while (in.read(buffer.data(), static_cast<std::streamsize>(buffer.size())) || in.gcount() > 0) {
    content.append(buffer.data(), static_cast<std::size_t>(in.gcount()));
  }
  if (in.bad()) {
    return fail("cannot read " + path.string() + ": read error");
  }
  return content;
}

Result<void> write_file(const std::filesystem::path& path, std::string_view content) {
  std::error_code error;
  if (path.has_parent_path()) {
    std::filesystem::create_directories(path.parent_path(), error);
    if (error) {
      return fail("cannot create folder " + path.parent_path().string() + ": " + error.message());
    }
  }

  // The temporary file is in the same folder so that the rename cannot cross file systems.
  std::filesystem::path temporary = path;
  temporary += ".tmp" + std::to_string(std::random_device{}());

  errno = 0;
  std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
  out.write(content.data(), static_cast<std::streamsize>(content.size()));
  out.close();
  if (!out) {
    const std::string reason = last_error();
    std::filesystem::remove(temporary, error);
    return fail("cannot write " + path.string() + ": " + reason);
  }

  std::filesystem::rename(temporary, path, error);
  if (error) {
    const std::string reason = error.message();
    std::filesystem::remove(temporary, error);
    return fail("cannot write " + path.string() + ": " + reason);
  }
  return {};
}

Result<bool> write_file_if_changed(const std::filesystem::path& path, std::string_view content) {
  if (auto existing = read_file(path); existing && *existing == content) {
    return false;
  }
  if (auto written = write_file(path, content); !written) {
    return std::unexpected(written.error());
  }
  return true;
}

Result<std::filesystem::path> home_dir() {
#ifdef _WIN32
  const std::string_view parent_variable = "LOCALAPPDATA";
  const std::string_view folder_name = names::home_dir_windows;
#else
  const std::string_view parent_variable = "HOME";
  const std::string_view folder_name = names::home_dir;
#endif
  std::filesystem::path folder;
  if (auto home = get_env(names::env_home); home && !home->empty()) {
    folder = *home;
  } else if (auto parent = get_env(parent_variable); parent && !parent->empty()) {
    folder = std::filesystem::path(*parent) / folder_name;
  } else {
    return fail("cannot find the per-user folder: " + std::string(parent_variable) + " is not set",
                "set " + std::string(names::env_home) + " to the folder " +
                    std::string(names::tool) + " should keep its files in");
  }
  std::error_code error;
  std::filesystem::path absolute = std::filesystem::absolute(folder, error);
  if (error) {
    return fail("cannot resolve the per-user folder " + folder.string() + ": " + error.message());
  }
  std::filesystem::path resolved = std::filesystem::weakly_canonical(absolute, error);
  if (error) {
    return fail("cannot resolve the per-user folder " + folder.string() + ": " + error.message());
  }
  std::filesystem::path normal = resolved.lexically_normal();
  while (normal.has_relative_path() && !normal.parent_path().empty() &&
         (normal.filename().empty() || normal.filename() == ".")) {
    normal = normal.parent_path(); // "/a/b/" or "/a/b/." -> "/a/b"
  }
  return normal;
}

std::optional<std::filesystem::path> find_project_root(const std::filesystem::path& start) {
  std::error_code error;
  std::filesystem::path folder = std::filesystem::absolute(start, error).lexically_normal();
  if (!folder.has_filename() && folder.has_relative_path()) {
    folder = folder.parent_path(); // "/a/b/" -> "/a/b"
  }
  for (;;) {
    if (std::filesystem::is_regular_file(folder / names::manifest, error)) {
      return folder;
    }
    std::filesystem::path parent = folder.parent_path();
    if (parent == folder) {
      return std::nullopt;
    }
    folder = std::move(parent);
  }
}

std::vector<std::string> list_files(const std::filesystem::path& root) {
  std::vector<std::string> files;
  std::error_code error;
  std::error_code ignored; // a dangling link is simply not a regular file
  std::filesystem::recursive_directory_iterator it(
      root, std::filesystem::directory_options::skip_permission_denied, error);
  const std::filesystem::recursive_directory_iterator end;
  for (; !error && it != end; it.increment(error)) {
    if (it->path().filename().string().starts_with('.')) {
      if (it->is_directory(ignored)) {
        it.disable_recursion_pending();
      }
      continue;
    }
    if (it->is_regular_file(ignored)) {
      files.push_back(generic_relative(it->path(), root));
    }
  }
  std::sort(files.begin(), files.end());
  return files;
}

std::string generic_relative(const std::filesystem::path& path, const std::filesystem::path& base) {
  return path.lexically_proximate(base).generic_string();
}

std::optional<std::string> get_env(std::string_view name) {
  const char* value = std::getenv(std::string(name).c_str());
  if (value == nullptr) {
    return std::nullopt;
  }
  return std::string(value);
}

} // namespace mud
