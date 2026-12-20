// Helpers shared by the unit tests.
#pragma once
#include "doctest/doctest.h"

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

#ifdef _WIN32
#include <process.h>

#include <chrono>
#include <condition_variable>
#include <map>
#include <mutex>
#include <string_view>
#include <thread>

#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#include <windows.h>

#include "util/fs.hpp"
#include "util/win32.hpp"
#ifndef STDOUT_FILENO
#define STDOUT_FILENO 1
#define STDERR_FILENO 2
#endif
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace test {

inline constexpr bool on_windows =
#ifdef _WIN32
    true;
#else
    false;
#endif

// A test of something with no Windows meaning (a Unix platform root, `.so` names, a shell
// script, a file name Windows refuses) is skipped there, with the reason in a comment beside it.
inline const doctest::skip unix_only(on_windows);

// The tar a test packs an archive with. On Windows the system's own, as mud runs it: a GNU tar
// that Git or MSYS puts first on PATH reads a drive letter as a remote host.
inline std::filesystem::path tar_program() {
#ifdef _WIN32
  return std::filesystem::path(mud::get_env("SystemRoot").value_or("C:\\Windows")) / "System32" /
         "tar.exe";
#else
  return "tar";
#endif
}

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
    namespace fs = std::filesystem;
    std::error_code ignored;
    fs::permissions(path, fs::perms::owner_all, ignored);
    // What mud made read-only, such as the store's sources.
    for (fs::recursive_directory_iterator it(path, ignored), end; !ignored && it != end;
         it.increment(ignored)) {
      std::error_code status_error;
      if (!it->is_symlink(status_error)) {
        std::error_code perm_error;
        fs::permissions(it->path(), fs::perms::owner_all, fs::perm_options::add, perm_error);
      }
    }
    ignored.clear();
    fs::remove_all(path, ignored);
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

inline int process_id() {
#ifdef _WIN32
  return _getpid();
#else
  return getpid();
#endif
}

// Sets (or, with nullopt, unsets) an environment variable and puts the old value back at scope
// exit.
class ScopedEnv {
public:
  ScopedEnv(std::string name, const std::optional<std::string>& value) : name_(std::move(name)) {
#ifdef _WIN32
    old_ = mud::get_env(name_);
#else
    if (const char* old = std::getenv(name_.c_str())) {
      old_ = old;
    }
#endif
    set(value);
  }
  ~ScopedEnv() { set(old_); }
  ScopedEnv(const ScopedEnv&) = delete;
  ScopedEnv& operator=(const ScopedEnv&) = delete;

private:
  void set(const std::optional<std::string>& value) {
#ifdef _WIN32
    // The process environment that get_env reads and children inherit. (_putenv_s would
    // remove a variable set to an empty value.)
    SetEnvironmentVariableW(mud::win32::wide(name_).c_str(),
                            value ? mud::win32::wide(*value).c_str() : nullptr);
#else
    if (value) {
      setenv(name_.c_str(), value->c_str(), 1);
    } else {
      unsetenv(name_.c_str());
    }
#endif
  }
  std::string name_;
  std::optional<std::string> old_;
};

// Runs `body` with file descriptor `fd` (1 or 2) pointed at a file; returns what was written.
template <class Body> std::string capture_fd(int fd, Body&& body) {
  TempDir temp;
  const std::filesystem::path file = temp.path / "captured";
  std::fflush(nullptr);
#ifdef _WIN32
  // Binary, so that "\n" is not written as "\r\n". Redirecting 1 or 2 also redirects the
  // standard handle that child processes are given.
  const int saved = _dup(fd);
  const int target = _wopen(file.c_str(), _O_WRONLY | _O_CREAT | _O_TRUNC | _O_BINARY,
                            _S_IREAD | _S_IWRITE);
  _dup2(target, fd);
  _close(target);
  body();
  std::fflush(nullptr);
  _dup2(saved, fd);
  _close(saved);
#else
  const int saved = dup(fd);
  const int target = open(file.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
  dup2(target, fd);
  close(target);
  body();
  std::fflush(nullptr);
  dup2(saved, fd);
  close(saved);
#endif
  return get(file);
}

#ifdef _WIN32

// --- Child processes on Windows, where there is no fork. ---
//
// The test binary is started again as `mud_unit --child <name> <args>...`: main() then runs the
// body registered under <name> instead of the tests, and exits with what it returns. A child
// talks to the test through its stdin and stdout, both binary.

using ChildBody = int (*)(const std::vector<std::string>& args);

inline std::map<std::string, ChildBody, std::less<>>& child_bodies() {
  static std::map<std::string, ChildBody, std::less<>> bodies;
  return bodies;
}

struct RegisterChild {
  RegisterChild(const char* name, ChildBody body) { child_bodies()[name] = body; }
};

// Defines and registers a child body: TEST_CHILD(lock_holder) { ... args ... return 0; }
#define TEST_CHILD(name)                                                                        \
  static int name(const std::vector<std::string>& args);                                       \
  static const test::RegisterChild register_child_##name(#name, name);                         \
  static int name([[maybe_unused]] const std::vector<std::string>& args)

// Runs the child body `name`: called by main() for `--child <name> <args>...`, and for a stand-in.
inline int run_child(std::string_view name, const std::vector<std::string>& args) {
  // Binary, so that "\n" stays one byte. A stream the child was started without is left alone.
  for (const auto& [stream, which] : {std::pair{stdin, STD_INPUT_HANDLE},
                                      std::pair{stdout, STD_OUTPUT_HANDLE},
                                      std::pair{stderr, STD_ERROR_HANDLE}}) {
    const HANDLE handle = GetStdHandle(which);
    if (handle != nullptr && handle != INVALID_HANDLE_VALUE) {
      _setmode(_fileno(stream), _O_BINARY);
    }
  }
  const auto body = child_bodies().find(name);
  if (body == child_bodies().end()) {
    std::fprintf(stderr, "no child body named %s\n", std::string(name).c_str());
    return 125;
  }
  return body->second(args);
}

// In a child: one byte to the test, and the next byte from it (0 when the test is gone).
inline void child_send(char byte) {
  std::fputc(byte, stdout);
  std::fflush(stdout);
}
inline char child_receive() {
  const int byte = std::fgetc(stdin);
  return byte == EOF ? '\0' : static_cast<char>(byte);
}

// This test binary.
inline std::filesystem::path self_path() {
  std::wstring path(MAX_PATH, L'\0');
  for (;;) {
    const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (length < path.size()) {
      path.resize(length);
      return path;
    }
    path.resize(path.size() * 2);
  }
}

// A program at `file` that stands in for a compiler or a tool: a copy of this test binary that
// runs the child body `name` with `args` before the arguments it is given. The body and its
// arguments are named in a file beside it, with .child for extension, one to a line.
inline std::filesystem::path stand_in(const std::filesystem::path& file, const std::string& name,
                                      const std::vector<std::string>& args = {}) {
  // One copy of this binary in the temporary folder, and a hard link to it for each stand-in:
  // the tests make many, and the build folder may be on another drive.
  struct Master {
    std::filesystem::path path = std::filesystem::temp_directory_path() /
                                 ("mud-test-stand-in-" + std::to_string(process_id()) + ".exe");
    Master() {
      std::filesystem::copy_file(self_path(), path,
                                 std::filesystem::copy_options::overwrite_existing);
    }
    ~Master() {
      std::error_code ignored;
      std::filesystem::remove(path, ignored);
    }
  };
  static const Master master;
  std::filesystem::create_directories(file.parent_path());
  std::error_code linked;
  std::filesystem::remove(file, linked);
  std::filesystem::create_hard_link(master.path, file, linked);
  if (linked) {
    std::filesystem::copy_file(self_path(), file,
                               std::filesystem::copy_options::overwrite_existing);
  }
  std::string lines = name + "\n";
  for (const std::string& arg : args) {
    lines += arg + "\n";
  }
  put(std::filesystem::path(file).replace_extension(".child"), lines);
  return file;
}

// Called by main(): when this binary is a stand-in, runs its body and gives the exit code.
inline std::optional<int> run_stand_in(int argc, char** argv) {
  std::ifstream lines(self_path().replace_extension(".child"), std::ios::binary);
  std::string name;
  if (!std::getline(lines, name)) {
    return std::nullopt;
  }
  std::vector<std::string> args;
  for (std::string line; std::getline(lines, line);) {
    args.push_back(line);
  }
  args.insert(args.end(), argv + 1, argv + argc);
  return run_child(name, args);
}

// Appends `arg` quoted for CommandLineToArgvW and the C runtime.
inline void append_argument(std::wstring& line, const std::wstring& arg) {
  line += L" \"";
  std::size_t backslashes = 0;
  for (const wchar_t c : arg) {
    if (c == L'\\') {
      ++backslashes;
      continue;
    }
    line.append(c == L'"' ? backslashes * 2 + 1 : backslashes, L'\\');
    backslashes = 0;
    line += c;
  }
  line.append(backslashes * 2, L'\\');
  line += L'"';
}

// Ends the test binary when a test that waits for another process has hung.
class Watchdog {
public:
  Watchdog()
      : thread_([this] {
          std::unique_lock<std::mutex> hold(mutex_);
          if (!done_.wait_for(hold, std::chrono::seconds(120), [this] { return finished_; })) {
            std::fprintf(stderr, "watchdog: the test hung\n");
            std::fflush(stderr);
            TerminateProcess(GetCurrentProcess(), 124);
          }
        }) {}
  ~Watchdog() {
    {
      const std::lock_guard<std::mutex> hold(mutex_);
      finished_ = true;
    }
    done_.notify_all();
    thread_.join();
  }
  Watchdog(const Watchdog&) = delete;
  Watchdog& operator=(const Watchdog&) = delete;

private:
  std::mutex mutex_;
  std::condition_variable done_;
  bool finished_ = false;
  std::thread thread_;
};

// The test binary started as the child body `name`. Its stdin and stdout are pipes to the test;
// its stderr is the test's, or the stdout pipe with `merge_stderr`, or closed with
// `close_stderr`. Killed at scope exit if it is still running.
class Child {
public:
  struct Options {
    bool merge_stderr = false;
    bool close_stdin = false;
    bool close_stdout = false;
    bool close_stderr = false;
  };

  Child(const std::string& name, const std::vector<std::string>& args) : Child(name, args, {}) {}

  Child(const std::string& name, const std::vector<std::string>& args, Options options) {
    SECURITY_ATTRIBUTES inherit = {sizeof inherit, nullptr, TRUE};
    HANDLE child_in = nullptr;
    HANDLE child_out = nullptr;
    CreatePipe(&child_in, &to_child_, &inherit, 0);
    CreatePipe(&from_child_, &child_out, &inherit, 0);
    SetHandleInformation(to_child_, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(from_child_, HANDLE_FLAG_INHERIT, 0);
    HANDLE child_err = nullptr;
    if (options.merge_stderr) {
      child_err = child_out;
    } else if (!options.close_stderr) {
      DuplicateHandle(GetCurrentProcess(), GetStdHandle(STD_ERROR_HANDLE), GetCurrentProcess(),
                      &child_err, 0, TRUE, DUPLICATE_SAME_ACCESS);
    }

    std::wstring line = L"\"" + self_path().wstring() + L"\" --child";
    append_argument(line, std::filesystem::path(name).wstring());
    for (const std::string& arg : args) {
      append_argument(line, std::filesystem::path(arg).wstring());
    }
    STARTUPINFOW startup = {};
    startup.cb = sizeof startup;
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = options.close_stdin ? nullptr : child_in;
    startup.hStdOutput = options.close_stdout ? nullptr : child_out;
    startup.hStdError = child_err;
    PROCESS_INFORMATION info = {};
    std::fflush(nullptr);
    if (CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr,
                       &startup, &info)) {
      CloseHandle(info.hThread);
      process_ = info.hProcess;
      pid_ = info.dwProcessId;
    }
    CloseHandle(child_in);
    CloseHandle(child_out);
    if (child_err != nullptr && !options.merge_stderr) {
      CloseHandle(child_err);
    }
  }
  ~Child() {
    kill();
    wait();
    CloseHandle(to_child_);
    CloseHandle(from_child_);
  }
  Child(const Child&) = delete;
  Child& operator=(const Child&) = delete;

  bool started() const { return process_ != nullptr; }
  DWORD pid() const { return pid_; }

  void kill() {
    if (process_ != nullptr) {
      TerminateProcess(process_, 137);
    }
  }

  // Waits for it to end. True when it exited with 0.
  bool wait() {
    if (process_ == nullptr) {
      return false;
    }
    WaitForSingleObject(process_, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(process_, &code);
    CloseHandle(process_);
    process_ = nullptr;
    return code == 0;
  }

  void send(char byte) const {
    DWORD written = 0;
    WriteFile(to_child_, &byte, 1, &written, nullptr);
  }

  // True when nothing arrives for that long.
  bool silent_for(int milliseconds) const {
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
    for (;;) {
      DWORD available = 0;
      if (!PeekNamedPipe(from_child_, nullptr, 0, nullptr, &available, nullptr) ||
          available > 0) {
        return false; // something arrived, or the pipe closed, which a read sees at once
      }
      if (std::chrono::steady_clock::now() >= end) {
        return true;
      }
      Sleep(5);
    }
  }

  // The next byte, or 0 when none comes within a minute or the child closed its end.
  char receive() const {
    char byte = 0;
    DWORD count = 0;
    if (silent_for(60000) || !ReadFile(from_child_, &byte, 1, &count, nullptr) || count != 1) {
      return 0;
    }
    return byte;
  }

  std::string receive_line() const {
    std::string line;
    for (char byte = receive(); byte != 0 && byte != '\n'; byte = receive()) {
      line.push_back(byte);
    }
    return line;
  }

  // Everything until the child closes its end.
  std::string receive_all() const {
    std::string all;
    char buffer[8192];
    DWORD count = 0;
    while (ReadFile(from_child_, buffer, sizeof buffer, &count, nullptr) && count > 0) {
      all.append(buffer, count);
    }
    return all;
  }

private:
  HANDLE process_ = nullptr;
  DWORD pid_ = 0;
  HANDLE to_child_ = nullptr;
  HANDLE from_child_ = nullptr;
};

// Whether the process with this id is still running.
inline bool process_running(DWORD pid) {
  const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  if (process == nullptr) {
    return false;
  }
  DWORD code = 0;
  const bool running = GetExitCodeProcess(process, &code) && code == STILL_ACTIVE;
  CloseHandle(process);
  return running;
}

inline void kill_process(DWORD pid) {
  if (const HANDLE process = OpenProcess(PROCESS_TERMINATE, FALSE, pid)) {
    TerminateProcess(process, 137);
    CloseHandle(process);
  }
}

#endif // _WIN32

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
