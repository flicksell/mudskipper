// Package -> text of the generated CMake files. Rules: docs/contracts/generated-cmake.md.
#pragma once
#include <map>
#include <string>
#include <vector>

#include "model/package.hpp"

namespace mud {

struct Generated {
  // File name relative to `.mud/gen/` -> content. "CMakeLists.txt", and "mud-deps.cmake" when the
  // package has dependencies.
  std::map<std::string, std::string> files;
};

// What the project's dependencies export. Filled by driver from deps' LinkPlan, field for field.
struct DependencyLinks {
  struct Find {
    std::string name;
    bool module_mode = false;
  };
  std::vector<Find> finds;
  std::vector<std::string> targets;
  std::vector<std::string> dev_targets;
};

// Pure: same input, same bytes. Reads no files, starts no processes, cannot fail
// (everything that can be wrong with a package is rejected by resolve_package).
Generated generate(const Package& package, const DependencyLinks& links = {});

} // namespace mud
