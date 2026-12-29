// The POSIX tests of util/process. Those for Windows are in process_windows_test.cpp.
#include "doctest/doctest.h"

#ifndef _WIN32

#include <algorithm>
#include <cerrno>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include <csignal>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "test_support.hpp"
#include "util/process.hpp"

namespace {

mud::Command sh(const std::string& script) {
  mud::Command command;
  command.program = "/bin/sh";
  command.args = {"-c", script};
  return command;
}

// True when `environment` (the output of `env`) has the line `line`.
bool has_line(const std::string& environment, const std::string& line) {
  return ("\n" + environment).find("\n" + line + "\n") != std::string::npos;
}

} // namespace

TEST_CASE("run returns the child's exit code") {
  auto zero = mud::run(sh("exit 0"));
  REQUIRE(zero.has_value());
  CHECK(*zero == 0);

  auto seven = mud::run(sh("exit 7"));
  REQUIRE(seven.has_value());
  CHECK(*seven == 7);
}

TEST_CASE("run shares the parent's stdout and stderr") {
  mud::Result<int> ran = 0;
  const std::string out =
      test::capture_fd(STDOUT_FILENO, [&] { ran = mud::run(sh("echo to-out")); });
  CHECK(ran.has_value());
  CHECK(out == "to-out\n");
  const std::string err =
      test::capture_fd(STDERR_FILENO, [&] { ran = mud::run(sh("echo to-err >&2")); });
  CHECK(ran.has_value());
  CHECK(err == "to-err\n");
}

TEST_CASE("run can send the child's stdout to the parent's stderr") {
  mud::Command command = sh("echo to-out");
  command.stdout_to_stderr = true;
  mud::Result<int> ran = 0;
  const std::string err = test::capture_fd(STDERR_FILENO, [&] {
    const std::string out = test::capture_fd(STDOUT_FILENO, [&] { ran = mud::run(command); });
    CHECK(out.empty());
  });
  REQUIRE(ran.has_value());
  CHECK(err == "to-out\n");
}

TEST_CASE("run and capture fail when the program cannot be started") {
  mud::Command missing;
  missing.program = "/nonexistent/mud-test-program";

  auto ran = mud::run(missing);
  REQUIRE_FALSE(ran.has_value());
  CHECK(ran.error().message.find("/nonexistent/mud-test-program") != std::string::npos);

  auto captured = mud::capture(missing);
  REQUIRE_FALSE(captured.has_value());
  CHECK(captured.error().message.find("/nonexistent/mud-test-program") != std::string::npos);

  mud::Command bare;
  bare.program = "mud-test-no-such-program";
  auto not_on_path = mud::capture(bare);
  REQUIRE_FALSE(not_on_path.has_value());
  CHECK(not_on_path.error().message.find("mud-test-no-such-program") != std::string::npos);
  CHECK(not_on_path.error().message.find("PATH") != std::string::npos);
}

TEST_CASE("capture separates stdout, stderr and the exit code") {
  auto result = mud::capture(sh("printf out; printf err >&2; exit 3"));
  REQUIRE(result.has_value());
  CHECK(result->exit_code == 3);
  CHECK(result->out == "out");
  CHECK(result->err == "err");
}

TEST_CASE("capture gives the child an empty stdin") {
  auto result = mud::capture(sh("cat; echo done"));
  REQUIRE(result.has_value());
  CHECK(result->exit_code == 0);
  CHECK(result->out == "done\n");
}

TEST_CASE("arguments reach the child verbatim, without a shell") {
  mud::Command command;
  command.program = "/bin/sh";
  command.args = {"-c",       R"(for a in "$@"; do printf '[%s]\n' "$a"; done)",
                  "sh",       "two words",
                  "$HOME",    "*",
                  "",         "it's",
                  "a\"b",     "back\\slash",
                  "new\nline"};
  auto result = mud::capture(command);
  REQUIRE(result.has_value());
  CHECK(result->out ==
        "[two words]\n[$HOME]\n[*]\n[]\n[it's]\n[a\"b]\n[back\\slash]\n[new\nline]\n");

  mud::Command echo;
  echo.program = "/bin/echo";
  echo.args = {"a  b", "$(exit 1)", ";", "|", ">"};
  auto echoed = mud::capture(echo);
  REQUIRE(echoed.has_value());
  CHECK(echoed->out == "a  b $(exit 1) ; | >\n");
}

