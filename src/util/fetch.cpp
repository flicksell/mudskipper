#include "util/fetch.hpp"

#include <algorithm>
#include <random>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "miniz/miniz.h"
#include "util/fs.hpp"
#include "util/process.hpp"

namespace mud {
namespace {

namespace fs = std::filesystem;

// The first non-empty line of what a tool wrote to stderr, without a trailing full stop: its
// reason for failing. Later lines are consequences or boilerplate ("Error exit delayed from
// previous errors.").
std::string first_line(std::string_view text, int exit_code) {
  while (!text.empty()) {
    std::string_view line = text.substr(0, text.find('\n'));
    text.remove_prefix(std::min(line.size() + 1, text.size()));
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '.')) {
      line.remove_suffix(1);
    }
    if (!line.empty()) {
      return std::string(line);
    }
  }
  return "exit code " + std::to_string(exit_code);
}

// True for an archive entry name that would be written outside the folder being unpacked into.
// Read byte by byte, never as a std::filesystem::path: on Windows that conversion throws for a
// name that is not valid UTF-8, and Windows' tar lists names in the system's code page.
bool escapes(std::string_view entry_name) {
#ifdef _WIN32
  const auto is_separator = [](char c) { return c == '/' || c == '\\'; };
  if (entry_name.size() >= 2 && entry_name[1] == ':') {
    return true; // a drive, as in C:/x or C:x
  }
#else
  const auto is_separator = [](char c) { return c == '/'; };
#endif
  if (entry_name.find('\0') != std::string_view::npos ||
      (!entry_name.empty() && is_separator(entry_name.front()))) {
    return true;
  }
  while (!entry_name.empty()) {
    const auto end = std::find_if(entry_name.begin(), entry_name.end(), is_separator);
    const auto length = static_cast<std::size_t>(end - entry_name.begin());
    if (entry_name.substr(0, length) == "..") {
      return true;
    }
    entry_name.remove_prefix(std::min(length + 1, entry_name.size()));
  }
  return false;
}

Error unpack_error(const std::filesystem::path& archive, const std::string& reason) {
  return Error{"cannot unpack " + archive.string() + ": " + reason, {}, exit_failure};
}

Error escape_error(const std::filesystem::path& archive, std::string_view entry_name) {
  return unpack_error(archive, "entry " + std::string(entry_name) +
                                   " would be written outside the destination");
}

// On Windows the system's own tar, in System32 since Windows 10: a GNU tar from Git or MSYS
// that comes first on PATH reads an archive name with a drive letter as a remote host.
std::filesystem::path tar_program() {
#ifdef _WIN32
  if (auto root = get_env("SystemRoot"); root && !root->empty()) {
    const std::filesystem::path system_tar = std::filesystem::path(*root) / "System32" / "tar.exe";
    std::error_code ignored;
    if (std::filesystem::is_regular_file(system_tar, ignored)) {
      return system_tar;
    }
  }
#endif
  return "tar";
}

