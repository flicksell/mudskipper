// Everything mud prints goes through here: what it says about itself to stderr, what it was asked
// for to stdout, and the output of the tools it runs. What reaches a terminal of text that comes
// from elsewhere is decided here too. See docs/contracts/cli.md, "Output".
#pragma once
#include <cstddef>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>

#include "util/process.hpp"
#include "util/result.hpp"
#include "util/terminal_text.hpp"

namespace mud {

enum class Verbosity { quiet, normal, verbose };

void set_verbosity(Verbosity verbosity);
Verbosity verbosity();

// "   Compiling game v0.1.0": verb right-aligned to 12 columns. Hidden when quiet.
void status(std::string_view verb, std::string_view text);

// Shown only with --verbose.
void detail(std::string_view text);

// "warning: <message>". Hidden when quiet.
void warning(std::string_view message);

// What the user asked for, on stdout, whole lines. Its control characters are written out
// (plain_text), as in every line above.
void print(std::string_view text);

// Prints the output of a tool as it arrives, without what may do more to a terminal than colour
// the text (ToolText); with --verbose on a terminal, as it is.
class ToolPrinter {
public:
  // `ninja`: a build whose output mud keeps, so that it is not Ninja's terminal. Ninja then prints
  // a line per step ("[3/10] Building C object a.o"), and on a terminal each is written over the
  // one before, as Ninja does there itself, shortened in the middle to the terminal's width.
  explicit ToolPrinter(std::FILE* to = stderr, bool ninja = false);
  void write(std::string_view text);
  void finish(); // once, after the last piece

private:
  void show(std::string_view text);
  void line(std::string_view text);

  std::FILE* to_;
  bool as_it_is_;
  ToolText text_;
  std::optional<std::size_t> columns_; // set for Ninja on a terminal
  std::string partial_;
  std::size_t status_width_ = 0; // of the status line on the screen; 0 when there is none
};

// The same for output that was kept: its stdout, which goes to `out`, then its stderr.
void print_tool_output(const Captured& output, std::FILE* out = stderr);

// Captures `command` and prints its output on stderr as it arrives; `ninja` as for ToolPrinter.
Result<Captured> capture_and_print(Command command, bool ninja = false);

// The width of the terminal stderr is, in columns; nothing when stderr is not a terminal.
std::optional<std::size_t> terminal_columns();

// Whether what mud writes to stderr may be coloured: a terminal, and NO_COLOR unset.
bool colour_allowed();

// "error: <message>" and, when present, "  help: <help>". Always shown.
void print_error(const Error& error);

} // namespace mud