TEST_CASE("capture does not deadlock on large output to both streams") {
  // Far more than a pipe holds, on each stream in turn, so reading either one to its end before
  // the other would block for ever.
  const std::string script = "head -c 400000 /dev/zero | tr '\\0' o;"
                             "head -c 400000 /dev/zero | tr '\\0' e >&2;"
                             "head -c 400000 /dev/zero | tr '\\0' o;"
                             "head -c 400000 /dev/zero | tr '\\0' e >&2";
  auto result = mud::capture(sh(script));
  REQUIRE(result.has_value());
  CHECK(result->exit_code == 0);
  CHECK(result->out.size() == 800000);
  CHECK(result->err.size() == 800000);
  CHECK(std::all_of(result->out.begin(), result->out.end(), [](char c) { return c == 'o'; }));
  CHECK(std::all_of(result->err.begin(), result->err.end(), [](char c) { return c == 'e'; }));
}

TEST_CASE("env is applied on top of the inherited environment") {
  test::ScopedEnv inherited("MUD_TEST_INHERITED", "from-parent");
  test::ScopedEnv removed("MUD_TEST_REMOVED", "from-parent");
  test::ScopedEnv replaced("MUD_TEST_REPLACED", "from-parent");

  mud::Command command;
  command.program = "/usr/bin/env";
  command.env = {
      {"MUD_TEST_ADDED", "added"}, {"MUD_TEST_REMOVED", ""}, {"MUD_TEST_REPLACED", "new value"}};
  auto result = mud::capture(command);
  REQUIRE(result.has_value());
  CHECK(has_line(result->out, "MUD_TEST_INHERITED=from-parent"));
  CHECK(has_line(result->out, "MUD_TEST_ADDED=added"));
  CHECK(has_line(result->out, "MUD_TEST_REPLACED=new value"));
  CHECK(result->out.find("MUD_TEST_REMOVED") == std::string::npos); // an empty value unsets
}

TEST_CASE("base_env replaces the inherited environment") {
  test::ScopedEnv inherited("MUD_TEST_INHERITED", "from-parent");

  mud::Command command;
  command.program = "/usr/bin/env";
  command.base_env = std::map<std::string, std::string>{
      {"MUD_TEST_BASE", "base"}, {"MUD_TEST_DROPPED", "base"}, {"MUD_TEST_CHANGED", "base"}};
  auto base_only = mud::capture(command);
  REQUIRE(base_only.has_value());
  CHECK(base_only->out == "MUD_TEST_BASE=base\nMUD_TEST_CHANGED=base\nMUD_TEST_DROPPED=base\n");

  command.env = {{"MUD_TEST_CHANGED", "top"}, {"MUD_TEST_DROPPED", ""}, {"MUD_TEST_EXTRA", "top"}};
  auto with_env = mud::capture(command);
  REQUIRE(with_env.has_value());
  CHECK(with_env->out == "MUD_TEST_BASE=base\nMUD_TEST_CHANGED=top\nMUD_TEST_EXTRA=top\n");
}

TEST_CASE("a bare program name is looked up on PATH") {
  mud::Command command;
  command.program = "sh";
  command.args = {"-c", "echo found"};
  auto result = mud::capture(command);
  REQUIRE(result.has_value());
  CHECK(result->out == "found\n");

  command.args = {"-c", "exit 4"};
  auto ran = mud::run(command);
  REQUIRE(ran.has_value());
  CHECK(*ran == 4);
}

TEST_CASE("a bare program name is looked up on the PATH the child is given") {
  test::TempDir temp;
  const std::filesystem::path tool = temp.path / "bin" / "mud-test-tool";
  test::put(tool, "#!/bin/sh\necho from-tool \"$1\"\n");
  std::filesystem::permissions(tool, std::filesystem::perms::owner_all);
  test::put(temp.path / "bin" / "mud-test-not-executable", "#!/bin/sh\n");

  mud::Command command;
  command.program = "mud-test-tool";
  command.args = {"arg"};
  CHECK_FALSE(mud::capture(command).has_value()); // not on the inherited PATH

  command.env = {
      {"PATH", "/nonexistent-folder::" + (temp.path / "bin").string() + ":/bin:/usr/bin"}};
  auto result = mud::capture(command);
  REQUIRE(result.has_value());
  CHECK(result->out == "from-tool arg\n");

  command.program = "mud-test-not-executable";
  CHECK_FALSE(mud::capture(command).has_value());
}

