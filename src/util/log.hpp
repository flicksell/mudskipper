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

// Whether what mud writes to stderr may be coloured: a terminal, and NO_COLOR unset.
bool colour_allowed();

// "error: <message>" and, when present, "  help: <help>". Always shown.
void print_error(const Error& error);

} // namespace mud