Result<void> extract_tar(const std::filesystem::path& archive,
                         const std::filesystem::path& dest_dir) {
  std::error_code error;
  // Absolute, because GNU tar reads an archive name containing ':' as a remote host.
  const std::string archive_path = std::filesystem::absolute(archive, error).string();
  if (error) {
    return std::unexpected(unpack_error(archive, os_message(error)));
  }

  // tar itself refuses most escaping entries, but not the same ones on every system, and some
  // it only warns about. Checking the listing first makes every such entry an error.
  Command list;
  list.program = tar_program();
  std::vector<std::string> options;
#ifdef _WIN32
  // Windows' bsdtar reads the names in ustar and GNU headers in the system's code page, so a
  // name outside ASCII would be unpacked under another spelling. Archives hold UTF-8.
  if (list.program.has_parent_path()) {
    options = {"--options", "hdrcharset=UTF-8"};
  }
#endif
  list.args = options;
  list.args.insert(list.args.end(), {"-tf", archive_path});
  auto listed = capture(list);
  if (!listed) {
    return std::unexpected(unpack_error(archive, listed.error().message));
  }
  if (listed->exit_code != 0) {
    return std::unexpected(unpack_error(archive, first_line(listed->err, listed->exit_code)));
  }
  std::string_view names = listed->out;
  while (!names.empty()) {
    std::string_view name = names.substr(0, names.find('\n'));
    names.remove_prefix(std::min(name.size() + 1, names.size()));
#ifdef _WIN32
    if (name.ends_with('\r')) {
      name.remove_suffix(1);
    }
#endif
    if (escapes(name)) {
      return std::unexpected(escape_error(archive, name));
    }
  }

  Command unpack;
  unpack.program = list.program;
  // GNU tar run as root would otherwise restore owners and setuid bits from the archive.
  unpack.args = options;
  unpack.args.insert(unpack.args.end(), {"-xf", archive_path, "--no-same-owner",
                                         "--no-same-permissions", "-C", dest_dir.string()});
  auto unpacked = capture(unpack);
  if (!unpacked) {
    return std::unexpected(unpack_error(archive, unpacked.error().message));
  }
  if (unpacked->exit_code != 0) {
    return std::unexpected(unpack_error(archive, first_line(unpacked->err, unpacked->exit_code)));
  }
  return {};
}

Error zip_error(const std::filesystem::path& archive, mz_zip_archive& zip) {
  return unpack_error(archive, mz_zip_get_error_string(mz_zip_get_last_error(&zip)));
}

Result<void> extract_zip_entries(mz_zip_archive& zip, const std::filesystem::path& archive,
                                 const std::filesystem::path& dest_dir) {
  struct Entry {
    mz_uint index;
    std::filesystem::path path;
    bool is_folder;
    unsigned mode; // Unix permission bits, 0 when the archive does not carry them
  };

  // Every entry is checked before anything is written.
  std::vector<Entry> entries;
  const mz_uint count = mz_zip_reader_get_num_files(&zip);
  for (mz_uint index = 0; index < count; ++index) {
    mz_zip_archive_file_stat stat;
    if (!mz_zip_reader_file_stat(&zip, index, &stat)) {
      return std::unexpected(zip_error(archive, zip));
    }
    // Asked for separately: the name inside `stat` is cut off at a fixed length.
    std::string name(mz_zip_reader_get_filename(&zip, index, nullptr, 0), '\0');
    if (name.empty()) {
      return std::unexpected(zip_error(archive, zip));
    }
    mz_zip_reader_get_filename(&zip, index, name.data(), static_cast<mz_uint>(name.size()));
    name.pop_back(); // the terminating zero
    if (escapes(name)) {
      return std::unexpected(escape_error(archive, name));
    }

    // Both store Unix mode bits in the upper half of the external attributes.
    constexpr unsigned made_on_unix = 3;
    constexpr unsigned made_on_darwin = 19;
    constexpr unsigned file_type_mask = 0170000;
    constexpr unsigned symbolic_link = 0120000;
    const unsigned made_on = stat.m_version_made_by >> 8;
    const unsigned unix_mode =
        made_on == made_on_unix || made_on == made_on_darwin ? stat.m_external_attr >> 16 : 0u;
    if ((unix_mode & file_type_mask) == symbolic_link) {
      return std::unexpected(
          unpack_error(archive, "entry " + name +
                                    " is a symbolic link, which is not supported in zip archives"));
    }
    std::filesystem::path path;
    try {
      path = std::filesystem::path(name);
    } catch (const std::system_error&) { // on Windows, a name that is not valid UTF-8
      return std::unexpected(unpack_error(archive, "entry " + name + " has a name that is not UTF-8"));
    }
    // Never writable by group or others, whatever the archive says.
    entries.push_back({index, std::move(path), stat.m_is_directory != 0, unix_mode & 0755});
  }

  std::error_code error;
  for (const Entry& entry : entries) {
    const std::filesystem::path target = dest_dir / entry.path;
    std::filesystem::create_directories(entry.is_folder ? target : target.parent_path(), error);
    if (error) {
      return std::unexpected(
          unpack_error(archive, "cannot create " + target.string() + ": " + os_message(error)));
    }
    if (entry.is_folder) {
      continue;
    }
    if (!mz_zip_reader_extract_to_file(&zip, entry.index, target.string().c_str(), 0)) {
      return std::unexpected(
          unpack_error(archive, "cannot write " + target.string() + ": " +
                                    mz_zip_get_error_string(mz_zip_get_last_error(&zip))));
    }
#ifndef _WIN32
    if (entry.mode != 0) {
      std::filesystem::permissions(target, static_cast<std::filesystem::perms>(entry.mode), error);
      if (error) {
        return std::unexpected(unpack_error(archive, "cannot set permissions of " +
                                                         target.string() + ": " + os_message(error)));
      }
    }
#endif
  }
  return {};
}

