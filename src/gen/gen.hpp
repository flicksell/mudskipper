// Package -> text of the generated CMake files. Rules: docs/contracts/generated-cmake.md.
#pragma once
#include <map>
#include <string>

#include "model/package.hpp"

namespace mud {

struct Generated {
  // File name relative to `.mud/gen/` -> content. M0 produces "CMakeLists.txt" only.
  std::map<std::string, std::string> files;
};

// Pure: same input, same bytes. Reads no files, starts no processes, cannot fail
// (everything that can be wrong with a package is rejected by resolve_package).
Generated generate(const Package& package);

} // namespace mud
