// The Windows tests of util/process, the counterparts of process_test.cpp. The child programs
// are this test binary started again (test_support.hpp, "Child processes on Windows") and
// cmd.exe.
#include "doctest/doctest.h"

#ifdef _WIN32

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "test_support.hpp"
#include "util/process.hpp"

namespace fs = std::filesystem;

namespace {

// Each argument is one action, done in order:
//   out=TEXT, err=TEXT    write TEXT to stdout or stderr
//   line=TEXT             write TEXT and a newline to stdout
//   outn=N:C, errn=N:C    write N copies of the character C
//   stdin                 copy stdin to stdout
//   env                   print the environment, a NAME=VALUE line each
//   cwd, self             print the working folder, or this program's path, and a newline
//   wait=FILE             wait until FILE exists
//   exit=N                exit with N at once
TEST_CHILD(run_actions) {
  for (const std::string& action : args) {
    const std::size_t equals = action.find('=');
    const std::string verb = action.substr(0, equals);
    const std::string value = equals == std::string::npos ? "" : action.substr(equals + 1);
    if (verb == "out" || verb == "err") {
      std::fwrite(value.data(), 1, value.size(), verb == "out" ? stdout : stderr);
    } else if (verb == "line") { // as out, with a newline: a stand-in's actions are one a line
      std::printf("%s\n", value.c_str());
    } else if (verb == "outn" || verb == "errn") {
      const std::string text(std::stoul(value), value.back());
      std::fwrite(text.data(), 1, text.size(), verb == "outn" ? stdout : stderr);
    } else if (verb == "stdin") {
      for (int c = std::fgetc(stdin); c != EOF; c = std::fgetc(stdin)) {
        std::fputc(c, stdout);
      }
    } else if (verb == "env") {
      wchar_t* block = GetEnvironmentStringsW();
      for (const wchar_t* entry = block; *entry != L'\0'; entry += std::wcslen(entry) + 1) {
        if (entry[0] != L'=') { // the hidden per-drive folders
          std::printf("%s\n", fs::path(entry).string().c_str());
        }
      }
      FreeEnvironmentStringsW(block);
    } else if (verb == "cwd") {
      std::printf("%s\n", fs::current_path().string().c_str());
    } else if (verb == "self") {
      std::printf("%s\n", test::self_path().string().c_str());
    } else if (verb == "wait") {
      for (int i = 0; i < 6000 && !fs::exists(value); ++i) {
        Sleep(10);
      }
    } else if (verb == "exit") {
      std::fflush(nullptr);
      std::exit(std::stoi(value));
    }
    std::fflush(nullptr);
  }
  return 0;
}

// Prints each argument as [argument] on a line of its own.
TEST_CHILD(print_args) {
  for (const std::string& arg : args) {
    std::printf("[%s]\n", arg.c_str());
  }
  return 0;
}

mud::Command script(const std::vector<std::string>& actions) {
  mud::Command command;
  command.program = test::self_path();
  command.args = {"--child", "run_actions"};
  command.args.insert(command.args.end(), actions.begin(), actions.end());
  return command;
}

// True when `environment` (what the env action prints) has the line `line`.
bool has_line(const std::string& environment, const std::string& line) {
  return ("\n" + environment).find("\n" + line + "\n") != std::string::npos;
}

} // namespace

TEST_CASE("run returns the child's exit code") {
  auto zero = mud::run(script({"exit=0"}));
  REQUIRE(zero.has_value());
  CHECK(*zero == 0);

  auto seven = mud::run(script({"exit=7"}));
  REQUIRE(seven.has_value());
  CHECK(*seven == 7);
}

TEST_CASE("run shares the parent's stdout and stderr") {
  mud::Result<int> ran = 0;
  const std::string out =
      test::capture_fd(STDOUT_FILENO, [&] { ran = mud::run(script({"out=to-out\n"})); });
  CHECK(ran.has_value());
  CHECK(out == "to-out\n");
  const std::string err =
      test::capture_fd(STDERR_FILENO, [&] { ran = mud::run(script({"err=to-err\n"})); });
  CHECK(ran.has_value());
  CHECK(err == "to-err\n");
}

TEST_CASE("run can send the child's stdout to the parent's stderr") {
  mud::Command command = script({"out=to-out\n"});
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

  // A file that is not a program.
  test::TempDir temp;
  test::put(temp.path / "text.exe", "not a program");
  mud::Command text;
  text.program = temp.path / "text.exe";
  CHECK_FALSE(mud::capture(text).has_value());
}

TEST_CASE("capture separates stdout, stderr and the exit code") {
  auto result = mud::capture(script({"out=out", "err=err", "exit=3"}));
  REQUIRE(result.has_value());
  CHECK(result->exit_code == 3);
  CHECK(result->out == "out");
  CHECK(result->err == "err");
}