Result<void> extract_zip(const std::filesystem::path& archive,
                         const std::filesystem::path& dest_dir) {
  mz_zip_archive zip{};
  if (!mz_zip_reader_init_file(&zip, archive.string().c_str(), 0)) {
    return std::unexpected(zip_error(archive, zip));
  }
  auto result = extract_zip_entries(zip, archive, dest_dir);
  mz_zip_reader_end(&zip);
  return result;
}

// Fails on the first symbolic link under `root` whose target is absolute or, followed through
// any other links, leads outside `root`. Links are not followed while walking.
Result<void> check_links(const fs::path& archive, const fs::path& root) {
  std::error_code error;
  const fs::path base = fs::canonical(root, error);
  if (error) {
    return std::unexpected(unpack_error(archive, "cannot read " + root.string() + ": " +
                                                     os_message(error)));
  }
  for (auto it = fs::recursive_directory_iterator(root, error);
       !error && it != fs::recursive_directory_iterator(); it.increment(error)) {
    const bool is_link = it->is_symlink(error);
    if (error) {
      break;
    }
    if (!is_link) {
      continue;
    }
    const fs::path name = it->path().lexically_relative(root);
    const fs::path target = fs::read_symlink(it->path(), error);
    if (error) {
      break;
    }
    bool inside = !target.has_root_path();
    if (inside) {
      std::error_code unresolved;
      const fs::path resolved = fs::weakly_canonical(it->path().parent_path() / target, unresolved);
      const fs::path relative = resolved.lexically_relative(base);
      inside = !unresolved && !relative.empty() && *relative.begin() != "..";
    }
    if (!inside) {
      return std::unexpected(unpack_error(archive, "entry " + name.generic_string() +
                                                       " is a symbolic link to " +
                                                       target.string() +
                                                       ", outside the destination"));
    }
  }
  if (error) {
    return std::unexpected(unpack_error(archive, "cannot read " + root.string() + ": " +
                                                     os_message(error)));
  }
  return {};
}

// Moves what was unpacked into `staging` into `dest`, which is created when missing. Nothing
// already in `dest` is replaced. On failure, whatever was moved is taken out again.
Result<void> move_into_place(const fs::path& archive, const fs::path& staging,
                             const fs::path& dest) {
  std::error_code error;
  std::error_code ignored;
  if (!fs::exists(fs::symlink_status(dest, ignored))) {
    rename_path(staging, dest, error);
    if (error) {
      return std::unexpected(
          unpack_error(archive, "cannot create " + dest.string() + ": " + os_message(error)));
    }
    return {};
  }
  std::vector<fs::path> names;
  for (const fs::directory_entry& entry : fs::directory_iterator(staging, error)) {
    const fs::path name = entry.path().filename();
    if (fs::exists(fs::symlink_status(dest / name, ignored))) {
      return std::unexpected(
          unpack_error(archive, "it would replace " + (dest / name).string()));
    }
    names.push_back(name);
  }
  if (error) {
    return std::unexpected(
        unpack_error(archive, "cannot read " + staging.string() + ": " + os_message(error)));
  }
  for (auto name = names.begin(); name != names.end(); ++name) {
    rename_path(staging / *name, dest / *name, error);
    if (error) {
      const std::string reason = os_message(error);
      for (auto moved = names.begin(); moved != name; ++moved) {
        fs::remove_all(dest / *moved, ignored);
      }
      return std::unexpected(unpack_error(archive, "cannot write " + (dest / *name).string() +
                                                       ": " + reason));
    }
  }
  return {};
}

} // namespace

