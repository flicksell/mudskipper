#include "doctest/doctest.h"

#include <algorithm>
#include <cstdlib>
#include <optional>
#include <string>

#ifndef _WIN32
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#endif

#include "test_support.hpp"
#include "util/build_output.hpp"
#include "util/log.hpp"

namespace {

// Sets the verbosity for one test and puts the default back afterwards.
struct ScopedVerbosity {
  explicit ScopedVerbosity(mud::Verbosity verbosity) { mud::set_verbosity(verbosity); }
  ~ScopedVerbosity() { mud::set_verbosity(mud::Verbosity::normal); }
};

template <class Body> std::string stderr_of(Body&& body) {
  return test::capture_fd(STDERR_FILENO, body);
}

// Runs `body` with stderr connected to a terminal and returns what the terminal received, up to
// `lines` lines. Returns nothing when the machine has no pseudo-terminals to give out.
template <class Body> std::optional<std::string> terminal_stderr_of(int lines, Body&& body) {
#ifdef _WIN32
  // Windows has no pseudo-terminal to hand out short of a ConPTY, which this does not set up.
  (void)lines;
  (void)body;
  return std::nullopt;
#else
  const int master = posix_openpt(O_RDWR | O_NOCTTY);
  if (master < 0) {
    return std::nullopt;
  }
  const char* name = nullptr;
  int terminal = -1;
  if (grantpt(master) == 0 && unlockpt(master) == 0 && (name = ptsname(master)) != nullptr) {
    terminal = open(name, O_RDWR | O_NOCTTY);
  }
  if (terminal < 0) {
    close(master);
    return std::nullopt;
  }

  std::fflush(nullptr);
  const int saved = dup(STDERR_FILENO);
  dup2(terminal, STDERR_FILENO);
  body();
  std::fflush(nullptr);
  dup2(saved, STDERR_FILENO);
  close(saved);

  std::string received;
  char buffer[4096];
  pollfd waiting = {master, POLLIN, 0};
  while (std::count(received.begin(), received.end(), '\n') < lines &&
         poll(&waiting, 1, 5000) > 0) {
    const ssize_t count = read(master, buffer, sizeof buffer);
    if (count <= 0) {
      break;
    }
    received.append(buffer, static_cast<std::size_t>(count));
  }
  close(terminal);
  close(master);
  return received;
#endif
}

} // namespace

TEST_CASE("verbosity defaults to normal and can be changed") {
  CHECK(mud::verbosity() == mud::Verbosity::normal);
  {
    ScopedVerbosity quiet(mud::Verbosity::quiet);
    CHECK(mud::verbosity() == mud::Verbosity::quiet);
  }
  {
    ScopedVerbosity verbose(mud::Verbosity::verbose);
    CHECK(mud::verbosity() == mud::Verbosity::verbose);
  }
}

TEST_CASE("status right-aligns the verb to 12 columns") {
  CHECK(stderr_of([] { mud::status("Building", "game v0.1.0 (dev)"); }) ==
        "    Building game v0.1.0 (dev)\n");
  CHECK(stderr_of([] { mud::status("Downloading", "cmake 4.5.1"); }) ==
        " Downloading cmake 4.5.1\n");
  CHECK(stderr_of([] { mud::status("Finished", "dev in 1.24s"); }) ==
        "    Finished dev in 1.24s\n");
  CHECK(stderr_of([] { mud::status("Twelve chars", "text"); }) == "Twelve chars text\n");
  CHECK(stderr_of([] { mud::status("Longer than twelve", "text"); }) ==
        "Longer than twelve text\n");
}

TEST_CASE("status writes to stderr only") {
  const std::string out = test::capture_fd(STDOUT_FILENO, [] {
    const std::string err = stderr_of([] {
      mud::status("Running", "something");
      mud::print_error(mud::fail("something failed", "try again").error());
    });
    CHECK_FALSE(err.empty());
  });
  CHECK(out.empty());
}

TEST_CASE("status is hidden when quiet and detail is shown only when verbose") {
  const auto both = [] {
    mud::status("Building", "game");
    mud::detail("cmake --build .mud/build/dev");
  };
  CHECK(stderr_of(both) == "    Building game\n");
  {
    ScopedVerbosity quiet(mud::Verbosity::quiet);
    CHECK(stderr_of(both).empty());
  }
  {
    ScopedVerbosity verbose(mud::Verbosity::verbose);
    CHECK(stderr_of(both) == "    Building game\ncmake --build .mud/build/dev\n");
  }
}

TEST_CASE("warning prints one line and is hidden when quiet") {
  const auto warn = [] { mud::warning("`curl` was given `zlib`, which is a guess"); };
  CHECK(stderr_of(warn) == "warning: `curl` was given `zlib`, which is a guess\n");
  CHECK(stderr_of([] { mud::warning(""); }) == "warning: \n");
  {
    ScopedVerbosity verbose(mud::Verbosity::verbose);
    CHECK(stderr_of(warn) == "warning: `curl` was given `zlib`, which is a guess\n");
  }
  {
    ScopedVerbosity quiet(mud::Verbosity::quiet);
    CHECK(stderr_of(warn).empty());
  }
  CHECK(test::capture_fd(STDOUT_FILENO, [&] { CHECK_FALSE(stderr_of(warn).empty()); }).empty());
}

