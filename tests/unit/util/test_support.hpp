// Helpers shared by the util tests. POSIX only, like the tests themselves until milestone 2.
#pragma once
#include <algorithm>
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

} // namespace test
