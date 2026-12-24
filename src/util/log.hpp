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

// A line about what a tool does, such as the step a build is at. Its caller asks for the verbosity.
void say(std::string_view text);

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
  explicit ToolPrinter(std::FILE* to = stderr);
  void write(std::string_view text);
  // After the last piece, and before a line of mud's own in between: ends a colour left on.
  void finish();

private:
  void show(const std::string& text);

  std::FILE* to_;
  bool as_it_is_;
  ToolText text_;
};

// The same for output that was kept: its stdout, which goes to `out`, then its stderr.
void print_tool_output(const Captured& output, std::FILE* out = stderr);

// Captures `command` and prints its output on stderr as it arrives. The build of a project is
// shown by BuildOutput instead (util/build_output.hpp).
Result<Captured> capture_and_print(Command command);

// The width of the terminal stderr is, in columns; nothing when stderr is not a terminal.
std::optional<std::size_t> terminal_columns();

// A line that is written over by the next one, and gone before anything else mud says: how far a
// long step is. Shortened in the middle to the terminal's width; empty text takes it away. Only on
// a terminal, and neither when quiet nor when verbose. Its control characters are written out too.
void progress(std::string_view text);
// Whether progress() shows anything.
bool shows_progress();

// While one exists, warnings are kept, and said when it goes, or before an error: what is said
// before a long build has scrolled away when it ends. With --verbose they are said at once.
class HeldWarnings {
public:
  HeldWarnings();
  ~HeldWarnings();
  HeldWarnings(const HeldWarnings&) = delete;
  HeldWarnings& operator=(const HeldWarnings&) = delete;
};
// Says those kept so far.
void say_held_warnings();

// Whether what mud writes to stderr may be coloured: a terminal, and NO_COLOR unset.
bool colour_allowed();

// "error: <message>" and, when present, "  help: <help>". Always shown.
void print_error(const Error& error);

} // namespace mud