TEST_CASE("capture gives the child an empty stdin") {
  auto result = mud::capture(script({"stdin", "out=done\n"}));
  REQUIRE(result.has_value());
  CHECK(result->exit_code == 0);
  CHECK(result->out == "done\n");
}

TEST_CASE("arguments reach the child verbatim, without a shell") {
  const std::vector<std::string> args = {
      "two words", "$HOME",  "*",          "",       "it's",          "a\"b",
      "back\\slash", "new\nline", "tab\there", "end\\", "\\\"quoted\\\"", "two\\\\\"",
      "%PATH%",    "^&|<>", "C:\\Program Files\\x\\", "\\\\server\\share", "é ü 日本"};
  mud::Command command;
  command.program = test::self_path();
  command.args = {"--child", "print_args"};
  command.args.insert(command.args.end(), args.begin(), args.end());
  auto result = mud::capture(command);
  REQUIRE(result.has_value());
  std::string expected;
  for (const std::string& arg : args) {
    expected += "[" + arg + "]\n";
  }
  CHECK(result->out == expected);
}

TEST_CASE("cmd.exe is given its arguments unquoted") {
  mud::Command command;
  command.program = "cmd.exe";
  command.args = {"/d", "/s", "/c", "\"echo one two&& echo three\""};
  auto result = mud::capture(command);
  REQUIRE(result.has_value());
  CHECK(result->exit_code == 0);
  CHECK(result->out == "one two\r\nthree\r\n");
}

TEST_CASE("capture does not deadlock on large output to both streams") {
  // Far more than a pipe holds, on each stream in turn, so reading either one to its end before
  // the other would block for ever.
  auto result = mud::capture(
      script({"outn=400000:o", "errn=400000:e", "outn=400000:o", "errn=400000:e"}));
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
  test::ScopedEnv other_case("MUD_TEST_CASE", "from-parent");

  mud::Command command = script({"env"});
  command.env = {{"MUD_TEST_ADDED", "added"},
                 {"MUD_TEST_REMOVED", ""},
                 {"MUD_TEST_REPLACED", "new value"},
                 {"mud_test_case", "lower"}};
  auto result = mud::capture(command);
  REQUIRE(result.has_value());
  CHECK(has_line(result->out, "MUD_TEST_INHERITED=from-parent"));
  CHECK(has_line(result->out, "MUD_TEST_ADDED=added"));
  CHECK(has_line(result->out, "MUD_TEST_REPLACED=new value"));
  CHECK(result->out.find("MUD_TEST_REMOVED") == std::string::npos); // an empty value unsets
  // Names match without regard to case: the variable is replaced, not doubled.
  CHECK((has_line(result->out, "MUD_TEST_CASE=lower") ||
         has_line(result->out, "mud_test_case=lower")));
  CHECK(result->out.find("MUD_TEST_CASE=from-parent") == std::string::npos);
  CHECK(result->out.find("mud_test_case=from-parent") == std::string::npos);
}

TEST_CASE("base_env replaces the inherited environment") {
  test::ScopedEnv inherited("MUD_TEST_INHERITED", "from-parent");

  mud::Command command = script({"env"});
  command.base_env = std::map<std::string, std::string>{
      {"MUD_TEST_BASE", "base"}, {"MUD_TEST_DROPPED", "base"}, {"MUD_TEST_CHANGED", "base"}};
  auto base_only = mud::capture(command);
  REQUIRE(base_only.has_value());
  CHECK(base_only->out == "MUD_TEST_BASE=base\nMUD_TEST_CHANGED=base\nMUD_TEST_DROPPED=base\n");

  command.env = {{"mud_test_changed", "top"}, {"MUD_TEST_DROPPED", ""}, {"MUD_TEST_EXTRA", "top"}};
  auto with_env = mud::capture(command);
  REQUIRE(with_env.has_value());
  CHECK(with_env->out == "MUD_TEST_BASE=base\nMUD_TEST_CHANGED=top\nMUD_TEST_EXTRA=top\n");
}

TEST_CASE("a bare program name is looked up on PATH") {
  mud::Command command;
  command.program = "cmd";
  command.args = {"/d", "/c", "echo found"};
  auto result = mud::capture(command);
  REQUIRE(result.has_value());
  CHECK(result->out == "found\r\n");

  command.args = {"/d", "/c", "exit 4"};
  auto ran = mud::run(command);
  REQUIRE(ran.has_value());
  CHECK(*ran == 4);
}