Result<void> download(const std::string& url, const std::filesystem::path& dest) {
  std::error_code error;
  if (dest.has_parent_path()) {
    std::filesystem::create_directories(dest.parent_path(), error);
    if (error) {
      return fail("cannot download " + url + ": cannot create " + dest.parent_path().string() +
                  ": " + os_message(error));
    }
  }
  std::filesystem::path temporary = dest;
  temporary += ".part" + std::to_string(std::random_device{}());

  Command curl;
  curl.program = "curl";
  // Fail on HTTP errors, print nothing but errors, follow redirects.
  curl.args = {"-fsSL", "--output", temporary.string(), "--url", url};
  auto fetched = capture(curl);

  std::string reason;
  std::string help;
  if (!fetched) {
    reason = fetched.error().message;
    help = "install curl and make sure it is on PATH";
  } else if (fetched->exit_code != 0) {
    reason = first_line(fetched->err, fetched->exit_code);
  } else {
    rename_path(temporary, dest, error);
    if (!error) {
      return {};
    }
    reason = "cannot write " + dest.string() + ": " + os_message(error);
  }
  std::filesystem::remove(temporary, error);
  return fail("cannot download " + url + ": " + reason, help);
}

Result<void> extract(const std::filesystem::path& archive, const std::filesystem::path& dest_dir) {
  std::error_code ignored;
  if (!std::filesystem::is_regular_file(archive, ignored)) {
    return std::unexpected(unpack_error(archive, "no such file"));
  }
  const std::string name = archive.filename().string();
  const bool is_zip = name.ends_with(".zip");
  bool is_tar = false;
  for (const std::string_view suffix : {".tar", ".tar.gz", ".tgz", ".tar.xz", ".tar.bz2"}) {
    is_tar = is_tar || name.ends_with(suffix);
  }
  if (!is_zip && !is_tar) {
    return std::unexpected(unpack_error(archive, "unsupported archive type"));
  }

  // Everything is unpacked into a new folder beside the destination and checked there, so that
  // a failure leaves nothing behind and nothing unchecked is ever in the destination.
  const fs::path dest = dest_dir.has_filename() ? dest_dir : dest_dir.parent_path();
  std::error_code error;
  if (dest.has_parent_path()) {
    fs::create_directories(dest.parent_path(), error);
    if (error) {
      return std::unexpected(unpack_error(archive, "cannot create " +
                                                       dest.parent_path().string() + ": " +
                                                       os_message(error)));
    }
  }
  fs::path staging;
  std::random_device random;
  do {
    staging = dest;
    staging += ".unpack-" + std::to_string(random());
  } while (!fs::create_directory(staging, error) && !error);
  if (error) {
    return std::unexpected(
        unpack_error(archive, "cannot create " + staging.string() + ": " + os_message(error)));
  }

  auto result = is_zip ? extract_zip(archive, staging) : extract_tar(archive, staging);
  if (result) {
    result = check_links(archive, staging);
  }
  if (result) {
    result = move_into_place(archive, staging, dest);
  }
  fs::remove_all(staging, error);
  return result;
}

} // namespace mud
