#include "util/fetch.hpp"

#include <algorithm>
#include <fstream>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "miniz/miniz.h"
#include "util/fs.hpp"
#include "util/process.hpp"

#ifdef _WIN32
#include <windows.h>

#include "util/win32.hpp"
#endif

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

// Whether `part`, its trailing dots and spaces dropped, is one of the names Windows gives
// devices in every folder: CON, PRN, AUX, NUL, COM0 to COM9, LPT0 to LPT9 (also with the
// digits 1 to 3 written as superscripts), CONIN$ and CONOUT$, alone or before an extension.
bool is_windows_device(std::string_view part) {
  std::string base(part.substr(0, part.find('.')));
  base.erase(base.find_last_not_of(' ') + 1);
  for (char& c : base) {
    c = c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
  }
  if (base == "CON" || base == "PRN" || base == "AUX" || base == "NUL" || base == "CONIN$" ||
      base == "CONOUT$") {
    return true;
  }
  if (!base.starts_with("COM") && !base.starts_with("LPT")) {
    return false;
  }
  const std::string_view digit = std::string_view(base).substr(3);
  return (digit.size() == 1 && digit[0] >= '0' && digit[0] <= '9') || digit == "\xC2\xB9" ||
         digit == "\xC2\xB2" || digit == "\xC2\xB3";
}

Error unpack_error(const std::filesystem::path& archive, const std::string& reason) {
  return Error{"cannot unpack " + archive.string() + ": " + reason, {}, exit_failure};
}

// Why `entry_name` is refused, as an error, or nullopt.
std::optional<Error> entry_error(const std::filesystem::path& archive,
                                 std::string_view entry_name) {
  const std::string problem = archive_entry_problem(entry_name);
  if (problem.empty()) {
    return std::nullopt;
  }
  return unpack_error(archive, "entry " + std::string(entry_name) + " " + problem);
}

// The lines of a listing, without the `\r` that ends them on Windows.
std::vector<std::string_view> lines_of(std::string_view text) {
  std::vector<std::string_view> lines;
  while (!text.empty()) {
    std::string_view line = text.substr(0, text.find('\n'));
    text.remove_prefix(std::min(line.size() + 1, text.size()));
    if (line.ends_with('\r')) {
      line.remove_suffix(1);
    }
    lines.push_back(line);
  }
  return lines;
}

// Runs a tar command; its standard output, or the first line of its error.
Result<std::string> run_tar(const std::filesystem::path& archive, Command command) {
  auto ran = capture(command);
  if (!ran) {
    return std::unexpected(unpack_error(archive, ran.error().message));
  }
  if (ran->exit_code != 0) {
    return std::unexpected(unpack_error(archive, first_line(ran->err, ran->exit_code)));
  }
  return std::move(ran->out);
}

#ifdef _WIN32
// An entry name with `.` and empty parts left out, its parts joined by `/`: `./a//b/` is `a/b`.
std::string clean_name(std::string_view name) {
  std::string clean;
  while (!name.empty()) {
    const std::size_t end = std::min(name.find('/'), name.find('\\'));
    const std::string_view part = name.substr(0, end);
    name.remove_prefix(std::min(part.size() + 1, name.size()));
    if (!part.empty() && part != ".") {
      clean += (clean.empty() ? "" : "/") + std::string(part);
    }
  }
  return clean;
}

// Whether `name` starts with `prefix`, compared as Windows compares file names: without regard
// to case.
bool starts_with_folded(const std::string& name, const std::string& prefix) {
  const std::wstring wide_name = win32::wide(name);
  const std::wstring wide_prefix = win32::wide(prefix);
  return wide_name.size() >= wide_prefix.size() &&
         CompareStringOrdinal(wide_name.data(), static_cast<int>(wide_prefix.size()),
                              wide_prefix.data(), static_cast<int>(wide_prefix.size()),
                              TRUE) == CSTR_EQUAL;
}
#endif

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

