// Where a program with windows starts on Windows (docs/contracts/generated-cmake.md, "A program with
// windows").
#pragma once
#include <functional>
#include <string>

#include "model/package.hpp"

namespace mud {

// Fills in `windows_entry` of the programs with `gui`, by what their sources and the library's define.
// `read` gives a file's text.
void find_entry_points(Package& package, const std::function<std::string(const std::string&)>& read);

} // namespace mud