TEST_CASE("a bare program name is looked up on the PATH the child is given") {
  test::TempDir temp;
  fs::create_directories(temp.path / "bin");
  fs::copy_file(test::self_path(), temp.path / "bin" / "mud-test-tool.exe");

  mud::Command command;
  command.program = "mud-test-tool";
  command.args = {"--child", "print_args", "arg"};
  CHECK_FALSE(mud::capture(command).has_value()); // not on the inherited PATH

  command.env = {{"Path", "C:\\nonexistent-folder;;\"" + (temp.path / "bin").string() + "\""}};
  auto result = mud::capture(command);
  REQUIRE(result.has_value());
  CHECK(result->out == "[arg]\n");
}

TEST_CASE("cwd sets the child's working directory") {
  test::TempDir temp;
  mud::Command command = script({"cwd"});
  command.cwd = temp.path;
  auto result = mud::capture(command);
  REQUIRE(result.has_value());
  CHECK(fs::equivalent(fs::path(result->out.substr(0, result->out.size() - 1)), temp.path));

  command.cwd = temp.path / "missing";
  CHECK_FALSE(mud::capture(command).has_value());
  CHECK_FALSE(mud::run(command).has_value());
}

TEST_CASE("find_program returns an absolute path to an executable on PATH") {
  auto found = mud::find_program("cmd");
  REQUIRE(found.has_value());
  CHECK(found->is_absolute());
  CHECK(found->filename() == "cmd.exe");
  CHECK(fs::is_regular_file(*found));

  CHECK_FALSE(mud::find_program("mud-test-no-such-program").has_value());

  test::TempDir temp;
  const fs::path tool = temp.path / "mud-test-tool.exe";
  test::put(tool, "");
  CHECK_FALSE(mud::find_program("mud-test-tool").has_value());
  {
    test::ScopedEnv path("PATH", temp.path.string());
    CHECK(mud::find_program("mud-test-tool") == tool);
    CHECK(mud::find_program("mud-test-tool.exe") == tool);
  }
  CHECK(mud::find_program((temp.path / "mud-test-tool").string()) == tool);
}

TEST_CASE("find_program in a PATH passes over MSYS and Cygwin programs") {
  // Git's usr\bin holds an MSYS Perl, which OpenSSL's Visual C++ build cannot use.
  test::TempDir temp;
  for (const char* folder : {"msys", "cygwin", "windows"}) {
    test::put(temp.path / folder / "perl.exe", "");
  }
  test::put(temp.path / "msys" / "msys-2.0.dll", "");
  test::put(temp.path / "cygwin" / "cygwin1.dll", "");
  const std::string path = (temp.path / "msys").string() + ";\"" +
                           (temp.path / "cygwin").string() + "\";" +
                           (temp.path / "windows").string();
  fs::path passed_over;
  CHECK(mud::find_program("perl", path, &passed_over) == temp.path / "windows" / "perl.exe");
  CHECK(passed_over == temp.path / "msys" / "perl.exe");

  passed_over.clear();
  CHECK_FALSE(mud::find_program("perl", (temp.path / "msys").string(), &passed_over).has_value());
  CHECK(passed_over == temp.path / "msys" / "perl.exe");
  CHECK(mud::find_program("perl", (temp.path / "windows").string()) ==
        temp.path / "windows" / "perl.exe");

  // Git's bin\sh.exe, which starts usr\bin\sh.exe.
  test::put(temp.path / "git" / "bin" / "sh.exe", "");
  test::put(temp.path / "git" / "usr" / "bin" / "msys-2.0.dll", "");
  passed_over.clear();
  CHECK_FALSE(mud::find_program("sh", (temp.path / "git" / "bin").string(), &passed_over));
  CHECK(passed_over == temp.path / "git" / "bin" / "sh.exe");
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

// Runs capture or run in a child started with some standard streams closed, as a parent
// started that way would. The result is the child's exit code: 0 when it went as expected.
TEST_CHILD(capture_with_closed_streams) {
  auto result = mud::capture(script({"out=out", "err=err", "exit=3"}));
  return result && result->exit_code == 3 && result->out == "out" && result->err == "err" ? 0 : 1;
}

TEST_CHILD(tee_with_closed_streams) {
  mud::Command command = script({"out=out", "err=err", "exit=3"});
  command.tee_to_stderr = true;
  auto result = mud::capture(command);
  return result && result->exit_code == 3 && result->out == "out" && result->err == "err" ? 0 : 1;
}

TEST_CHILD(run_with_closed_streams) {
  mud::Command missing;
  missing.program = "/nonexistent/mud-test-program";
  missing.stdout_to_stderr = true;
  auto failed = mud::run(missing);
  if (failed || failed.error().message.find("mud-test-program") == std::string::npos) {
    return 1;
  }
  mud::Command command = script({"exit=5"});
  command.stdout_to_stderr = true;
  auto ran = mud::run(command);
  return ran && *ran == 5 ? 0 : 1;
}

} // namespace

