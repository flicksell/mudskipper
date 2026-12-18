#include "util/log.hpp"

#include <cstddef>
#include <cstdio>
#include <string>
#include <utility>

#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

#include "util/fs.hpp"

namespace mud {
namespace {

Verbosity current_verbosity = Verbosity::normal;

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

// One write per line, so that lines do not interleave with a child's output.
void write_line(std::string line) {
  line += '\n';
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

void set_verbosity(Verbosity verbosity) { current_verbosity = verbosity; }

Verbosity verbosity() { return current_verbosity; }

void status(std::string_view verb, std::string_view text) {
  if (current_verbosity == Verbosity::quiet) {
    return;
  }
  constexpr std::size_t verb_width = 12;
  std::string line(verb.size() < verb_width ? verb_width - verb.size() : 0, ' ');
  line.append(coloured(verb, bold_green)).append(" ").append(text);
  write_line(std::move(line));
}

void detail(std::string_view text) {
  if (current_verbosity == Verbosity::verbose) {
    write_line(std::string(text));
  }
}

void warning(std::string_view message) {
  if (current_verbosity == Verbosity::quiet) {
    return;
  }
  write_line(coloured("warning", bold_yellow).append(": ").append(message));
}

void print_error(const Error& error) {
  write_line(coloured("error", bold_red) + ": " + error.message);
  if (!error.help.empty()) {
    write_line("  help: " + error.help);
  }
}

} // namespace mud