TEST_CASE("cwd sets the child's working directory") {
  test::TempDir temp;
  mud::Command command = sh("pwd -P");
  command.cwd = temp.path;
  auto result = mud::capture(command);
  REQUIRE(result.has_value());
  CHECK(result->out == temp.path.string() + "\n");

  command.cwd = temp.path / "missing";
  CHECK_FALSE(mud::capture(command).has_value());
  CHECK_FALSE(mud::run(command).has_value());
}

TEST_CASE("exit by signal is reported as 128 plus the signal number") {
  auto killed = mud::capture(sh("kill -KILL $$"));
  REQUIRE(killed.has_value());
  CHECK(killed->exit_code == 128 + 9);

  auto terminated = mud::run(sh("kill -TERM $$"));
  REQUIRE(terminated.has_value());
  CHECK(*terminated == 128 + 15);
}

TEST_CASE("an exit code of Windows says what ended a program, and one of its own says nothing") {
  CHECK(mud::windows_ended_by(0xC0000005) == "an access violation (0xC0000005)");
  CHECK(mud::windows_ended_by(0xC0000142) == "the exception 0xC0000142");
  for (const std::uint32_t own : {0u, 1u, 3u, 0xC000013Au, 0xFFFFFFFFu}) {
    CHECK(mud::windows_ended_by(own).empty());
  }
}

TEST_CASE("find_program returns an absolute path to an executable on PATH") {
  auto found = mud::find_program("sh");
  REQUIRE(found.has_value());
  CHECK(found->is_absolute());
  CHECK(found->filename() == "sh");
  CHECK(std::filesystem::is_regular_file(*found));

  CHECK_FALSE(mud::find_program("mud-test-no-such-program").has_value());

  test::TempDir temp;
  const std::filesystem::path tool = temp.path / "mud-test-tool";
  test::put(tool, "#!/bin/sh\n");
  CHECK_FALSE(mud::find_program("mud-test-tool").has_value());
  {
    test::ScopedEnv path("PATH", temp.path.string());
    CHECK_FALSE(mud::find_program("mud-test-tool").has_value()); // present but not executable
    std::filesystem::permissions(tool, std::filesystem::perms::owner_all);
    CHECK(mud::find_program("mud-test-tool") == tool);
  }
}

TEST_CASE("display quotes only what needs quoting") {
  mud::Command command;
  command.program = "/usr/bin/cmake";
  command.args = {"-S", ".mud/gen", "-DX=Debug", "two words", "", "it's", "$HOME", "a*b"};
  CHECK(mud::display(command) ==
        R"(/usr/bin/cmake -S .mud/gen -DX=Debug 'two words' '' 'it'\''s' '$HOME' 'a*b')");

  mud::Command bare;
  bare.program = "ninja";
  CHECK(mud::display(bare) == "ninja");
}

namespace {

// Runs `body` in a forked child that has closed the descriptors in `closed` first, as a parent
// started with some standard streams closed would be. True when `body` returned true there.
template <class Body> bool in_child_with_closed(const std::vector<int>& closed, Body body) {
  const pid_t child = fork();
  if (child == 0) {
    // What the child's children write to the test's stderr would only be noise.
    const int null_fd = open("/dev/null", O_WRONLY);
    dup2(null_fd, STDERR_FILENO);
    close(null_fd);
    for (const int fd : closed) {
      close(fd);
    }
    _exit(body() ? 0 : 1); // without running the test runner's own exit handlers
  }
  int status = -1;
  return child > 0 && waitpid(child, &status, 0) == child && WIFEXITED(status) &&
         WEXITSTATUS(status) == 0;
}

} // namespace

TEST_CASE("capture works when the parent's standard streams are closed") {
  for (const std::vector<int>& closed :
       std::vector<std::vector<int>>{{0}, {1}, {2}, {0, 1}, {0, 1, 2}}) {
    CAPTURE(closed.size());
    CAPTURE(closed.front());
    CHECK(in_child_with_closed(closed, [] {
      auto result = mud::capture(sh("printf out; printf err >&2; exit 3"));
      return result && result->exit_code == 3 && result->out == "out" && result->err == "err";
    }));
  }
}

