// What the command files of the cli module share: one function per command or per piece of
// text, called by the dispatch in cli.cpp. Rules: docs/contracts/cli.md. No other module
// includes this.
#pragma once
#include <string>
#include <string_view>

namespace mud::cli {

// The text of AGENTS.md for a new project (cli.md, `mud new` and `mud init`): for a project of
// mud's own layout, or for a wrapped one whose CMake files are its own.
std::string agents_text(std::string_view name, bool wrapped);

} // namespace mud::cli
