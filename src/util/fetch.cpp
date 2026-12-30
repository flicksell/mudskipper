#include "util/fetch.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <fstream>
#include <mutex>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include "miniz/miniz.h"
#include "util/distribution.hpp"
#include "util/fs.hpp"
#include "util/log.hpp"
#include "util/process.hpp"
#include "util/untar.hpp"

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

Error zip_error(const std::filesystem::path& archive, mz_zip_archive& zip) {
  return unpack_error(archive, mz_zip_get_error_string(mz_zip_get_last_error(&zip)));
}

Result<void> extract_zip_entries(mz_zip_archive& zip, const std::filesystem::path& archive,
                                 const std::filesystem::path& dest_dir, UnpackMeter meter) {
  struct Entry {
    mz_uint index;
    std::filesystem::path path;
    bool is_folder;
    unsigned mode; // Unix permission bits, 0 when the archive does not carry them
  };

  // Every entry is checked before anything is written.
  std::vector<Entry> entries;
  ArchiveLinks links;
  const mz_uint count = mz_zip_reader_get_num_files(&zip);
  for (mz_uint index = 0; index < count; ++index) {
    mz_zip_archive_file_stat stat;
    if (!mz_zip_reader_file_stat(&zip, index, &stat)) {
      return std::unexpected(zip_error(archive, zip));
    }
    // What is written of an entry is what is said here, or an error.
    for (const auto& counted : {meter.add_entry(), meter.add_bytes(stat.m_uncomp_size)}) {
      if (!counted) {
        Error error = unpack_error(archive, counted.error().message);
        error.help = counted.error().help;
        return std::unexpected(std::move(error));
      }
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
    std::filesystem::path path;
    try {
      path = std::filesystem::path(name);
    } catch (const std::system_error&) { // on Windows, a name that is not valid UTF-8
      return std::unexpected(unpack_error(archive, "entry " + name + " has a name that is not UTF-8"));
    }
    if ((unix_mode & file_type_mask) == symbolic_link) {
      // Its content is its target.
      if (stat.m_uncomp_size > longest_archive_name) {
        return std::unexpected(
            unpack_error(archive, "entry " + name + " is a symbolic link to a name of " +
                                      std::to_string(stat.m_uncomp_size) + " bytes"));
      }
      std::string target(static_cast<std::size_t>(stat.m_uncomp_size), '\0');
      if (!mz_zip_reader_extract_to_mem(&zip, index, target.data(), target.size(), 0)) {
        return std::unexpected(zip_error(archive, zip));
      }
      links[path.lexically_normal()] = ArchiveLink{name, std::move(target)};
      continue;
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
    std::optional<NoStarts> no_starts;
    if ((entry.mode & 0111) != 0) {
      no_starts.emplace(); // a program: it may be run as soon as it is unpacked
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
  // Their folders too before the first of them, so that none is made through another.
  for (const auto& [path, link] : links) {
    std::filesystem::create_directories(dest_dir / path.parent_path(), error);
    if (error) {
      return std::unexpected(
          unpack_error(archive, "entry " + link.name + " cannot be written: " + os_message(error)));
    }
  }
  return make_archive_links(dest_dir, links).transform_error(
      [&](const Error& refused) { return unpack_error(archive, refused.message); });
}

Result<void> extract_zip(const std::filesystem::path& archive,
                         const std::filesystem::path& dest_dir, const UnpackLimits& limits) {
  mz_zip_archive zip{};
  if (!mz_zip_reader_init_file(&zip, archive.string().c_str(), 0)) {
    return std::unexpected(zip_error(archive, zip));
  }
  auto result = extract_zip_entries(zip, archive, dest_dir,
                                    UnpackMeter(mz_zip_get_archive_size(&zip), limits));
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
  // gzip, bzip2, xz and zstd (util/decompress.hpp); else a tar archive's ustar or GNU magic.
  if (starts("\x1f\x8b"sv) || starts("BZh"sv) || starts("\xfd" "7zXZ\0"sv) ||
      starts("\x28\xb5\x2f\xfd"sv) ||
      (head.size() >= 262 && head.compare(257, 5, "ustar") == 0)) {
    return ArchiveKind::tar;
  }
  return ArchiveKind::unknown;
}

Result<void> check_unpacked(const fs::path& archive, const fs::path& root) {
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
    const fs::path name = it->path().lexically_relative(root);
    if (!is_link) {
      const fs::file_type type = it->symlink_status(error).type();
      if (error) {
        break;
      }
      if (type != fs::file_type::regular && type != fs::file_type::directory) {
        return std::unexpected(unpack_error(archive, "entry " + name.generic_string() +
                                                         " is neither a file, a folder nor a "
                                                         "symbolic link"));
      }
      continue;
    }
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
  // name that is not valid UTF-8, and an archive's names are whatever wrote it.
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

namespace {

// How much of a download has arrived, on a terminal, while one exists.
class DownloadProgress {
public:
  // Adds what makes curl write the headers it got to `curl`, for the size.
  DownloadProgress(const std::string& url, const fs::path& file, Command& curl) {
    if (!shows_progress()) {
      return;
    }
    headers_ = file;
    headers_ += ".headers";
    curl.args.insert(curl.args.end(), {"--dump-header", headers_.string()});
    std::string name = url.substr(0, url.find_first_of("?#"));
    name.erase(0, name.find_last_of('/') + 1);
    std::string host = url.substr(0, url.find('/', std::min(url.find("://"), url.size() - 1) + 3));
    host.erase(0, host.find_last_of("/@") + 1);
    watcher_ = std::thread([this, file, name, host] {
      std::unique_lock lock(mutex_);
      while (!ended_.wait_for(lock, std::chrono::milliseconds(250), [&] { return done_; })) {
        std::error_code error;
        const auto got = fs::file_size(file, error);
        if (error || got == 0) {
          progress(name + ": waiting for " + host);
          continue;
        }
        constexpr std::uintmax_t megabyte = 1'000'000;
        const std::uintmax_t all = content_length(read_file(headers_).value_or(""));
        progress(name + ": " + std::to_string(got / megabyte) +
                 (all >= got && all > 0 ? " of " + std::to_string(all / megabyte) : "") + " MB");
      }
    });
  }
  ~DownloadProgress() {
    if (!watcher_.joinable()) {
      return;
    }
    {
      const std::lock_guard lock(mutex_);
      done_ = true;
    }
    ended_.notify_one();
    watcher_.join();
    progress({});
    std::error_code error;
    fs::remove(headers_, error);
  }
  DownloadProgress(const DownloadProgress&) = delete;
  DownloadProgress& operator=(const DownloadProgress&) = delete;

private:
  fs::path headers_;
  std::thread watcher_;
  std::mutex mutex_;
  std::condition_variable ended_;
  bool done_ = false;
};

} // namespace

std::uintmax_t content_length(std::string_view headers) {
  std::uintmax_t length = 0;
  while (!headers.empty()) {
    std::string line(headers.substr(0, headers.find('\n')));
    headers.remove_prefix(std::min(line.size() + 1, headers.size()));
    std::ranges::transform(line, line.begin(), [](unsigned char c) {
      return static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    });
    constexpr std::string_view name = "content-length:";
    if (line.starts_with("http/")) {
      length = 0; // of the answer a redirect led to
    } else if (line.starts_with(name)) {
      const std::size_t begin = line.find_first_not_of(' ', name.size());
      if (begin != std::string::npos) {
        std::from_chars(line.data() + begin, line.data() + line.size(), length);
      }
    }
  }
  return length;
}

std::string network_help(std::string_view reason) {
  for (const std::string_view sign :
       {"Could not resolve host", "Couldn't resolve host", "Failed to connect", "Couldn't connect",
        "Could not connect", "Connection timed out", "Operation timed out", "Connection refused",
        "Network is unreachable", "Could not resolve proxy"}) {
    if (reason.find(sign) != std::string_view::npos) {
      return "check the network connection; if you use a proxy, check HTTPS_PROXY too";
    }
  }
  for (const std::string_view sign :
       {"error setting certificate", "Problem with the SSL CA cert", "CAfile: none"}) {
    if (reason.find(sign) != std::string_view::npos) {
      return install_help_for("ca-certificates", host_os_release());
    }
  }
  for (const std::string_view sign :
       {"SSL certificate problem", "certificate verification failed", "certificate verify failed",
        "certificate signer not trusted", "unable to get local issuer certificate",
        "SEC_E_UNTRUSTED_ROOT", "curl: (60)"}) {
    if (reason.find(sign) != std::string_view::npos) {
      const std::string shown = "this machine does not trust the certificate it was shown: on a "
                                "network that puts its own in place of the server's, ";
#ifdef _WIN32
      // Its curl reads no file of certificates that a variable names.
      return shown + "install that network's certificate as a trusted root of Windows, and run "
                     "`git config --global http.sslBackend schannel` for git";
#else
      return shown + "set CURL_CA_BUNDLE to the file with that network's certificate, and run "
                     "`git config --global http.sslCAInfo <file>` for git";
#endif
    }
  }
  // "returned error: 429" of curl and git, "CONNECT tunnel failed, response 403" of a proxy.
  const auto answered = [&](std::string_view status) {
    return reason.find("error: " + std::string(status)) != std::string_view::npos ||
           reason.find("response " + std::string(status)) != std::string_view::npos;
  };
  if (answered("407")) {
    return "the proxy asks for a name and a password: set HTTPS_PROXY to "
           "http://<name>:<password>@<proxy>:<port>, with a character such as @ or % in them "
           "written as %40 or %25";
  }
  if (answered("429")) {
    return "the server has had too many requests from here: try again later";
  }
  if (answered("401")) {
    return "the server wants a login: put it into ~/.netrc, or for a git repository into git's "
           "credential helper";
  }
  if (answered("403")) {
    return "the server or a proxy refuses this: check the address, whether it needs a login, and "
           "HTTPS_PROXY; GitHub also answers so after too many requests: then try again later";
  }
  for (const std::string_view sign :
       // curl's numbers, since its words change between versions: a part of the file only, too slow
       // or silent, no answer, and a connection that failed while it was read. Then git's words.
       {"curl: (18)", "curl: (28)", "curl: (52)", "curl: (56)", "early EOF",
        "unexpected disconnect", "Operation too slow", "Connection reset", "Connection was reset",
        "curl: (16)", "curl 18 ", "curl 56 ", "curl 92 "}) {
    if (reason.find(sign) != std::string_view::npos) {
      return "the connection broke off: check the network connection and try again";
    }
  }
  return {};
}

Result<Captured> capture_curl(Command curl) {
  auto done = capture(curl);
  // 0x80092012 and 0x80092013: the certificate names no list of revoked ones, as that of a
  // company's proxy, or the list cannot be had. Windows' curl stops at both, where browsers and git
  // go on, as this option does. A curl older than it (7.70) says so, and its first answer counts.
  if (done && done->exit_code != 0 &&
      (done->err.find("0x80092012") != std::string::npos ||
       done->err.find("0x80092013") != std::string::npos)) {
    curl.args.insert(curl.args.begin(), "--ssl-revoke-best-effort");
    auto again = capture(curl);
    constexpr int unknown_option = 2;
    if (again && again->exit_code != unknown_option) {
      return again;
    }
  }
  return done;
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

  // A path of this machine, which FetchContent's URL may be: curl knows a file by its URL only.
  if (const std::filesystem::path local(url); local.is_absolute()) {
    std::filesystem::copy_file(local, temporary, error);
    if (!error) {
      rename_path(temporary, dest, error);
    }
    if (!error) {
      return {};
    }
    const std::string reason = os_message(error);
    std::filesystem::remove(temporary, error);
    return fail("cannot copy " + url + ": " + reason);
  }

  Command curl;
  curl.program = "curl";
  // Fail on HTTP errors, print nothing but errors, follow redirects. A server that does not answer,
  // or sends nothing more, is given up on: a slow one may take as long as it needs.
  // The user's ~/.netrc holds the logins for private servers, as it does for git.
  curl.args = {"-fsSL",        "--netrc-optional",
               "--connect-timeout", "30",         "--speed-limit",
               "1",            "--speed-time",      "60",         "--output",
               temporary.string(), "--url",         url};
  auto fetched = [&] {
    const DownloadProgress shown(url, temporary, curl);
    return capture_curl(curl);
  }();

  std::string reason;
  std::string help;
  if (!fetched) {
    reason = fetched.error().message;
    help = install_help_for("curl", host_os_release()) + ", and make sure it is on PATH";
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
                     const UnpackLimits& limits) {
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

  auto result = kind == ArchiveKind::zip
                    ? extract_zip(archive, staging, limits)
                    : untar(archive, staging, limits).transform_error([&](Error error) {
                        error.message = unpack_error(archive, error.message).message;
                        return error;
                      });
  if (result) {
    result = check_unpacked(archive, staging);
  }
  if (result) {
    result = move_into_place(archive, staging, dest);
  }
  (void)remove_tree(staging);
  return result;
}

} // namespace mud