// Unpacks with the system's `tar`. On Windows with `cmake -E tar` when `cmake` is given: Windows'
// own tar.exe (bsdtar) reads the names in ustar and GNU headers in the system's code page, so a
// name outside ASCII is unpacked under another spelling, or skipped when that code page cannot
// hold it. cmake.exe runs with UTF-8 as its code page and reads names as UTF-8.
Result<void> extract_tar(const std::filesystem::path& archive,
                         const std::filesystem::path& dest_dir,
                         [[maybe_unused]] const std::filesystem::path& cmake) {
  std::error_code error;
  // Absolute, because GNU tar reads an archive name containing ':' as a remote host.
  const std::string archive_path = std::filesystem::absolute(archive, error).string();
  if (error) {
    return std::unexpected(unpack_error(archive, os_message(error)));
  }

#ifdef _WIN32
  const bool with_cmake = !cmake.empty();
#else
  const bool with_cmake = false;
#endif
  Command list;
  Command unpack;
  if (with_cmake) {
    list.program = cmake;
    list.args = {"-E", "tar", "tf", archive_path};
    unpack.program = cmake;
    unpack.args = {"-E", "tar", "xf", archive_path};
    unpack.cwd = dest_dir;
  } else {
    list.program = tar_program();
    list.args = {"-tf", archive_path};
    unpack.program = list.program;
    // GNU tar run as root would otherwise restore owners and setuid bits from the archive.
    unpack.args = {"-xf", archive_path, "--no-same-owner", "--no-same-permissions",
                   "-C", dest_dir.string()};
  }

  // tar itself refuses most escaping entries, but not the same ones on every system, and some
  // it only warns about. Checking the listing first makes every such entry an error.
  auto listed = run_tar(archive, list);
  if (!listed) {
    return std::unexpected(listed.error());
  }
  const std::vector<std::string_view> names = lines_of(*listed);
  for (const std::string_view name : names) {
    if (auto refused = entry_error(archive, name)) {
      return std::unexpected(std::move(*refused));
    }
  }

#ifdef _WIN32
  // tar refuses to write through a symbolic link the archive made; CMake does not. Its verbose
  // listing has one line per entry, in the same order, and a link's line starts with `l`.
  if (with_cmake) {
    Command verbose = list;
    verbose.args = {"-E", "tar", "tvf", archive_path};
    auto described = run_tar(archive, verbose);
    if (!described) {
      return std::unexpected(described.error());
    }
    const std::vector<std::string_view> lines = lines_of(*described);
    if (lines.size() != names.size()) {
      return std::unexpected(unpack_error(archive, "its two listings do not match"));
    }
    std::vector<std::string> links;
    for (std::size_t index = 0; index < names.size(); ++index) {
      if (lines[index].starts_with('l')) {
        links.push_back(clean_name(names[index]) + "/");
      }
    }
    for (const std::string_view name : names) {
      const std::string clean = clean_name(name);
      for (const std::string& link : links) {
        if (starts_with_folded(clean, link)) {
          return std::unexpected(
              unpack_error(archive, "entry " + std::string(name) +
                                        " would be written through the symbolic link " +
                                        link.substr(0, link.size() - 1)));
        }
      }
    }
  }
#endif

  auto unpacked = run_tar(archive, unpack);
  if (!unpacked) {
    return std::unexpected(unpacked.error());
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
    if (auto refused = entry_error(archive, name)) {
      return std::unexpected(std::move(*refused));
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

} // namespace

ArchiveKind archive_kind(const std::filesystem::path& archive) {
  std::string head(512, '\0');
  {
    std::ifstream in(archive, std::ios::binary);
    in.read(head.data(), static_cast<std::streamsize>(head.size()));
    head.resize(static_cast<std::size_t>(std::max<std::streamsize>(in.gcount(), 0)));
  }
  const auto starts = [&](std::string_view magic) { return head.starts_with(magic); };
  using namespace std::string_view_literals;
  // A local file header, the end record of an empty archive, or a spanned archive's marker.
  if (starts("PK\x03\x04"sv) || starts("PK\x05\x06"sv) || starts("PK\x07\x08"sv)) {
    return ArchiveKind::zip;
  }
  // gzip, bzip2, xz and zstd, which tar reads by their content on every system; else a tar
  // archive's ustar or GNU magic.
  if (starts("\x1f\x8b"sv) || starts("BZh"sv) || starts("\xfd" "7zXZ\0"sv) ||
      starts("\x28\xb5\x2f\xfd"sv) ||
      (head.size() >= 262 && head.compare(257, 5, "ustar") == 0)) {
    return ArchiveKind::tar;
  }
  return ArchiveKind::unknown;
}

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

namespace {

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
        (void)remove_tree(dest / *moved);
      }
      return std::unexpected(unpack_error(archive, "cannot write " + (dest / *name).string() +
                                                       ": " + reason));
    }
  }
  return {};
}

} // namespace

std::string archive_entry_problem(std::string_view entry_name, bool for_windows) {
  // Read byte by byte, never as a std::filesystem::path: on Windows that conversion throws for a
  // name that is not valid UTF-8, and Windows' tar lists names in the system's code page.
  const auto is_separator = [](char c) { return c == '/' || c == '\\'; };
  if (entry_name.find('\0') != std::string_view::npos) {
    return "has a zero byte in its name";
  }
  if (!entry_name.empty() && is_separator(entry_name.front())) {
    return "would be written outside the destination: its path is absolute";
  }
  while (!entry_name.empty()) {
    const auto end = std::find_if(entry_name.begin(), entry_name.end(), is_separator);
    const std::string_view part =
        entry_name.substr(0, static_cast<std::size_t>(end - entry_name.begin()));
    entry_name.remove_prefix(std::min(part.size() + 1, entry_name.size()));
    if (for_windows && part.find(':') != std::string_view::npos) {
      return "has `:` in its path, which Windows reads as a drive or a data stream";
    }
    // Windows drops the dots and spaces that end a part: `.. ` and `...` are read as `..` or
    // as nothing.
    const std::string_view trimmed = part.substr(0, part.find_last_not_of(". ") + 1);
    if (trimmed.empty() && !part.empty() && part != ".") {
      return part == ".." ? "would be written outside the destination"
                          : "has a part of dots and spaces only, which Windows reads as `..` "
                            "or `.`";
    }
    if (for_windows && is_windows_device(trimmed)) {
      return "is named after a Windows device (" + std::string(trimmed) + ")";
    }
  }
  return {};
}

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

Result<void> extract(const std::filesystem::path& archive, const std::filesystem::path& dest_dir,
                     const std::filesystem::path& cmake) {
  std::error_code ignored;
  if (!std::filesystem::is_regular_file(archive, ignored)) {
    return std::unexpected(unpack_error(archive, "no such file"));
  }
  const ArchiveKind kind = archive_kind(archive);
  if (kind == ArchiveKind::unknown) {
    return std::unexpected(unpack_error(
        archive, "unsupported archive type: it is neither a zip archive nor a tar archive "
                 "(plain, or compressed with gzip, bzip2, xz or zstd)"));
  }
  const bool is_zip = kind == ArchiveKind::zip;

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

  auto result = is_zip ? extract_zip(archive, staging) : extract_tar(archive, staging, cmake);
  if (result) {
    result = check_links(archive, staging);
  }
  if (result) {
    result = move_into_place(archive, staging, dest);
  }
  (void)remove_tree(staging);
  return result;
}

} // namespace mud
