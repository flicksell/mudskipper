// Helpers shared by the util tests. POSIX only, like the tests themselves until milestone 2.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <random>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <unistd.h>

namespace test {

// A fresh folder under the system temporary folder, deleted with everything in it at scope exit.
struct TempDir {
  std::filesystem::path path;

  TempDir() {
    std::random_device random;
    do {
      path = std::filesystem::temp_directory_path() / ("mud-test-" + std::to_string(random()));
    } while (!std::filesystem::create_directory(path));
    path = std::filesystem::canonical(path); // on macOS the temporary folder is behind a link
  }
  ~TempDir() {
    std::error_code ignored;
    std::filesystem::permissions(path, std::filesystem::perms::owner_all, ignored);
    std::filesystem::remove_all(path, ignored);
  }
  TempDir(const TempDir&) = delete;
  TempDir& operator=(const TempDir&) = delete;
};

inline void put(const std::filesystem::path& path, const std::string& content) {
  std::filesystem::create_directories(path.parent_path());
  std::ofstream(path, std::ios::binary) << content;
}

inline std::string get(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  std::ostringstream content;
  content << in.rdbuf();
  return content.str();
}

// The names directly in `folder`, sorted: used to check that nothing unexpected is left behind.
inline std::vector<std::string> names_in(const std::filesystem::path& folder) {
  std::vector<std::string> names;
  for (const std::filesystem::directory_entry& entry :
       std::filesystem::directory_iterator(folder)) {
    names.push_back(entry.path().filename().string());
  }
  std::sort(names.begin(), names.end());
  return names;
}

// Sets (or, with nullopt, unsets) an environment variable and puts the old value back at scope
// exit.
class ScopedEnv {
public:
  ScopedEnv(std::string name, const std::optional<std::string>& value) : name_(std::move(name)) {
    if (const char* old = std::getenv(name_.c_str())) {
      old_ = old;
    }
    set(value);
  }
  ~ScopedEnv() { set(old_); }
  ScopedEnv(const ScopedEnv&) = delete;
  ScopedEnv& operator=(const ScopedEnv&) = delete;

private:
  void set(const std::optional<std::string>& value) {
    if (value) {
      setenv(name_.c_str(), value->c_str(), 1);
    } else {
      unsetenv(name_.c_str());
    }
  }
  std::string name_;
  std::optional<std::string> old_;
};

// Runs `body` with file descriptor `fd` (1 or 2) pointed at a file; returns what was written.
template <class Body> std::string capture_fd(int fd, Body&& body) {
  TempDir temp;
  const std::filesystem::path file = temp.path / "captured";
  std::fflush(nullptr);
  const int saved = dup(fd);
  const int target = open(file.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
  dup2(target, fd);
  close(target);
  body();
  std::fflush(nullptr);
  dup2(saved, fd);
  close(saved);
  return get(file);
}

// --- A minimal zip writer, so the tests do not depend on a `zip` program being installed. ---

struct ZipEntry {
  std::string name;
  std::string content;
  unsigned unix_mode = 0100644; // file type and permissions, as stored by zip programs on Unix
  bool deflate = false;         // store the bytes as one uncompressed deflate block
  unsigned made_on = 3;         // the platform code: 3 Unix, 19 Darwin, 0 MS-DOS
};

namespace zip_detail {

inline std::uint32_t crc32(const std::string& bytes) {
  std::uint32_t crc = 0xffffffff;
  for (const char c : bytes) {
    crc ^= static_cast<unsigned char>(c);
    for (int bit = 0; bit < 8; ++bit) {
      crc = (crc >> 1) ^ ((crc & 1) != 0 ? 0xedb88320 : 0);
    }
  }
  return ~crc;
}

inline void le16(std::string& out, std::uint32_t value) {
  out.push_back(static_cast<char>(value & 0xff));
  out.push_back(static_cast<char>((value >> 8) & 0xff));
}

inline void le32(std::string& out, std::uint32_t value) {
  le16(out, value & 0xffff);
  le16(out, value >> 16);
}

} // namespace zip_detail

inline std::string make_zip(const std::vector<ZipEntry>& entries) {
  using zip_detail::crc32;
  using zip_detail::le16;
  using zip_detail::le32;
  constexpr std::uint32_t dos_date = (46 << 9) | (1 << 5) | 1; // 2026-01-01
  std::string file;
  std::string directory;
  for (const ZipEntry& entry : entries) {
    std::string data = entry.content;
    if (entry.deflate) {
      // One final "stored" deflate block: header byte, length, inverted length, the bytes.
      data.clear();
      data.push_back('\x01');
      le16(data, static_cast<std::uint32_t>(entry.content.size()));
      le16(data, ~static_cast<std::uint32_t>(entry.content.size()) & 0xffff);
      data += entry.content;
    }
    const auto offset = static_cast<std::uint32_t>(file.size());
    const auto common = [&](std::string& out) {
      le16(out, 20);                    // version needed
      le16(out, 0);                     // flags
      le16(out, entry.deflate ? 8 : 0); // method
      le16(out, 0);                     // time
      le16(out, dos_date);
      le32(out, crc32(entry.content));
      le32(out, static_cast<std::uint32_t>(data.size()));
      le32(out, static_cast<std::uint32_t>(entry.content.size()));
      le16(out, static_cast<std::uint32_t>(entry.name.size()));
      le16(out, 0); // extra field length
    };

    le32(file, 0x04034b50); // local file header
    common(file);
    file += entry.name;
    file += data;

    le32(directory, 0x02014b50); // central directory header
    le16(directory, (entry.made_on << 8) | 20);
    common(directory);
    le16(directory, 0); // comment length
    le16(directory, 0); // disk number
    le16(directory, 0); // internal attributes
    le32(directory, (entry.unix_mode << 16) | (entry.name.ends_with('/') ? 0x10 : 0));
    le32(directory, offset);
    directory += entry.name;
  }

  const auto directory_offset = static_cast<std::uint32_t>(file.size());
  file += directory;
  le32(file, 0x06054b50); // end of central directory
  le16(file, 0);
  le16(file, 0);
  le16(file, static_cast<std::uint32_t>(entries.size()));
  le16(file, static_cast<std::uint32_t>(entries.size()));
  le32(file, static_cast<std::uint32_t>(directory.size()));
  le32(file, directory_offset);
  le16(file, 0);
  return file;
}

} // namespace test
