#pragma once

#include <string>

namespace core {

// Writes a line, and returns how many there were.
int log(const std::string& text);

// The engine's version and the commit it was built from.
std::string version();

}  // namespace core
