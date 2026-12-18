#ifdef _WIN32
#error "Windows support for util/process arrives in milestone 2"
#endif

#include "util/process.hpp"

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <system_error>
#include <utility>

#include <fcntl.h>
#include <poll.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#include <sys/wait.h>
#include <unistd.h>

#include "util/fs.hpp"

extern char** environ;

namespace mud {
namespace {

using Environment = std::map<std::string, std::string>;

std::string error_text(int code) { return std::generic_category().message(code); }

// The environment the child will see: the base (inherited unless replaced) with `env` on top.
Environment child_environment(const Command& command) {
  Environment result;
  if (command.base_env) {
    result = *command.base_env;
  } else {
    for (char** entry = environ; entry != nullptr && *entry != nullptr; ++entry) {
      const std::string_view text(*entry);
      const std::size_t equals = text.find('=');
      if (equals != std::string_view::npos) {
        result[std::string(text.substr(0, equals))] = std::string(text.substr(equals + 1));
      }
    }
  }
  for (const auto& [name, value] : command.env) {
    if (value.empty()) {
      result.erase(name);
    } else {
      result[name] = value;
    }
  }
  return result;
}

bool is_executable_file(const std::filesystem::path& path) {
  std::error_code ignored;
  return std::filesystem::is_regular_file(path, ignored) && access(path.c_str(), X_OK) == 0;
}

std::optional<std::filesystem::path> search_path(std::string_view name,
                                                 std::string_view path_variable) {
  std::size_t begin = 0;
  while (begin <= path_variable.size()) {
    std::size_t end = path_variable.find(':', begin);
    if (end == std::string_view::npos) {
      end = path_variable.size();
    }
    const std::string_view folder = path_variable.substr(begin, end - begin);
    if (!folder.empty()) {
      std::error_code error;
      std::filesystem::path candidate =
          std::filesystem::absolute(std::filesystem::path(folder) / name, error);
      if (!error && is_executable_file(candidate)) {
        return candidate;
      }
    }
    begin = end + 1;
  }
  return std::nullopt;
}

// Opens a pipe whose ends are close-on-exec and numbered above 2. When the parent runs with a
// standard stream closed, pipe() hands out that number, and the child's own setup of its
// standard streams would then overwrite or silently keep the pipe end.
bool open_pipe(int (&ends)[2]) {
  int raw[2];
  if (pipe(raw) != 0) {
    return false;
  }
  ends[0] = fcntl(raw[0], F_DUPFD_CLOEXEC, STDERR_FILENO + 1);
  ends[1] = ends[0] < 0 ? -1 : fcntl(raw[1], F_DUPFD_CLOEXEC, STDERR_FILENO + 1);
  const int code = errno;
  close(raw[0]);
  close(raw[1]);
  if (ends[1] < 0) {
    if (ends[0] >= 0) {
      close(ends[0]);
    }
    errno = code;
    return false;
  }
  return true;
}

// dup2, retried when a signal interrupts it. Async-signal-safe.
bool move_fd(int from, int to) {
  while (dup2(from, to) < 0) {
    if (errno != EINTR) {
      return false;
    }
  }
  return true;
}

// Writes all `size` bytes to `fd`, retrying short writes, signals and non-blocking backpressure.
// Returns false if the descriptor cannot be written (for example, closed or broken pipe).
bool write_all(int fd, const char* data, std::size_t size) {
  while (size > 0) {
    const ssize_t written = write(fd, data, size);
    if (written > 0) {
      data += written;
      size -= static_cast<std::size_t>(written);
    } else if (written < 0 && errno == EINTR) {
      continue;
#if EAGAIN != EWOULDBLOCK
    } else if (written < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
#else
    } else if (written < 0 && errno == EAGAIN) {
#endif
      pollfd target = {fd, POLLOUT, 0};
      if (poll(&target, 1, -1) < 0 && errno != EINTR) {
        return false;
      }
    } else {
      return false;
    }
  }
  return true;
}

// Starts the child. With `out_fd` and `err_fd` set, they become its stdout and stderr and its
// stdin reads end-of-file; otherwise it shares the parent's three streams.
Result<pid_t> spawn(const Command& command, int out_fd = -1, int err_fd = -1) {
  const Environment environment = child_environment(command);

  // A bare name is looked up on the PATH the child will have.
  std::filesystem::path program = command.program;
  if (program.is_relative() && program.has_parent_path()) {
    // Resolved here, because the child changes into `cwd` before it starts the program.
    std::error_code error;
    program = std::filesystem::absolute(program, error);
    if (error) {
      return fail("cannot run " + command.program.string() + ": " + error.message());
    }
  } else if (!program.has_parent_path()) {
    const auto path_variable = environment.find("PATH");
    auto found = search_path(program.string(),
                             path_variable == environment.end() ? "" : path_variable->second);
    if (!found) {
      return fail("cannot run " + program.string() + ": not found on PATH");
    }
    program = std::move(*found);
  }

  std::vector<std::string> env_strings;
  for (const auto& [name, value] : environment) {
    env_strings.push_back(name + "=" + value);
  }
  std::vector<char*> envp;
  for (std::string& entry : env_strings) {
    envp.push_back(entry.data());
  }
  envp.push_back(nullptr);

  std::string argv0 = command.program.string();
  std::vector<std::string> args = command.args;
  std::vector<char*> argv = {argv0.data()};
  for (std::string& arg : args) {
    argv.push_back(arg.data());
  }
  argv.push_back(nullptr);

  const std::string cwd = command.cwd.string();

  // The child reports a failure to start through this pipe. It closes by itself when the
  // program starts, so reading nothing from it means success.
  int report[2];
  if (!open_pipe(report)) {
    return fail("cannot run " + program.string() + ": pipe: " + error_text(errno));
  }

  const pid_t pid = fork();
  if (pid < 0) {
    const std::string reason = error_text(errno);
    close(report[0]);
    close(report[1]);
    return fail("cannot run " + program.string() + ": fork: " + reason);
  }
  if (pid == 0) {
    // In the child: only async-signal-safe calls, and no allocation, until the program starts.
    bool ready = true;
    if (out_fd >= 0) {
      const int null_fd = open("/dev/null", O_RDONLY);
      ready = null_fd >= 0 && move_fd(null_fd, STDIN_FILENO) &&
              move_fd(out_fd, STDOUT_FILENO) && move_fd(err_fd, STDERR_FILENO);
      // Opened as 1 or 2 when the parent has those closed; then already replaced above.
      if (null_fd > STDERR_FILENO) {
        close(null_fd);
      }
    } else if (command.stdout_to_stderr) {
      ready = move_fd(STDERR_FILENO, STDOUT_FILENO);
    }
    if (ready && !cwd.empty()) {
      ready = chdir(cwd.c_str()) == 0;
    }
    if (ready) {
      execve(program.c_str(), argv.data(), envp.data());
    }
    const int code = errno;
    (void)!write(report[1], &code, sizeof code);
    _exit(127);
  }

  close(report[1]);
  int code = 0;
  ssize_t count = 0;
  do {
    count = read(report[0], &code, sizeof code);
  } while (count < 0 && errno == EINTR);
  close(report[0]);
  if (count > 0) {
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    std::string message = "cannot run " + program.string();
    if (!cwd.empty()) {
      message += " in " + cwd;
    }
    return fail(message + ": " + error_text(code));
  }
  return pid;
}

Result<int> wait_for(pid_t pid, const Command& command) {
  int status = 0;
  while (waitpid(pid, &status, 0) < 0) {
    if (errno != EINTR) {
      return fail("cannot wait for " + command.program.string() + ": " + error_text(errno));
    }
  }
  if (WIFSIGNALED(status)) {
    return 128 + WTERMSIG(status);
  }
  return WEXITSTATUS(status);
}

} // namespace

Result<int> run(const Command& command) {
  auto pid = spawn(command);
  if (!pid) {
    return std::unexpected(pid.error());
  }
  return wait_for(*pid, command);
}

Result<Captured> capture(const Command& command) {
  int out_pipe[2];
  int err_pipe[2];
  if (!open_pipe(out_pipe)) {
    return fail("cannot run " + command.program.string() + ": pipe: " + error_text(errno));
  }
  if (!open_pipe(err_pipe)) {
    const std::string reason = error_text(errno);
    close(out_pipe[0]);
    close(out_pipe[1]);
    return fail("cannot run " + command.program.string() + ": pipe: " + reason);
  }
  // Close-on-exec: only the copies made onto the child's stdout and stderr survive into it.
  auto pid = spawn(command, out_pipe[1], err_pipe[1]);
  close(out_pipe[1]);
  close(err_pipe[1]);
  if (!pid) {
    close(out_pipe[0]);
    close(err_pipe[0]);
    return std::unexpected(pid.error());
  }

  // Both pipes are drained together: a child that fills one while we wait on the other would
  // otherwise block for ever.
  Captured captured;
  if (command.tee_to_stderr) {
    std::fflush(stderr);
  }
  bool tee = command.tee_to_stderr;
  pollfd streams[2] = {{out_pipe[0], POLLIN, 0}, {err_pipe[0], POLLIN, 0}};
  std::string* const sinks[2] = {&captured.out, &captured.err};
  int open_streams = 2;
  char buffer[65536];
  while (open_streams > 0) {
    if (poll(streams, 2, -1) < 0) {
      if (errno == EINTR) {
        continue;
      }
      break;
    }
    for (int i = 0; i < 2; ++i) {
      if (streams[i].fd < 0 || streams[i].revents == 0) {
        continue;
      }
      const ssize_t count = read(streams[i].fd, buffer, sizeof buffer);
      if (count > 0) {
        sinks[i]->append(buffer, static_cast<std::size_t>(count));
        if (tee && !write_all(STDERR_FILENO, buffer, static_cast<std::size_t>(count))) {
          tee = false;
        }
      } else if (count == 0 || errno != EINTR) {
        close(streams[i].fd);
        streams[i].fd = -1; // poll ignores negative descriptors
        --open_streams;
      }
    }
  }
  for (const pollfd& stream : streams) {
    if (stream.fd >= 0) {
      close(stream.fd);
    }
  }

  auto exit_code = wait_for(*pid, command);
  if (!exit_code) {
    return std::unexpected(exit_code.error());
  }
  captured.exit_code = *exit_code;
  return captured;
}

std::optional<std::filesystem::path> find_program(std::string_view name) {
  const std::filesystem::path path(name);
  if (path.has_parent_path()) {
    std::error_code error;
    std::filesystem::path absolute = std::filesystem::absolute(path, error);
    return !error && is_executable_file(absolute) ? std::optional(absolute) : std::nullopt;
  }
  return search_path(name, get_env("PATH").value_or(""));
}

std::string display(const Command& command) {
  // Words made only of these characters are shown bare; anything else is single-quoted.
  constexpr std::string_view plain =
      "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_@%+=:,./-";
  const auto quoted = [&](const std::string& word) {
    if (!word.empty() && word.find_first_not_of(plain) == std::string::npos) {
      return word;
    }
    std::string result = "'";
    for (const char c : word) {
      if (c == '\'') {
        result += "'\\''";
      } else {
        result += c;
      }
    }
    return result + "'";
  };

  std::string line = quoted(command.program.string());
  for (const std::string& arg : command.args) {
    line += ' ' + quoted(arg);
  }
  return line;
}

Result<std::filesystem::path> current_executable() {
  std::error_code error;
#ifdef __APPLE__
  std::uint32_t size = 0;
  _NSGetExecutablePath(nullptr, &size);
  std::string buffer(size, '\0');
  if (_NSGetExecutablePath(buffer.data(), &size) != 0) {
    return fail("cannot find the path of the running program");
  }
  buffer.resize(buffer.find('\0'));
  std::filesystem::path path = std::filesystem::canonical(buffer, error);
#else
  std::filesystem::path path = std::filesystem::canonical("/proc/self/exe", error);
#endif
  if (error) {
    return fail("cannot find the path of the running program: " + error.message());
  }
  return path;
}

} // namespace mud
