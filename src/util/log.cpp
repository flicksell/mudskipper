#include "util/log.hpp"

#include <cstddef>
#include <cstdio>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <io.h>
#include <windows.h>
#else
#include <sys/ioctl.h>
#include <unistd.h>
#endif

#include "util/credentials.hpp"
#include "util/fs.hpp"

namespace mud {
namespace {

Verbosity current_verbosity = Verbosity::normal;

// Held while stderr is written to: progress() is also called from other threads.
std::recursive_mutex writing;
std::size_t progress_width = 0; // of the progress line on the screen; 0 when there is none

int holding = 0;
std::vector<std::string> held;

constexpr std::string_view bold_green = "\x1b[1;32m";
constexpr std::string_view bold_red = "\x1b[1;31m";
constexpr std::string_view bold_yellow = "\x1b[1;33m";
constexpr std::string_view reset = "\x1b[0m";

bool use_colour() {
#ifdef _WIN32
  const bool terminal = _isatty(_fileno(stderr)) != 0;
#else
  const bool terminal = isatty(STDERR_FILENO) != 0;
#endif
  return terminal && !get_env("NO_COLOR");
}

// One write per line, so that lines do not interleave with a child's output. Everything mud says
// goes through here, so a URL in it is shown without its user name and password.
void write_line(std::string_view text) {
  const std::lock_guard lock(writing);
  progress({});
  const std::string line = without_credentials(text) + '\n';
  // Nothing useful can be done when stderr cannot be written to.
  (void)!std::fwrite(line.data(), 1, line.size(), stderr);
  std::fflush(stderr);
}

std::string coloured(std::string_view text, std::string_view colour) {
  if (!use_colour()) {
    return std::string(text);
  }
  return std::string(colour).append(text).append(reset);
}

} // namespace

std::optional<std::size_t> terminal_columns() {
#ifdef _WIN32
  if (_isatty(_fileno(stderr)) == 0) return std::nullopt;
  CONSOLE_SCREEN_BUFFER_INFO info;
  if (!GetConsoleScreenBufferInfo(GetStdHandle(STD_ERROR_HANDLE), &info)) return std::nullopt;
  return static_cast<std::size_t>(info.srWindow.Right - info.srWindow.Left + 1);
#else
  if (isatty(STDERR_FILENO) == 0) return std::nullopt;
  winsize size{};
  if (ioctl(STDERR_FILENO, TIOCGWINSZ, &size) != 0 || size.ws_col == 0) return std::size_t{80};
  return static_cast<std::size_t>(size.ws_col);
#endif
}

bool colour_allowed() { return use_colour(); }

void set_verbosity(Verbosity verbosity) { current_verbosity = verbosity; }

Verbosity verbosity() { return current_verbosity; }

void status(std::string_view verb, std::string_view text) {
  if (current_verbosity == Verbosity::quiet) {
    return;
  }
  constexpr std::size_t verb_width = 12;
  std::string line(verb.size() < verb_width ? verb_width - verb.size() : 0, ' ');
  line.append(coloured(verb, bold_green)).append(" ").append(text);
  write_line(line);
}

void detail(std::string_view text) {
  if (current_verbosity == Verbosity::verbose) {
    write_line(text);
  }
}

bool shows_progress() {
  return current_verbosity == Verbosity::normal && terminal_columns().has_value();
}

void progress(std::string_view text) {
  const std::lock_guard lock(writing);
  if (text.empty() ? progress_width == 0 : !shows_progress()) {
    return;
  }
  const std::size_t columns = terminal_columns().value_or(80);
  const std::size_t width = columns > 1 ? columns - 1 : columns;
  std::string shown = without_credentials(text);
  if (shown.size() > width && width > 9) {
    const std::size_t head = (width - 3) / 2;
    shown = shown.substr(0, head) + "..." + shown.substr(shown.size() - (width - 3 - head));
  }
  // Blanks over what is left of a longer line, then the line again: no escape sequence.
  std::string out = "\r" + shown;
  if (shown.size() < progress_width) {
    out.append(progress_width - shown.size(), ' ');
    out += "\r" + shown;
  }
  progress_width = shown.size();
  (void)!std::fwrite(out.data(), 1, out.size(), stderr);
  std::fflush(stderr);
}

HeldWarnings::HeldWarnings() { ++holding; }

HeldWarnings::~HeldWarnings() {
  if (--holding == 0) {
    say_held_warnings();
  }
}

void say_held_warnings() {
  for (const std::string& message : std::exchange(held, {})) {
    write_line(coloured("warning", bold_yellow).append(": ").append(message));
  }
}

void warning(std::string_view message) {
  if (current_verbosity == Verbosity::quiet) {
    return;
  }
  if (holding > 0 && current_verbosity != Verbosity::verbose) {
    held.emplace_back(message);
    return;
  }
  write_line(coloured("warning", bold_yellow).append(": ").append(message));
}

void print_error(const Error& error) {
  say_held_warnings();
  write_line(coloured("error", bold_red) + ": " + error.message);
  if (!error.help.empty()) {
    write_line("  help: " + error.help);
  }
}

} // namespace mud