TEST_CASE("print_error prints the message and, when present, the help line") {
  CHECK(stderr_of([] {
          mud::print_error(mud::fail("no compiler found", "xcode-select --install").error());
        }) == "error: no compiler found\n  help: xcode-select --install\n");
  CHECK(stderr_of([] { mud::print_error(mud::fail("the build failed", "").error()); }) ==
        "error: the build failed\n");

  ScopedVerbosity quiet(mud::Verbosity::quiet); // errors are always shown
  CHECK(stderr_of([] { mud::print_error(mud::fail("the build failed", "").error()); }) ==
        "error: the build failed\n");
}

TEST_CASE("colour is used only on a terminal without NO_COLOR") {
  const auto all = [] {
    mud::status("Building", "game");
    mud::warning("it is a guess");
    mud::print_error(mud::fail("it failed", "fix it").error());
  };

  std::optional<std::string> coloured;
  {
    test::ScopedEnv no_color("NO_COLOR", std::nullopt);
    coloured = terminal_stderr_of(4, all);
    // Not a terminal: plain, whatever the environment says.
    CHECK(stderr_of(all) ==
          "    Building game\nwarning: it is a guess\nerror: it failed\n  help: fix it\n");
  }
  if (!coloured) {
    MESSAGE("no pseudo-terminal available: colour on a terminal was not checked");
    return;
  }
  // A terminal turns each "\n" into "\r\n".
  CHECK(*coloured == "    \x1b[1;32mBuilding\x1b[0m game\r\n"
                     "\x1b[1;33mwarning\x1b[0m: it is a guess\r\n"
                     "\x1b[1;31merror\x1b[0m: it failed\r\n"
                     "  help: fix it\r\n");

  for (const char* value : {"1", ""}) { // set to anything, even empty, disables colour
    CAPTURE(value);
    test::ScopedEnv no_color("NO_COLOR", value);
    auto plain = terminal_stderr_of(4, all);
    REQUIRE(plain.has_value());
    CHECK(*plain ==
          "    Building game\r\nwarning: it is a guess\r\nerror: it failed\r\n  help: fix it\r\n");
  }
}

TEST_CASE("held warnings are said when they are let go, or before an error") {
  CHECK(stderr_of([] {
          {
            const mud::HeldWarnings held;
            mud::warning("one");
            mud::status("Building", "x");
          }
          mud::warning("two");
        }) == "    Building x\nwarning: one\nwarning: two\n");
  CHECK(stderr_of([] {
          const mud::HeldWarnings held;
          mud::warning("one");
          mud::print_error(mud::Error{"no", {}, 1});
        }) == "warning: one\nerror: no\n");
}

TEST_CASE("progress is shown on a terminal only, and is gone before the next line") {
  CHECK(stderr_of([] {
          mud::progress("1 of 2");
          mud::status("Building", "x");
        }) == "    Building x\n");
  const auto seen = terminal_stderr_of(1, [] {
    mud::progress("1 of 2 https://me:secret@example.com/x");
    mud::status("Building", "x");
  });
  if (seen) {
    CHECK(seen->find("1 of 2") != std::string::npos);
    CHECK(seen->find("secret") == std::string::npos);
    CHECK(seen->find("1 of 2") < seen->find("Building"));
    CHECK(seen->rfind("1 of 2") == seen->find("1 of 2"));
  }
}

TEST_CASE("what comes from a project's files or a tool does nothing to the terminal") {
  const std::string evil = "x\x1b[2K\x1b]0;title\x07";
  const std::string shown = "x\\x1b[2K\\x1b]0;title\\x07";
  CHECK(stderr_of([&] {
          mud::status("Fetching", evil);
          mud::warning(evil);
          mud::print_error(mud::Error{evil, evil, 1});
        }) == "    Fetching " + shown + "\nwarning: " + shown + "\nerror: " + shown + "\n  help: " +
                  shown + "\n");
  CHECK(test::capture_fd(STDOUT_FILENO, [&] { mud::print(evil + "\n"); }) == shown + "\n");
  CHECK(stderr_of([&] {
          mud::print_tool_output(mud::Captured{1, evil + " \x1b[31mred\x1b[0m\n", evil + "\n"});
        }) == "x \x1b[31mred\x1b[0m\nx\n");
  {
    // With --verbose too, where it is not a terminal.
    const ScopedVerbosity verbose(mud::Verbosity::verbose);
    CHECK(stderr_of([&] {
            mud::detail(evil);
            mud::print_tool_output(mud::Captured{1, evil + "\n", ""});
          }) == shown + "\nx\n");
    // On one the output of a tool is what the user asked to see.
    const auto seen = terminal_stderr_of(
        1, [&] { mud::print_tool_output(mud::Captured{1, evil + "\n", ""}); });
    if (seen) {
      CHECK(seen->starts_with(evil));
    }
  }
  const auto seen =
      terminal_stderr_of(1, [&] { mud::print_tool_output(mud::Captured{1, evil + "\n", ""}); });
  if (seen) {
    CHECK(seen->starts_with("x\r\n"));
  }
  // The line that is written over, and the step of a build that is shown there.
  const auto steps = terminal_stderr_of(3, [&] {
    mud::progress(evil + "\nnext");
    mud::BuildOutputOptions options;
    options.terminal = true;
    mud::BuildOutput build(options);
    build.write("\r[1/1] Building " + evil + "\x1b[K\nFAILED: " + evil + " \ncommand\n" + evil + "\n");
    build.finish();
    mud::say("end");
  });
  if (steps) {
    CHECK(steps->find('\x1b') == std::string::npos);
    CHECK(steps->find('\x07') == std::string::npos);
    CHECK(steps->find(shown + " next") != std::string::npos);
    CHECK(steps->find("[1/1] Building " + shown) != std::string::npos);
    CHECK(steps->find("FAILED: " + shown + "\r\nx\r\n") != std::string::npos);
  }
}