TEST_CASE("capture and run work when the parent's standard streams are closed") {
  for (const char* body : {"capture_with_closed_streams", "run_with_closed_streams",
                           "tee_with_closed_streams"}) {
    for (int closed = 1; closed < 8; ++closed) {
      CAPTURE(body);
      CAPTURE(closed);
      test::Child::Options options;
      options.close_stdin = (closed & 1) != 0;
      options.close_stdout = (closed & 2) != 0;
      options.close_stderr = (closed & 4) != 0;
      test::Child child(body, {}, options);
      REQUIRE(child.started());
      CHECK(child.wait());
    }
  }
}

TEST_CASE("a relative program path is resolved against the parent's directory, not cwd") {
  test::TempDir temp;
  fs::create_directories(temp.path / "other");
  fs::copy_file(test::self_path(), temp.path / "tool.exe");
  fs::copy_file(test::self_path(), temp.path / "other" / "tool.exe");

  const fs::path before = fs::current_path();
  fs::current_path(temp.path);
  mud::Command command;
  command.program = "./tool";
  command.args = {"--child", "run_actions", "self"};
  command.cwd = temp.path / "other";
  auto captured = mud::capture(command);
  mud::Result<int> ran = 0;
  const std::string out = test::capture_fd(STDOUT_FILENO, [&] { ran = mud::run(command); });
  fs::current_path(before);

  REQUIRE(captured.has_value());
  CHECK(fs::equivalent(captured->out.substr(0, captured->out.size() - 1), temp.path / "tool.exe"));
  REQUIRE(ran.has_value());
  CHECK(out == captured->out);
}

TEST_CASE("capture with tee_to_stderr copies both streams to stderr and still captures them") {
  mud::Command command = script({"out=out", "err=err", "exit=3"});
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
  mud::Command quiet = script({"out=out", "err=err"});
  const std::string silent =
      test::capture_fd(STDERR_FILENO, [&] { result = mud::capture(quiet); });
  REQUIRE(result.has_value());
  CHECK(silent.empty());
}

namespace {

// Captures with tee_to_stderr a script that prints, waits for the file args[0], and prints
// again. Its stderr is the test's pipe.
TEST_CHILD(tee_live) {
  mud::Command command = script({"out=live-out\n", "wait=" + args.at(0), "err=after-err\n"});
  command.tee_to_stderr = true;
  auto captured = mud::capture(command);
  return captured && captured->exit_code == 0 && captured->out == "live-out\n" &&
                 captured->err == "after-err\n"
             ? 0
             : 1;
}

TEST_CHILD(tee_busy) {
  mud::Command command =
      script({"outn=200000:o", "errn=200000:e", "outn=200000:o", "errn=200000:e"});
  command.tee_to_stderr = true;
  auto captured = mud::capture(command);
  const auto all = [](const std::string& text, char c) {
    return std::all_of(text.begin(), text.end(), [&](char x) { return x == c; });
  };
  const bool ok = captured && captured->exit_code == 0 && captured->out.size() == 400000 &&
                  captured->err.size() == 400000 && all(captured->out, 'o') &&
                  all(captured->err, 'e');
  return ok ? 0 : 1;
}

} // namespace

TEST_CASE("capture with tee_to_stderr streams output live before the child exits") {
  test::Watchdog watchdog;
  test::TempDir temp;
  const fs::path gate = temp.path / "gate";
  test::Child::Options options;
  options.merge_stderr = true;
  test::Child runner("tee_live", {gate.string()}, options);
  REQUIRE(runner.started());

  std::string before;
  while (before.find("live-out\n") == std::string::npos) {
    const char byte = runner.receive();
    if (byte == 0) {
      break;
    }
    before += byte;
  }
  // Only release the grandchild after seeing its output live on stderr.
  CHECK(before == "live-out\n");
  test::put(gate, "");
  CHECK(runner.receive_all() == "after-err\n");
  CHECK(runner.wait());
}

TEST_CASE("capture with tee_to_stderr does not deadlock when both streams are busy") {
  test::Watchdog watchdog;
  test::Child::Options options;
  options.merge_stderr = true;
  test::Child runner("tee_busy", {}, options);
  REQUIRE(runner.started());
  const std::string all = runner.receive_all();
  CHECK(std::count(all.begin(), all.end(), 'o') == 400000);
  CHECK(std::count(all.begin(), all.end(), 'e') == 400000);
  CHECK(all.size() == 800000);
  CHECK(runner.wait());
}

#endif // _WIN32
