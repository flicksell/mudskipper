#include "util/fetch.hpp"

#include <algorithm>
#include <random>
#include <string_view>
#include <system_error>
#include <vector>

#include "miniz/miniz.h"
#include "util/process.hpp"

namespace mud {
namespace {

// The last non-empty line of what a tool wrote to stderr: its reason for failing, in one line.
std::string last_line(std::string_view text, int exit_code) {
  while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) {
    text.remove_suffix(1);
  }
  if (text.empty()) {
    return "exit code " + std::to_string(exit_code);
  }
  const std::size_t newline = text.find_last_of('\n');
  return std::string(newline == std::string_view::npos ? text : text.substr(newline + 1));
}

// True for an archive entry name that would be written outside the folder being unpacked into.
bool escapes(std::string_view entry_name) {
  const std::filesystem::path path(entry_name);
  if (path.has_root_path() || entry_name.find('\0') != std::string_view::npos) {
    return true;
  }
  for (const std::filesystem::path& part : path) {
    if (part == "..") {
      return true;
    }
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

Result<void> extract_tar(const std::filesystem::path& archive,
                         const std::filesystem::path& dest_dir) {
  std::error_code error;
  // Absolute, because GNU tar reads an archive name containing ':' as a remote host.
  const std::string archive_path = std::filesystem::absolute(archive, error).string();
  if (error) {
    return std::unexpected(unpack_error(archive, error.message()));
  }

  // tar itself refuses most escaping entries, but not the same ones on every system, and some
  // it only warns about. Checking the listing first makes every such entry an error.
  Command list;
  list.program = "tar";
  list.args = {"-tf", archive_path};
  auto listed = capture(list);
  if (!listed) {
    return std::unexpected(unpack_error(archive, listed.error().message));
  }
  if (listed->exit_code != 0) {
    return std::unexpected(unpack_error(archive, last_line(listed->err, listed->exit_code)));
  }
  std::string_view names = listed->out;
  while (!names.empty()) {
    const std::string_view name = names.substr(0, names.find('\n'));
    names.remove_prefix(std::min(name.size() + 1, names.size()));
    if (escapes(name)) {
      return std::unexpected(escape_error(archive, name));
    }
  }

  std::filesystem::create_directories(dest_dir, error);
  if (error) {
    return std::unexpected(
        unpack_error(archive, "cannot create " + dest_dir.string() + ": " + error.message()));
  }
  Command unpack;
  unpack.program = "tar";
  unpack.args = {"-xf", archive_path, "-C", dest_dir.string()};
  auto unpacked = capture(unpack);
  if (!unpacked) {
    return std::unexpected(unpack_error(archive, unpacked.error().message));
  }
  if (unpacked->exit_code != 0) {
    return std::unexpected(unpack_error(archive, last_line(unpacked->err, unpacked->exit_code)));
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

    constexpr unsigned made_on_unix = 3;
    constexpr unsigned file_type_mask = 0170000;
    constexpr unsigned symbolic_link = 0120000;
    const unsigned made_on = stat.m_version_made_by >> 8;
    const unsigned unix_mode = made_on == made_on_unix ? stat.m_external_attr >> 16 : 0u;
    if ((unix_mode & file_type_mask) == symbolic_link) {
      return std::unexpected(
          unpack_error(archive, "entry " + name +
                                    " is a symbolic link, which is not supported in zip archives"));
    }
    entries.push_back({index, name, stat.m_is_directory != 0, unix_mode & 0777});
  }

  std::error_code error;
  std::filesystem::create_directories(dest_dir, error);
  if (error) {
    return std::unexpected(
        unpack_error(archive, "cannot create " + dest_dir.string() + ": " + error.message()));
  }
  for (const Entry& entry : entries) {
    const std::filesystem::path target = dest_dir / entry.path;
    std::filesystem::create_directories(entry.is_folder ? target : target.parent_path(), error);
    if (error) {
      return std::unexpected(
          unpack_error(archive, "cannot create " + target.string() + ": " + error.message()));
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
                                                         target.string() + ": " + error.message()));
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

} // namespace

Result<void> download(const std::string& url, const std::filesystem::path& dest) {
  std::error_code error;
  if (dest.has_parent_path()) {
    std::filesystem::create_directories(dest.parent_path(), error);
    if (error) {
      return fail("cannot download " + url + ": cannot create " + dest.parent_path().string() +
                  ": " + error.message());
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
    reason = last_line(fetched->err, fetched->exit_code);
  } else {
    std::filesystem::rename(temporary, dest, error);
    if (!error) {
      return {};
    }
    reason = "cannot write " + dest.string() + ": " + error.message();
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
  if (name.ends_with(".zip")) {
    return extract_zip(archive, dest_dir);
  }
  for (const std::string_view suffix : {".tar", ".tar.gz", ".tgz", ".tar.xz", ".tar.bz2"}) {
    if (name.ends_with(suffix)) {
      return extract_tar(archive, dest_dir);
    }
  }
  return std::unexpected(unpack_error(archive, "unsupported archive type"));
}

} // namespace mud
