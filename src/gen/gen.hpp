// Package -> text of the generated CMake files. Rules: docs/contracts/generated-cmake.md.
#pragma once
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "model/package.hpp"

namespace mud {

struct Generated {
  // File name relative to `.mud/gen/` -> content. "CMakeLists.txt" (native mode) or
  // "mud-targets.cmake" (wrapped mode), and "mud-deps.cmake" when the package has dependencies.
  std::map<std::string, std::string> files;
};

// What the project's dependencies export. Filled by driver from deps' LinkPlan, field for field.
struct DependencyLinks {
  struct Find {
    std::string name;
    bool module_mode = false;
    std::vector<std::string> components = {}; // asked for with COMPONENTS when not empty
  };
  std::vector<Find> finds;
  std::vector<std::string> targets;
  std::vector<std::string> dev_targets;
};

// For an open build, before the text of the file below: the `include` and `lib` folders of the
// store entries `prefixes` before the compiler's and the linker's own, so that a header or a
// library the project names without a folder is a dependency's and not the machine's. Folders that
// do not exist are left out; empty when none is left.
std::string search_first_text(const std::vector<std::filesystem::path>& prefixes);

// Wrapped mode (docs/contracts/wrapped.md): the file included after the project's first
// project() call, in .mud/gen, and the file in the build directory where it reports a replaced
// toolchain file (the message on the first line, the help on the second).
inline constexpr std::string_view wrapped_file = "mud-targets.cmake";
inline constexpr std::string_view wrapped_error_file = "mud-error.txt";
inline constexpr std::string_view wrapped_toolchain_help =
    "remove the line that sets CMAKE_TOOLCHAIN_FILE, or guard it with "
    "`if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)`: mud's toolchain file chooses the compiler and "
    "where packages are found";

// Pure: same input, same bytes. Reads no files, starts no processes, cannot fail
// (everything that can be wrong with a package is rejected by resolve_package).
Generated generate(const Package& package, const DependencyLinks& links = {});

// A native package built as another project's dependency (generated-cmake.md, "A package built
// as a dependency"): its library alone, static unless header-only, with install rules and an
// exported CMake package `<name>` whose config file looks up `links.finds` with
// find_dependency. Executables, tests and dev-dependencies are left out. The files are
// "CMakeLists.txt", "<name>-config.cmake" and, with dependencies, "mud-deps.cmake"; the
// configure passes the package's folder as MUD_PROJECT_DIR. The package must have a library.
Generated generate_installable(const Package& package, const DependencyLinks& links = {});

} // namespace mud