TEST_CASE("run reports a failure to start when the parent's standard streams are closed") {
  for (const std::vector<int>& closed : std::vector<std::vector<int>>{{0}, {1}, {0, 1}}) {
    CAPTURE(closed.size());
    CAPTURE(closed.front());
    CHECK(in_child_with_closed(closed, [] {
      mud::Command missing;
      missing.program = "/nonexistent/mud-test-program";
      missing.stdout_to_stderr = true;
      auto ran = mud::run(missing);
      return !ran && ran.error().message.find("mud-test-program") != std::string::npos;
    }));
    CHECK(in_child_with_closed(closed, [] {
      mud::Command command = sh("exit 5");
      command.stdout_to_stderr = true;
      auto ran = mud::run(command);
      return ran && *ran == 5;
    }));
  }
}

TEST_CASE("a relative program path is resolved against the parent's directory, not cwd") {
  test::TempDir temp;
  test::put(temp.path / "tool", "#!/bin/sh\necho parent-tool\n");
  std::filesystem::permissions(temp.path / "tool", std::filesystem::perms::owner_all);
  test::put(temp.path / "other" / "tool", "#!/bin/sh\necho other-tool\n");
  std::filesystem::permissions(temp.path / "other" / "tool", std::filesystem::perms::owner_all);

  const std::filesystem::path before = std::filesystem::current_path();
  std::filesystem::current_path(temp.path);
  mud::Command command;
  command.program = "./tool";
  command.cwd = temp.path / "other";
  auto captured = mud::capture(command);
  mud::Result<int> ran = 0;
  const std::string out = test::capture_fd(STDOUT_FILENO, [&] { ran = mud::run(command); });
  std::filesystem::current_path(before);

  REQUIRE(captured.has_value());
  CHECK(captured->out == "parent-tool\n");
  REQUIRE(ran.has_value());
  CHECK(out == "parent-tool\n");
}

TEST_CASE("capture with tee_to_stderr copies both streams to stderr and still captures them") {
  mud::Command command = sh("printf out; printf err >&2; exit 3");
  command.tee_to_stderr = true;

  mud::Result<mud::Captured> result = mud::Captured{};
  const std::string err = test::capture_fd(STDERR_FILENO, [&] {
    const std::string out = test::capture_fd(STDOUT_FILENO, [&] { result = mud::capture(command); });
    CHECK(out.empty());
  });
  REQUIRE(result.has_value());
  CHECK(result->exit_code == 3);
  CHECK(result->out == "out");
  CHECK(result->err == "err");
  CHECK((err == "outerr" || err == "errout"));

  // Default behaviour writes nothing to the parent's stderr.
  mud::Command quiet = sh("printf out; printf err >&2");
  const std::string silent =
      test::capture_fd(STDERR_FILENO, [&] { result = mud::capture(quiet); });
  REQUIRE(result.has_value());
  CHECK(silent.empty());
}

TEST_CASE("capture gives each piece of the output to on_output, and still captures it") {
  mud::Command command = sh("printf out; printf err >&2; exit 3");
  command.tee_to_stderr = true; // on_output takes its place
  std::string seen;
  command.on_output = [&](std::string_view text) { seen += text; };
  mud::Result<mud::Captured> result = mud::Captured{};
  const std::string err =
      test::capture_fd(STDERR_FILENO, [&] { result = mud::capture(command); });
  REQUIRE(result.has_value());
  CHECK(err.empty());
  CHECK(result->exit_code == 3);
  CHECK(result->out == "out");
  CHECK(result->err == "err");
  CHECK((seen == "outerr" || seen == "errout"));
}

