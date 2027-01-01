// Package -> text of the generated CMake files. Rules: docs/contracts/generated-cmake.md.
#pragma once
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "model/package.hpp"
#include "util/names.hpp"

namespace mud {

struct Generated {
  // File name relative to `.mud/gen/` -> content. "CMakeLists.txt" (native mode) or
  // "mud-targets.cmake" (wrapped mode), and "mud-deps.cmake" when the package has dependencies,
  // in a folder named after DependencyLinks::profile when that is set.
  std::map<std::string, std::string> files;
};

// A library that mud does not build, as mud-deps.cmake asks for it (generated-cmake.md, "Libraries
// that `mud` does not build"). It is linked as machine_target(name).
struct UnbuiltLink {
  std::string name;
  bool dev = false;
  // One that is installed. CMake packages, of which the first that is there counts, and failing that
  // pkg-config modules, all of them; or libraries by name.
  std::vector<std::string> finds = {};
  std::vector<std::string> components = {};
  std::vector<std::string> targets = {}; // that mud.toml names
  std::vector<std::string> known = {};   // that the index names
  std::map<std::string, std::string> find_variables = {};
  std::vector<std::string> modules = {};
  std::vector<std::string> libraries = {};
  // A prebuilt one: its folder, absolute, given to the configure as prebuilt_variable(name), and
  // relative to it the header folders and the files to link.
  std::filesystem::path folder = {};
  std::vector<std::string> include = {};
  std::vector<std::string> files = {};
};
std::string machine_target(std::string_view name);
std::string prebuilt_variable(std::string_view name);

// The variables in which mud-machine.cmake looks libraries up by name start so.
inline constexpr std::string_view machine_library_prefix = "MUD_FOUND_";
// The file that finds these libraries, beside mud-deps.cmake.
inline constexpr std::string_view machine_file = "mud-machine.cmake";
// Beside the generated CMakeLists.txt of a package with a script: what compiles a source once that
// build.cmake adds too. It writes the second file in the folder of the package's build, one source a
// line, relative to the package.
inline constexpr std::string_view sources_file = "mud-sources.cmake";
inline constexpr std::string_view twice_file = "mud-sources-twice.txt";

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
  std::vector<UnbuiltLink> unbuilt = {}; // whose targets are in the lists above
  // The profile these are for, when the manifest says `by_profile`; else empty.
  std::string profile = {};
};

// Before the text of the file below: the `include` and `lib` folders of the
// store entries `prefixes` before the compiler's and the linker's own, so that a header or a
// library the project names without a folder is a dependency's and not the machine's. Folders that
// do not exist are left out; empty when none is left.
std::string search_first_text(const std::vector<std::filesystem::path>& prefixes,
                              const std::vector<std::filesystem::path>& needed = {});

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
// `work_dir`: the folder relative to the project whose `gen` holds the files (generated-cmake.md,
// "Files in the project").
Generated generate(const Package& package, const DependencyLinks& links = {},
                   std::string_view work_dir = names::project_dir);

// One member of a workspace (docs/contracts/workspace.md, "The generated build").
struct GeneratedMember {
  std::string dir; // its folder, relative to the workspace's root; "." for the root itself
  Package package;
  // What its targets link: the libraries of the members it uses, then packages of the store.
  std::vector<std::string> targets;
  std::vector<std::string> dev_targets; // what its tests link in addition
};
// The folder below .mud/gen, and below the build folder, that holds the member's part.
std::string member_part(std::string_view name);

// The members of a workspace as one CMake project: "CMakeLists.txt" with the project() and what
// the members share, "mud-deps.cmake" with the lookups of `links` when there are any, and
// "<member_part>/CMakeLists.txt" for each member. In the order given. With `links.profile`, when any
// member's manifest says `by_profile`, the lookups, and what each member links, are in files of that
// profile's.
Generated generate_workspace(const std::vector<GeneratedMember>& members,
                             const DependencyLinks& links,
                             std::string_view work_dir = names::project_dir);

// A native package built as another project's dependency (generated-cmake.md, "A package built
// as a dependency"): its library alone, static unless header-only, with install rules and an
// exported CMake package `<name>` whose config file looks up `links.finds` with
// find_dependency. Executables, tests and dev-dependencies are left out. The files are
// "CMakeLists.txt", "<name>-config.cmake" and, with dependencies, "mud-deps.cmake"; the
// configure passes the package's folder as MUD_PROJECT_DIR. The package must have a library.
Generated generate_installable(const Package& package, const DependencyLinks& links = {});

} // namespace mud
