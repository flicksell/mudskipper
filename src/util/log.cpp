#include "util/log.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <io.h>
#include <windows.h>

#include "util/win32.hpp"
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

bool is_terminal(std::FILE* file) {
#ifdef _WIN32
  return _isatty(_fileno(file)) != 0;
#else
  return isatty(fileno(file)) != 0;
#endif
}

bool use_colour() {
  if (!is_terminal(stderr) || get_env("NO_COLOR")) {
    return false;
  }
#ifdef _WIN32
  return win32::read_escape_sequences(); // each time: a program that ran may have set it back
#else
  return true;
#endif
}

void write(std::string_view text, std::FILE* to) {
  // Nothing useful can be done when it cannot be written to.
  (void)!std::fwrite(text.data(), 1, text.size(), to);
  std::fflush(to);
}

// Whether what a tool prints goes to `to` as it is: a terminal its user asked to see it on.
bool passed_through(std::FILE* to) {
  return current_verbosity == Verbosity::verbose && is_terminal(to);
}

// One write per line, so that lines do not interleave with a child's output. Everything mud says
// goes through here: `start` is mud's own, with its colours; `text` may hold what a project's
// files or a tool say, so its control characters are written out, and a URL in it is shown
// without its user name and password.
void write_line(std::string_view start, std::string_view text) {
  const std::lock_guard lock(writing);
  progress({});
  write(std::string(start) + plain_text(without_credentials(text)) + '\n', stderr);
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
  if (!is_terminal(stderr)) return std::nullopt;
  CONSOLE_SCREEN_BUFFER_INFO info;
  if (!GetConsoleScreenBufferInfo(GetStdHandle(STD_ERROR_HANDLE), &info)) return std::nullopt;
  return static_cast<std::size_t>(info.srWindow.Right - info.srWindow.Left + 1);
#else
  if (!is_terminal(stderr)) return std::nullopt;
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
  std::string start(verb.size() < verb_width ? verb_width - verb.size() : 0, ' ');
  start.append(coloured(verb, bold_green)).append(" ");
  write_line(start, text);
}

void say(std::string_view text) { write_line("", text); }

void detail(std::string_view text) {
  if (current_verbosity == Verbosity::verbose) {
    write_line("", text);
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
  std::string shown = plain_text(without_credentials(text));
  std::ranges::replace_if(shown, [](char c) { return c == '\n' || c == '\t'; }, ' ');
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
  write(out, stderr);
}

HeldWarnings::HeldWarnings() { ++holding; }

HeldWarnings::~HeldWarnings() {
  if (--holding == 0) {
    say_held_warnings();
  }
}

void say_held_warnings() {
  for (const std::string& message : std::exchange(held, {})) {
    write_line(coloured("warning", bold_yellow).append(": "), message);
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
  write_line(coloured("warning", bold_yellow).append(": "), message);
}

void print_error(const Error& error) {
  say_held_warnings();
  write_line(coloured("error", bold_red) + ": ", error.message);
  if (!error.help.empty()) {
    write_line("  help: ", error.help);
  }
}

void print(std::string_view text) { write(plain_text(text), stdout); }

ToolPrinter::ToolPrinter(std::FILE* to) : to_(to), as_it_is_(passed_through(to)) {}

void ToolPrinter::write(std::string_view text) { show(as_it_is_ ? std::string(text) : text_.next(text)); }

void ToolPrinter::finish() { show(text_.end()); }

void ToolPrinter::show(const std::string& text) {
  if (text.empty()) {
    return;
  }
  const std::lock_guard lock(writing);
  progress({});
  mud::write(text, to_);
}

void print_tool_output(const Captured& output, std::FILE* out) {
  for (const auto& [text, to] : {std::pair{&output.out, out}, std::pair{&output.err, stderr}}) {
    ToolPrinter printer(to);
    printer.write(*text);
    printer.finish();
  }
}

Result<Captured> capture_and_print(Command command) {
  if (passed_through(stderr)) {
    command.tee_to_stderr = true;
    return capture(command);
  }
  ToolPrinter printer;
  command.on_output = [&](std::string_view text) { printer.write(text); };
  auto captured = capture(command);
  printer.finish();
  end_if_interrupted();
  return captured;
}

} // namespace mud