TEST_CASE("capture with tee_to_stderr streams output live before the child exits") {
  test::TempDir temp;
  const std::filesystem::path gate = temp.path / "gate";
  REQUIRE(mkfifo(gate.c_str(), 0600) == 0);

  int err_pipe[2];
  REQUIRE(pipe(err_pipe) == 0);

  const pid_t runner = fork();
  REQUIRE(runner >= 0);
  if (runner == 0) {
    close(err_pipe[0]);
    dup2(err_pipe[1], STDERR_FILENO);
    if (err_pipe[1] != STDERR_FILENO) {
      close(err_pipe[1]);
    }
    mud::Command command = sh("printf 'live-out\\n'; head -c 1 '" + gate.string() +
                              "' > /dev/null; printf 'after-err\\n' >&2");
    command.tee_to_stderr = true;
    auto captured = mud::capture(command);
    const bool ok = captured && captured->exit_code == 0 && captured->out == "live-out\n" &&
                    captured->err == "after-err\n";
    _exit(ok ? 0 : 1);
  }

  close(err_pipe[1]);
  std::string before;
  char chunk[256];
  while (before.find("live-out\n") == std::string::npos) {
    const ssize_t n = read(err_pipe[0], chunk, sizeof chunk);
    if (n < 0 && errno == EINTR) {
      continue;
    }
    if (n <= 0) {
      break;
    }
    before.append(chunk, static_cast<std::size_t>(n));
  }

  // Only release the grandchild after seeing its output live on stderr. The writing end stays
  // open until the grandchild is done: a reader whose open() is woken by a writer that has
  // already gone waits for the next one.
  const bool saw_live = before.find("live-out\n") != std::string::npos;
  int writer = -1;
  if (saw_live) {
    writer = open(gate.c_str(), O_WRONLY);
    if (writer >= 0) {
      REQUIRE(write(writer, "x", 1) == 1);
    }
  }

  std::string after;
  for (;;) {
    const ssize_t n = read(err_pipe[0], chunk, sizeof chunk);
    if (n < 0 && errno == EINTR) {
      continue;
    }
    if (n <= 0) {
      break;
    }
    after.append(chunk, static_cast<std::size_t>(n));
  }
  close(err_pipe[0]);
  if (writer >= 0) {
    close(writer);
  }

  int status = -1;
  pid_t waited = -1;
  while ((waited = waitpid(runner, &status, 0)) < 0 && errno == EINTR) {
  }
  REQUIRE(waited == runner);
  CHECK(saw_live);
  CHECK(before == "live-out\n");
  CHECK(after == "after-err\n");
  CHECK(WIFEXITED(status));
  CHECK(WEXITSTATUS(status) == 0);
}

TEST_CASE("capture with tee_to_stderr does not deadlock when both streams are busy") {
  // Both streams write far more than a pipe buffer simultaneously while stderr is also a pipe.
  const std::string script = "(head -c 400000 /dev/zero | tr '\\0' o) &"
                             "(head -c 400000 /dev/zero | tr '\\0' e >&2) &"
                             "wait";
  int err_pipe[2];
  REQUIRE(pipe(err_pipe) == 0);

  const pid_t runner = fork();
  REQUIRE(runner >= 0);
  if (runner == 0) {
    close(err_pipe[0]);
    dup2(err_pipe[1], STDERR_FILENO);
    if (err_pipe[1] != STDERR_FILENO) {
      close(err_pipe[1]);
    }
    mud::Command command = sh(script);
    command.tee_to_stderr = true;
    auto captured = mud::capture(command);
    const bool ok =
        captured && captured->exit_code == 0 && captured->out.size() == 400000 &&
        captured->err.size() == 400000 &&
        std::all_of(captured->out.begin(), captured->out.end(), [](char c) { return c == 'o'; }) &&
        std::all_of(captured->err.begin(), captured->err.end(), [](char c) { return c == 'e'; });
    _exit(ok ? 0 : 1);
  }

  close(err_pipe[1]);
  std::size_t o_count = 0;
  std::size_t e_count = 0;
  std::size_t other_count = 0;
  char chunk[8192];
  for (;;) {
    const ssize_t n = read(err_pipe[0], chunk, sizeof chunk);
    if (n < 0 && errno == EINTR) {
      continue;
    }
    if (n <= 0) {
      break;
    }
    for (ssize_t i = 0; i < n; ++i) {
      if (chunk[i] == 'o') {
        ++o_count;
      } else if (chunk[i] == 'e') {
        ++e_count;
      } else {
        ++other_count;
      }
    }
  }
  close(err_pipe[0]);

  int status = -1;
  pid_t waited = -1;
  while ((waited = waitpid(runner, &status, 0)) < 0 && errno == EINTR) {
  }
  REQUIRE(waited == runner);
  CHECK(WIFEXITED(status));
  CHECK(WEXITSTATUS(status) == 0);
  CHECK(o_count == 400000);
  CHECK(e_count == 400000);
  CHECK(other_count == 0);
}

