#include "util/fs.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <cstdlib>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <random>
#include <string>
#include <system_error>
#include <vector>

#ifdef _WIN32
#include <chrono>
#include <thread>

#include <windows.h>

#include "util/win32.hpp"
#endif
#if defined(__APPLE__)
#include <sys/attr.h>
#include <sys/clonefile.h>
#include <sys/mount.h>
#endif
#if defined(__linux__)
#include <fcntl.h>
#include <linux/fs.h>
#include <sys/statvfs.h>
#include <sys/ioctl.h>
#endif
#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "util/names.hpp"
#include "util/signs.hpp"

namespace mud {
namespace {

// Why a file stream failed. The callers clear errno first.
std::string last_error() {
#ifdef _WIN32
  // The Microsoft C runtime does not always set errno when a stream fails.
  if (errno == 0) {
    return win32::error_text(GetLastError());
  }
#endif
  return std::generic_category().message(errno);
}

// Of Windows, for a program that is not said to know longer ones, on a system that is not either.
constexpr std::size_t longest_path = 259;
constexpr std::size_t longest_folder = 247;

} // namespace

namespace {
std::atomic<std::size_t> files_read = 0;
std::atomic<std::size_t> trees_walked = 0;
std::atomic<std::size_t> indexes_read = 0;
} // namespace

internal::Work internal::work_done() { return {files_read, trees_walked, indexes_read}; }

void internal::count_tree_walk() { ++trees_walked; }

void internal::count_index_read() { ++indexes_read; }

std::string long_path_help(const std::filesystem::path& path, std::size_t most) {
#ifdef _WIN32
  if (const std::size_t length = path.native().size(); length > most) {
    return (length >= longest_folder
                ? "the path has " + std::to_string(length) + " characters"
                : "the build folder's path has " + std::to_string(length) +
                      " characters, and the files that CMake makes in it have about 100 more") +
           ", but Windows' programs stop at 260: use a folder with a shorter path, such as one "
           "below C:\\src";
  }
#endif
  (void)path;
  (void)most;
  return {};
}

std::filesystem::path as_named(const std::filesystem::path& path) {
  std::error_code error;
  const std::filesystem::path here = std::filesystem::current_path(error);
  return error ? path : path_inside(path, here).value_or(path);
}

Result<std::string> read_file(const std::filesystem::path& path) {
  ++files_read;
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

#ifdef _WIN32
namespace {

// A virus scanner or the search indexer that has just opened a file makes what is done to it fail
// for a moment with one of these; so does a program that keeps it open, for longer.
bool is_busy(const std::error_code& error) {
  return error && error.category() == std::system_category() &&
         (error.value() == ERROR_ACCESS_DENIED || error.value() == ERROR_SHARING_VIOLATION ||
          error.value() == ERROR_LOCK_VIOLATION || error.value() == ERROR_DIR_NOT_EMPTY);
}

// Does `again`, which sets `error`, until it is not busy any more: for about a second in all.
template <class Action> void try_again_while_busy(std::error_code& error, const Action& again) {
  for (int attempt = 1; attempt <= 10 && is_busy(error); ++attempt) {
    std::this_thread::sleep_for(std::chrono::milliseconds(20 * attempt));
    error.clear();
    again();
  }
}

} // namespace
#endif

namespace {

// What to do about `error` when a program that has the file open is the reason; else empty.
std::string held_help([[maybe_unused]] const std::error_code& error) {
#ifdef _WIN32
  if (is_busy(error)) {
    return "a program has it open: end it if it is one that you built and that still runs, close "
           "the editor or the terminal that uses the folder, and try again";
  }
#endif
  return {};
}

} // namespace

Result<void> write_file(const std::filesystem::path& path, std::string_view content) {
  std::error_code error;
  if (path.has_parent_path()) {
    std::filesystem::create_directories(path.parent_path(), error);
    if (error) {
      return fail("cannot create folder " + path.parent_path().string() + ": " + os_message(error),
                  long_path_help(path.parent_path(), longest_folder));
    }
  }

  // The rename would replace a link at `path` too, but whether it does is the platform's
  // choice: the link is taken away first, so that no platform writes through it.
  if (std::filesystem::is_symlink(std::filesystem::symlink_status(path, error))) {
    std::filesystem::remove(path, error);
    if (error) {
      return fail("cannot replace the symbolic link " + path.string() + ": " + os_message(error));
    }
  }
  error.clear();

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
    return fail("cannot write " + path.string() + ": " + reason,
                long_path_help(temporary, longest_path));
  }

  rename_path(temporary, path, error);
  if (error) {
    const std::string reason = os_message(error);
    const std::string help = is_read_only(path) ? "the file is read-only: allow writing to it, and try again"
                                                : held_help(error);
    std::filesystem::remove(temporary, error);
    return fail("cannot write " + path.string() + ": " + reason, help);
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

Result<void> check_no_links(const std::filesystem::path& root,
                            const std::filesystem::path& relative, PathKind kind) {
  std::filesystem::path path = root;
  std::filesystem::path shown;
  for (auto part = relative.begin(); part != relative.end(); ++part) {
    path /= *part;
    shown /= *part;
    std::error_code error;
    const std::filesystem::file_status status = std::filesystem::symlink_status(path, error);
    if (status.type() == std::filesystem::file_type::not_found) {
      return {};
    }
    if (error) {
      return fail("cannot read " + path.string() + ": " + os_message(error));
    }
    const std::string name = "`" + shown.generic_string() + "` in " + root.string();
    if (std::filesystem::is_symlink(status)) {
      const std::filesystem::path target = std::filesystem::read_symlink(path, error);
      return fail(name + " is a symbolic link" + (error ? "" : " to " + target.string()) + ": " +
                      std::string(names::tool) + " does not write or delete through links there",
                  "remove the link; what it points at is not touched");
    }
#ifdef _MSC_VER
    if (status.type() == std::filesystem::file_type::junction) {
      return fail(name + " is a junction: " + std::string(names::tool) +
                      " does not write or delete through links there",
                  "remove the junction; what it points at is not touched");
    }
#endif
    const bool last = std::next(part) == relative.end();
    if (last && kind == PathKind::file) {
      if (!std::filesystem::is_regular_file(status)) {
        return fail(name + " is not a file", "remove it");
      }
    } else if (!std::filesystem::is_directory(status)) {
      return fail(name + " is not a folder", "remove it");
    }
  }
  return {};
}

namespace {

using PathText = std::basic_string_view<std::filesystem::path::value_type>;

bool is_separator(std::filesystem::path::value_type c) {
#ifdef _WIN32
  return c == L'/' || c == L'\\';
#else
  return c == '/';
#endif
}

// Whether `text` is normal: no part of it is empty, `.` or `..`. Most paths are, and is_inside() is
// asked for each file of a build: seeing it costs little, lexically_normal() twenty times as much.
bool is_normal(PathText text) {
  for (std::size_t start = 0;;) {
    std::size_t end = start;
    while (end < text.size() && !is_separator(text[end])) {
      ++end;
    }
    const PathText part = text.substr(start, end - start);
    if (part.empty() ? start != 0 && end != text.size()
                     : part[0] == '.' && (part.size() == 1 || (part.size() == 2 && part[1] == '.'))) {
      return false;
    }
    if (end == text.size()) {
      return true;
    }
    start = end + 1;
  }
}

// What `path` has after `folder`, without a separator around it; nothing when it is not inside.
// `normal` holds the text when `path` itself does not have it.
std::optional<PathText> rest_inside(const std::filesystem::path& path,
                                    const std::filesystem::path& folder,
                                    std::filesystem::path& normal) {
  if (path.empty() || folder.empty()) {
    return std::nullopt;
  }
  PathText whole = path.native();
  if (!is_normal(whole)) {
    normal = path.lexically_normal();
    whole = normal.native();
  }
  std::filesystem::path normal_folder;
  PathText root = folder.native();
  if (!is_normal(root)) {
    normal_folder = folder.lexically_normal();
    root = normal_folder.native();
  }
  const auto trim = [](PathText& text) {
    while (!text.empty() && is_separator(text.back())) {
      text.remove_suffix(1);
    }
  };
  trim(root); // of `/` nothing is left: what starts with a separator is inside
  if (root.size() == 1 && root[0] == '.') {
    if (path.has_root_path()) {
      return std::nullopt;
    }
  } else {
    const auto same = [](auto a, auto b) {
#ifdef _WIN32
      const auto small = [](wchar_t c) {
        return c == L'/' ? L'\\' : c >= L'A' && c <= L'Z' ? static_cast<wchar_t>(c - L'A' + L'a') : c;
      };
      return small(a) == small(b);
#else
      return a == b;
#endif
    };
    if (whole.size() < root.size() || !std::equal(root.begin(), root.end(), whole.begin(), same) ||
        (whole.size() > root.size() && !is_separator(whole[root.size()]))) {
      return std::nullopt;
    }
    whole.remove_prefix(std::min(root.size() + 1, whole.size()));
  }
  trim(whole);
  if (whole.size() >= 2 && whole[0] == '.' && whole[1] == '.' &&
      (whole.size() == 2 || is_separator(whole[2]))) {
    return std::nullopt;
  }
  return whole;
}

} // namespace

std::optional<std::filesystem::path> path_inside(const std::filesystem::path& path,
                                                 const std::filesystem::path& folder) {
  std::filesystem::path normal;
  const auto rest = rest_inside(path, folder, normal);
  if (!rest) {
    return std::nullopt;
  }
  return rest->empty() ? std::filesystem::path(".") : std::filesystem::path(*rest).make_preferred();
}

bool is_inside(const std::filesystem::path& path, const std::filesystem::path& folder) {
  std::filesystem::path normal;
  return rest_inside(path, folder, normal).has_value();
}

bool resolves_inside(const std::filesystem::path& path, const std::filesystem::path& folder) {
  std::error_code error;
  const std::filesystem::path resolved = std::filesystem::weakly_canonical(path, error);
  if (error) {
    return false;
  }
  const std::filesystem::path base = std::filesystem::weakly_canonical(folder, error);
  if (error) {
    return false;
  }
  return is_inside(resolved, base);
}

std::filesystem::path case_on_disk(const std::filesystem::path& path) {
#ifdef _WIN32
  std::wstring root = path.root_name().native();
  if (root.size() == 2 && root[1] == L':' && root[0] >= L'a' && root[0] <= L'z') {
    root[0] = static_cast<wchar_t>(root[0] - L'a' + L'A');
  }
  std::filesystem::path real = root + path.root_directory().native();
  for (const std::filesystem::path& part : path.relative_path()) {
    const std::filesystem::path given = real / part;
    std::wstring name = part.native();
    WIN32_FIND_DATAW found;
    // `*` and `?` are in no name, but would find another one here.
    if (name.find_first_of(L"*?") == std::wstring::npos) {
      if (const HANDLE handle = FindFirstFileW(given.c_str(), &found);
          handle != INVALID_HANDLE_VALUE) {
        FindClose(handle);
        // Not so for `.`, `..` and a short name, which find a name of another kind.
        if (CompareStringOrdinal(name.c_str(), -1, found.cFileName, -1, TRUE) == CSTR_EQUAL) {
          name = found.cFileName;
        }
      }
    }
    real /= name;
  }
  return real;
#else
  return path;
#endif
}

#ifdef __APPLE__
namespace {

// Whether macOS keeps the attributes of a file in `folder`, or where it will be, in a second file
// beside it, as on exFAT. It gives a file such attributes by itself, but not to every program's.
bool writes_companions(std::filesystem::path folder) {
  std::error_code error;
  while (!std::filesystem::exists(folder, error) && folder.has_relative_path()) {
    folder = folder.parent_path();
  }
  struct statfs disk {};
  if (::statfs(folder.c_str(), &disk) != 0 || std::string_view(disk.f_fstypename) == "apfs" ||
      std::string_view(disk.f_fstypename) == "hfs") {
    return false;
  }
  const std::string name = "mud-probe-" + std::to_string(::getpid());
  if (!write_file(folder / name, "")) {
    return false;
  }
  const bool written = std::filesystem::exists(folder / ("._" + name), error);
  std::filesystem::remove(folder / name, error);
  return written;
}

} // namespace
#endif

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
#ifdef _WIN32
    constexpr bool windows = true;
#else
    constexpr bool windows = false;
#endif
    const std::string wrong = internal::unexpanded(*home, windows);
    if (!wrong.empty()) {
      return fail(std::string(names::env_home) + " is set to `" + *home + "`, " + wrong,
                  "set it to the whole path of the folder, without quotes");
    }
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
    return fail("cannot resolve the per-user folder " + folder.string() + ": " + os_message(error));
  }
  std::filesystem::path resolved = std::filesystem::weakly_canonical(absolute, error);
  if (error) {
    return fail("cannot resolve the per-user folder " + folder.string() + ": " + os_message(error));
  }
  std::filesystem::path normal = resolved.lexically_normal();
  while (normal.has_relative_path() && !normal.parent_path().empty() &&
         (normal.filename().empty() || normal.filename() == ".")) {
    normal = normal.parent_path(); // "/a/b/" or "/a/b/." -> "/a/b"
  }
#ifdef _WIN32
  if (on_share(normal)) {
    // A drive letter of a share is a link that must stay one.
    normal = absolute.lexically_normal();
    if (on_share(normal)) {
      return fail("the per-user folder is on a network share: " + normal.string() +
                      ", where Windows' cmd.exe, which runs steps of a build, cannot work",
                  "set " + std::string(names::env_home) + " to a folder of this machine");
    }
  }
#endif
#ifdef __APPLE__
  if (static const bool companions = writes_companions(normal); companions) {
    return fail(std::string(names::tool) + " cannot keep its files in " + normal.string() +
                    ": macOS writes a file of its own (`._<name>`) beside each file on that disk, "
                    "and CMake reads those too",
                "set " + std::string(names::env_home) +
                    " to a folder on a disk with the format APFS; a project may stay where it is");
  }
#endif
  return normal;
}

bool on_share(const std::filesystem::path& path) {
  std::string text = path.string(); // as written: generic_string() may make one slash of two
  std::ranges::replace(text, '\\', '/');
  return text.size() > 2 && text.starts_with("//") && text[2] != '?' && text[2] != '.';
}

std::string internal::unexpanded(std::string_view value, bool windows) {
  if (value.find('"') != std::string_view::npos) {
    return "with quotes that are part of the value";
  }
  if (value == "~" || value.starts_with("~/") || value.starts_with("~\\")) {
    return "where nothing has put your home folder in place of the `~`";
  }
  const std::size_t first = value.find('%');
  if (windows && first != std::string_view::npos &&
      value.find('%', first + 1) != std::string_view::npos) {
    return "where nothing has put the value of a variable in place of its name";
  }
  return {};
}

std::optional<std::filesystem::path> internal::find_project_root(
    const std::filesystem::path& start, const std::string& user,
    const std::function<std::optional<std::string>(const std::filesystem::path&)>& owner,
    std::filesystem::path* refused, const WantedFolder& wanted) {
  std::error_code error;
  std::filesystem::path folder = std::filesystem::absolute(start, error).lexically_normal();
  if (!folder.has_filename() && folder.has_relative_path()) {
    folder = folder.parent_path(); // "/a/b/" -> "/a/b"
  }
  // The user who runs mud and the owner of the folder it was started in differ in a container
  // that runs as root on a folder of the host, and under sudo.
  std::optional<std::string> started_in;
  const auto trusted = [&](const std::filesystem::path& path) {
    const auto id = owner(path);
    return !id || *id == user || id == started_in;
  };
  for (bool above = false;;) {
    const std::filesystem::path manifest = folder / names::manifest;
    const bool found = std::filesystem::is_regular_file(manifest, error);
    if (above && (!trusted(folder) || (found && !trusted(manifest)))) {
      if (found && refused != nullptr) {
        *refused = manifest;
      }
      return std::nullopt;
    }
    if (found && (!wanted || wanted(folder))) {
      return folder;
    }
    if (!above) {
      started_in = owner(folder);
      above = started_in.has_value(); // the first folder that exists is where the walk starts
    }
    std::filesystem::path parent = folder.parent_path();
    if (parent == folder) {
      return std::nullopt;
    }
    folder = std::move(parent);
  }
}

std::optional<std::filesystem::path> find_project_root(const std::filesystem::path& start,
                                                       std::filesystem::path* refused,
                                                       const WantedFolder& wanted) {
#ifdef _WIN32
  const std::string user = win32::current_user();
  const auto owner = [&](const std::filesystem::path& path) { return win32::owner_of(path, user); };
#else
  const std::string user = std::to_string(::geteuid());
  const auto owner = [](const std::filesystem::path& path) -> std::optional<std::string> {
    struct stat info {}; // of a link itself
    if (::lstat(path.c_str(), &info) != 0) {
      return std::nullopt;
    }
    return std::to_string(info.st_uid);
  };
#endif
  return internal::find_project_root(start, user, owner, refused, wanted);
}

namespace {

// The files below `folder`, which is `root` or below it, into `files`, and the links to folders
// found there, which are not followed, into `links`. Folders that `skip` answers true for are
// passed over with what is in them.
void list_tree(const std::filesystem::path& root, const std::filesystem::path& folder,
               const std::function<bool(const std::filesystem::path&)>& skip,
               std::vector<std::string>& files, std::vector<std::filesystem::path>& links) {
  std::error_code error;
  std::error_code ignored; // a dangling link is simply not a regular file
  std::filesystem::recursive_directory_iterator it(
      folder, std::filesystem::directory_options::skip_permission_denied, error);
  const std::filesystem::recursive_directory_iterator end;
  for (; !error && it != end; it.increment(error)) {
    if (it->is_regular_file(ignored)) {
      if (!it->path().filename().string().starts_with('.')) {
        files.push_back(generic_relative(it->path(), root));
      }
    } else if (it->is_directory(ignored)) {
      if (it->path().filename().string().starts_with('.')) {
        it.disable_recursion_pending();
      } else if (it->symlink_status(ignored).type() != std::filesystem::file_type::directory) {
        links.push_back(it->path());
      } else if (skip && skip(it->path())) {
        it.disable_recursion_pending();
      }
    }
  }
}

} // namespace

std::vector<std::string> list_files(const std::filesystem::path& root,
                                    const std::set<std::string>& linked) {
  std::vector<std::string> files;
  std::vector<std::filesystem::path> links;
  list_tree(root, root, {}, files, links);

  std::sort(links.begin(), links.end());
  std::error_code error;
  const std::filesystem::path real_root = std::filesystem::canonical(root, error);
  for (const std::string& top : linked) {
    std::vector<std::filesystem::path> pending;
    std::ranges::copy_if(links, std::back_inserter(pending), [&](const auto& link) {
      return is_inside(link, root / top);
    });
    // The real folders whose files are listed below `top`, but for the hidden ones in them.
    std::vector<std::filesystem::path> listed = {real_root / top};
    const auto is_listed = [&](const std::filesystem::path& real) {
      return std::ranges::any_of(listed, [&](const std::filesystem::path& folder) {
        const auto below = path_inside(real, folder);
        if (!below) return false;
        return *below == "." ||
               std::none_of(below->begin(), below->end(), [](const std::filesystem::path& part) {
                 return part.string().starts_with('.');
               });
      });
    };
    for (std::size_t i = 0; i < pending.size(); ++i) { // links found on the way are added
      const std::filesystem::path link = pending[i];
      const std::filesystem::path real = std::filesystem::canonical(link, error);
      if (error || is_inside(real_root, real) || is_listed(real)) continue;
      std::vector<std::filesystem::path> found;
      list_tree(root, link,
                [&](const std::filesystem::path& folder) {
                  return is_listed((real / folder.lexically_relative(link)).lexically_normal());
                },
                files, found);
      listed.push_back(real);
      std::sort(found.begin(), found.end());
      pending.insert(pending.end(), found.begin(), found.end());
    }
  }
  std::sort(files.begin(), files.end());
  return files;
}

std::string generic_relative(const std::filesystem::path& path, const std::filesystem::path& base) {
  return path.lexically_proximate(base).generic_string();
}

std::optional<std::string> get_env(std::string_view name) {
#ifdef _WIN32
  // The wide call: the narrow environment is in the system's code page, not UTF-8.
  const std::wstring wide_name = win32::wide(name);
  std::wstring value(64, L'\0');
  for (;;) {
    SetLastError(ERROR_SUCCESS);
    const DWORD length =
        GetEnvironmentVariableW(wide_name.c_str(), value.data(), static_cast<DWORD>(value.size()));
    if (length == 0) {
      if (GetLastError() == ERROR_ENVVAR_NOT_FOUND) {
        return std::nullopt;
      }
      return std::string(); // set and empty
    }
    if (length < value.size()) {
      value.resize(length);
      return win32::utf8(value);
    }
    value.resize(length); // the size needed, with the terminating zero
  }
#else
  const char* value = std::getenv(std::string(name).c_str());
  if (value == nullptr) {
    return std::nullopt;
  }
  return std::string(value);
#endif
}

void rename_path(const std::filesystem::path& from, const std::filesystem::path& to,
                 std::error_code& error) {
  std::filesystem::rename(from, to, error);
#ifdef _WIN32
  try_again_while_busy(error, [&] { std::filesystem::rename(from, to, error); });
#endif
}

std::string os_message(const std::error_code& error) {
#ifdef _WIN32
  if (error.category() == std::system_category()) {
    return win32::error_text(static_cast<unsigned long>(error.value()));
  }
#endif
  return error.message();
}

namespace {

constexpr std::filesystem::perms write_bits = std::filesystem::perms::owner_write |
                                              std::filesystem::perms::group_write |
                                              std::filesystem::perms::others_write;

} // namespace

void copy_one_file(const std::filesystem::path& from, const std::filesystem::path& to,
                   std::error_code& error) {
#if defined(__APPLE__)
  if (::clonefile(from.c_str(), to.c_str(), CLONE_NOOWNERCOPY) == 0) {
    error.clear();
    return;
  }
#elif defined(__linux__)
  const int in = ::open(from.c_str(), O_RDONLY | O_CLOEXEC);
  if (in >= 0) {
    const int out = ::open(to.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (out >= 0) {
      const bool cloned = ::ioctl(out, FICLONE, in) == 0;
      ::close(out);
      ::close(in);
      if (cloned) {
        // The mode, as copy_file gives it.
        std::filesystem::permissions(to, std::filesystem::status(from, error).permissions(),
                                     error);
        return;
      }
      std::filesystem::remove(to, error);
    } else {
      ::close(in);
    }
  }
#endif
  error.clear();
  std::filesystem::copy_file(from, to, error);
}

namespace {

// Gives the owner write permission on `root` and everything under it but links.
Result<void> make_writable(const std::filesystem::path& root) {
  namespace fs = std::filesystem;
  std::error_code error;
  fs::permissions(root, fs::perms::owner_write, fs::perm_options::add, error);
  for (fs::recursive_directory_iterator it(root, error), end; !error && it != end;
       it.increment(error)) {
    std::error_code status_error;
    if (it->is_symlink(status_error)) {
      continue;
    }
    fs::permissions(it->path(), fs::perms::owner_write, fs::perm_options::add, error);
  }
  if (error) {
    return fail("cannot make " + root.string() + " writable: " + os_message(error));
  }
  return {};
}

} // namespace

Result<void> make_read_only(const std::filesystem::path& root) {
  namespace fs = std::filesystem;
  std::error_code error;
  for (fs::recursive_directory_iterator it(root, error), end; !error && it != end;
       it.increment(error)) {
    std::error_code status_error;
    if (it->is_symlink(status_error)) {
      continue;
    }
    fs::permissions(it->path(), write_bits, fs::perm_options::remove, error);
  }
  if (!error) {
    fs::permissions(root, write_bits, fs::perm_options::remove, error);
  }
  if (error) {
    return fail("cannot make " + root.string() + " read-only: " + os_message(error));
  }
  return {};
}

bool is_read_only(const std::filesystem::path& path) {
  std::error_code error;
  const std::filesystem::file_status status = std::filesystem::status(path, error);
  return !error && std::filesystem::exists(status) &&
         (status.permissions() & std::filesystem::perms::owner_write) ==
             std::filesystem::perms::none;
}

bool read_only_binds() {
#ifdef _WIN32
  return true;
#else
  return ::geteuid() != 0;
#endif
}

Result<void> copy_tree(const std::filesystem::path& from, const std::filesystem::path& to) {
  namespace fs = std::filesystem;
  std::error_code error;
  fs::create_directories(to.parent_path(), error);
  if (error) {
    return fail("cannot create " + to.parent_path().string() + ": " + os_message(error));
  }
#if defined(__APPLE__)
  // One call clones the whole tree on APFS; it keeps the modes, so the copy is made writable.
  if (::clonefile(from.c_str(), to.c_str(), CLONE_NOFOLLOW | CLONE_NOOWNERCOPY) == 0) {
    return make_writable(to);
  }
#endif
  fs::create_directory(to, error);
  if (error) {
    return fail("cannot create " + to.string() + ": " + os_message(error));
  }
  for (fs::recursive_directory_iterator it(from, error), end; !error && it != end;
       it.increment(error)) {
    const fs::path target = to / it->path().lexically_relative(from);
    std::error_code status_error;
    const fs::file_status status = it->symlink_status(status_error);
    if (fs::is_symlink(status)) {
      fs::copy_symlink(it->path(), target, error);
    } else if (fs::is_directory(status)) {
      fs::create_directory(target, error);
    } else {
      copy_one_file(it->path(), target, error);
      // A file copied after the file made from it would be newer than that one, and `make`
      // would make it again (autotools would run aclocal, which is often not installed), so
      // a copy gets its original's time, as clonefile gives it.
      if (!error) {
        const fs::file_time_type time = fs::last_write_time(it->path(), error);
        if (!error) {
          fs::last_write_time(target, time, error);
        }
      }
    }
    if (error) {
      return fail("cannot copy " + it->path().string() + " to " + target.string() + ": " +
                  os_message(error));
    }
  }
  if (error) {
    return fail("cannot copy " + from.string() + ": " + os_message(error));
  }
  // A copied file keeps the source's read-only permission.
  return make_writable(to);
}

std::error_code remove_tree(const std::filesystem::path& path, std::filesystem::path* kept) {
  namespace fs = std::filesystem;
  std::error_code error;
  fs::remove_all(path, error);
  if (!error) {
    return {};
  }
  // Deleting an entry needs write permission on its folder (and on Windows on the file itself);
  // listing a folder needs read and search permission on it.
  const auto allow = [](const fs::path& item, const fs::file_status& status) {
    std::error_code ignored;
    if (fs::is_directory(status)) {
      fs::permissions(item, fs::perms::owner_all, fs::perm_options::add, ignored);
    } else if (fs::is_regular_file(status)) { // never a link, nor a Windows junction
      fs::permissions(item, fs::perms::owner_write, fs::perm_options::add, ignored);
    }
  };
  std::error_code status_error;
  allow(path, fs::symlink_status(path, status_error));
  // Each folder is opened only after `allow` has run on it.
  std::error_code walk_error;
  for (fs::recursive_directory_iterator it(path, walk_error), end; !walk_error && it != end;
       it.increment(walk_error)) {
    allow(it->path(), it->symlink_status(status_error));
  }
  error.clear();
  fs::remove_all(path, error);
#ifdef _WIN32
  try_again_while_busy(error, [&] { fs::remove_all(path, error); });
  if (error && kept != nullptr) {
    *kept = path;
    // The rest goes, so that what stays is what cannot.
    std::error_code ignored;
    std::vector<fs::path> files;
    for (fs::recursive_directory_iterator it(path, ignored), end; !ignored && it != end;
         it.increment(ignored)) {
      if (it->symlink_status(status_error).type() != fs::file_type::directory) {
        files.push_back(it->path());
      }
    }
    bool found = false;
    for (const fs::path& file : files) {
      std::error_code failed;
      fs::remove(file, failed);
      if (failed && !found) {
        found = true;
        *kept = file;
        error = failed;
      }
    }
  }
#else
  if (error && kept != nullptr) {
    *kept = path;
  }
#endif
  return error;
}

bool disk_full(std::string_view output) {
  return signs::says(output, signs::disk_full);
}

std::string disk_help(std::string_view reason) {
  if (disk_full(reason)) {
    return "the disk is full: free some space and try again";
  }
  const auto home = home_dir();
  // The system's refusals, and what mud says when it cannot make or write a file at all: a home
  // under something that is not a folder is refused in other words.
  constexpr std::string_view other_refusals[] = {"Operation not permitted", "cannot create",
                                                 "cannot write", "cannot open lock file"};
  const bool denied = signs::says(reason, signs::no_permission);
  const bool refused = denied || signs::says(reason, other_refusals);
  // `/home/ann/.mud` and what is in it, not `/home/ann/.mudx`.
  const auto names = [&](const std::string& folder) {
    for (std::size_t at = reason.find(folder); at != std::string_view::npos;
         at = reason.find(folder, at + 1)) {
      const std::size_t end = at + folder.size();
      if (end == reason.size() || std::string_view("/\\:`'\" ").find(reason[end]) !=
                                      std::string_view::npos) {
        return true;
      }
    }
    return false;
  };
  if (!home || !refused || !names(home->string())) {
    // The project's own, which may not be there yet.
    const std::string own = "/" + std::string(names::project_dir);
    const auto has = [&](std::string_view sign) { return reason.find(sign) != std::string_view::npos; };
    // Below it, what cannot be written for its rights: a part that a mud with sudo made. Not a
    // program there that cannot be run.
    const bool below = has(own + "/") && denied &&
                       (has("cannot write ") || has("cannot create ") || has("cannot remove "));
    return refused && (below || reason.find(own + "/lock: ") != std::string_view::npos ||
                       reason.find(own + ": ") != std::string_view::npos)
               ? std::string(names::tool) + " builds in " + std::string(names::project_dir) +
                     "/ in the project's folder: make that folder and what is in it writable for "
                     "you, or build a copy of the project"
               : std::string();
  }
  return std::string(names::tool) + " keeps its files in " + home->string() +
         ": make that folder and what is in it writable for you, or set " +
         std::string(names::env_home) + " to another folder";
}

bool lets_no_program_run([[maybe_unused]] const std::filesystem::path& folder) {
#ifdef __linux__
  struct statvfs disk {};
  return ::statvfs(folder.c_str(), &disk) == 0 && (disk.f_flag & ST_NOEXEC) != 0;
#else
  return false;
#endif
}

Result<std::string> file_list(const std::filesystem::path& root) {
  namespace fs = std::filesystem;
  std::vector<std::string> lines;
  std::error_code error;
  for (fs::recursive_directory_iterator it(root, error), end; !error && it != end;
       it.increment(error)) {
    const fs::file_status status = it->symlink_status(error);
    if (error) {
      break;
    }
    const std::string name = generic_relative(it->path(), root);
    if (fs::is_directory(status) || name.find('\n') != std::string::npos) {
      continue;
    }
    std::string size = "-";
    if (fs::is_regular_file(status)) {
      size = std::to_string(it->file_size(error));
      if (error) {
        break;
      }
    }
    lines.push_back(size + '\t' + name + '\n');
  }
  if (error) {
    return fail("cannot read " + root.string() + ": " + os_message(error));
  }
  std::sort(lines.begin(), lines.end(), [](const std::string& a, const std::string& b) {
    return std::string_view(a).substr(a.find('\t')) < std::string_view(b).substr(b.find('\t'));
  });
  std::string list;
  for (const std::string& line : lines) {
    list += line;
  }
  return list;
}

std::string damaged_file(const std::filesystem::path& root, std::string_view list) {
  namespace fs = std::filesystem;
  while (!list.empty()) {
    const std::string_view line = list.substr(0, list.find('\n'));
    list.remove_prefix(std::min(line.size() + 1, list.size()));
    const std::size_t tab = line.find('\t');
    if (tab == std::string_view::npos) {
      continue;
    }
    const std::string name(line.substr(tab + 1));
    const fs::path path = root / fs::path(name);
    std::error_code error;
    const fs::file_status status = fs::symlink_status(path, error);
    if (!fs::exists(status) ||
        (fs::is_regular_file(status) && line.substr(0, tab) != "-" &&
         std::to_string(fs::file_size(path, error)) != line.substr(0, tab))) {
      return name;
    }
  }
  return {};
}

Result<void> remove_folder(const std::filesystem::path& path) {
  std::filesystem::path kept;
  const std::error_code error = remove_tree(path, &kept);
  if (!error) {
    return {};
  }
  return fail("cannot remove " + kept.string() + ": " + os_message(error), held_help(error));
}

Result<void> check_not_held([[maybe_unused]] const std::filesystem::path& path) {
#ifdef _WIN32
  std::error_code error;
  const auto open = [&] {
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE | DELETE,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
      error = std::error_code(static_cast<int>(GetLastError()), std::system_category());
    } else {
      CloseHandle(file);
    }
  };
  open();
  try_again_while_busy(error, open);
  if (error.value() == ERROR_SHARING_VIOLATION || error.value() == ERROR_LOCK_VIOLATION) {
    return fail("cannot write " + path.string() + ": " + os_message(error), held_help(error));
  }
#endif
  return {};
}

} // namespace mud
