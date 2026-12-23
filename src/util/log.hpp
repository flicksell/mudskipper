// Status output. Everything mud prints about itself goes to stderr; see docs/contracts/cli.md.
#pragma once
#include <cstddef>
#include <optional>
#include <string_view>

#include "util/result.hpp"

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

// The width of the terminal stderr is, in columns; nothing when stderr is not a terminal.
std::optional<std::size_t> terminal_columns();

// A line that is written over by the next one, and gone before anything else mud says: how far a
// long step is. Shortened in the middle to the terminal's width; empty text takes it away. Only on
// a terminal, and neither when quiet nor when verbose.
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