TEST_CASE("capture with tee_to_stderr works when the parent's stderr is closed") {
  CHECK(in_child_with_closed({STDERR_FILENO}, [] {
    mud::Command command = sh("printf out; printf err >&2; exit 3");
    command.tee_to_stderr = true;
    auto result = mud::capture(command);
    return result && result->exit_code == 3 && result->out == "out" && result->err == "err";
  }));
}

TEST_CASE("program_folders keeps each absolute folder once, without MSYS2 and Cygwin") {
  test::TempDir temp;
  const std::string base = temp.path.generic_string();
  test::put(temp.path / "msys" / "usr" / "bin" / "msys-2.0.dll", "");
  test::put(temp.path / "cygwin" / "bin" / "cygwin1.dll", "");
  std::filesystem::create_directories(temp.path / "msys" / "bin");
  std::filesystem::create_directories(temp.path / "msys" / "cmd");
  std::filesystem::create_directories(temp.path / "tools");
  std::filesystem::create_directories(temp.path / "sdk");
  // Visual Studio's PATH first, then the user's; Git's bin (its usr/bin holds msys-2.0.dll) and
  // usr/bin are passed over, and so are an empty and a relative entry and a repeated folder. Its
  // cmd, where git.exe is, is not.
  const std::string vs = base + "/sdk;;relative";
  const std::string user = base + "/msys/bin;" + base + "/msys/cmd;" + base + "/msys/usr/bin;" +
                           base + "/cygwin/bin;" + base + "/tools/;" + base + "/SDK";
  const std::string expected = base + "/sdk;" + base + "/msys/cmd;" + base + "/tools";
  // Compared as Windows compares names: `SDK` is `sdk`.
  CHECK(mud::program_folders({vs, user}) == expected);
  CHECK(mud::program_folders({}) == "");
}

TEST_CASE("a command on a terminal of its own sees one, and its output is kept") {
  mud::Command command = sh("test -t 1 && test -t 2 && echo on a terminal; echo problem >&2; exit 3");
  command.terminal = true;
  std::string seen;
  command.on_output = [&](std::string_view text) { seen += text; };
  auto captured = mud::capture(command);
  REQUIRE(captured.has_value());
  CHECK(captured->exit_code == 3);
  CHECK(captured->out == "on a terminal\nproblem\n");
  CHECK(seen == captured->out);
}

TEST_CASE("capture gives the child no input but when it is to share the parent's") {
  int ends[2];
  REQUIRE(pipe(ends) == 0);
  REQUIRE(write(ends[1], "typed\n", 6) == 6);
  close(ends[1]);
  const int saved = dup(STDIN_FILENO);
  dup2(ends[0], STDIN_FILENO);
  close(ends[0]);
  mud::Command command = sh("read line; echo \"got $line\"");
  auto without = mud::capture(command);
  command.share_stdin = true;
  auto with = mud::capture(command);
  dup2(saved, STDIN_FILENO);
  close(saved);
  REQUIRE(without.has_value());
  CHECK(without->out == "got \n");
  REQUIRE(with.has_value());
  CHECK(with->out == "got typed\n");
}

TEST_CASE("an interrupt while a command runs ends mud after the command") {
  test::TempDir temp;
  const std::string cleaned = (temp.path / "cleaned").string();
  std::fflush(stdout); // the child ends by a path that writes what is buffered
  const pid_t child = fork();
  REQUIRE(child >= 0);
  if (child == 0) {
    // The command cleans up in its own time, as Ninja does.
    signal(SIGINT, SIG_DFL); // the test runner has a handler
    (void)mud::capture(sh("trap 'touch \"" + cleaned + "\"; exit 1' INT; kill -INT $PPID; "
                          "for i in 1 2 3 4 5 6 7 8 9 10; do sleep 0.2; done"));
    _exit(0);
  }
  int status = 0;
  REQUIRE(waitpid(child, &status, 0) == child);
  CHECK(WIFSIGNALED(status));
  CHECK(WTERMSIG(status) == SIGINT);
  CHECK(std::filesystem::exists(cleaned));
}

#endif // _WIN32
