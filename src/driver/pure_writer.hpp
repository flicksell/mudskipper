// The first mud.pure.toml and build.pure.cmake of a CMake project. Reads nothing.
// Rules: docs/contracts/pure.md, "`mud init --pure`".
#pragma once
#include <cstddef>
#include <functional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "driver/cmake_files.hpp"
#include "driver/description.hpp"

namespace mud {

// A library that the project uses and that its mud.toml does not name yet.
struct PureLibrary {
  std::string name;
  std::string entry; // what stands after `name = `
  bool dev = false;
};

struct PureInput {
  const BuildDescription* build = nullptr;
  std::string system;             // "linux": the one that `build` is for
  std::string name;               // of the package
  std::string version;
  std::vector<std::string> files; // of the project, sorted
  std::vector<ScriptCommand> commands; // of its CMake files
  // The tables of dependencies in its mud.toml, word for word, and the libraries to add to them.
  std::string dependencies = {};
  std::vector<PureLibrary> libraries = {};
  // Folders of libraries that `libraries` or the tables have by path: their targets are left out.
  std::set<std::string> vendored = {};
  // Whether what the project links by this name is one of its dependencies.
  std::function<bool(const std::string&)> is_dependency = {};
  std::function<std::string(const std::string& file)> read = {}; // of a file of the project
  std::function<std::string(const std::string& file)> read_built = {}; // of one of the build folder
};

struct PureFiles {
  std::string manifest;
  std::string script; // empty when there is nothing for it
  bool library = false;
  std::size_t programs = 0;
  std::size_t tests = 0;
  std::size_t dependencies = 0; // those of `libraries`
};

PureFiles write_pure(const PureInput& input);

// `text` as a string of mud.toml.
std::string toml_text(std::string_view text);

// Patterns of mud.toml that match every one of `wanted` and, beside them, only files of `elsewhere`:
// of `files` the source files. All sorted; the files themselves where no pattern fits. With
// `leave_out`, a pattern may also match a few other files, at most one for every four that are
// wanted: an entry that starts with `!`, after the patterns, leaves each out.
std::vector<std::string> source_patterns(const std::set<std::string>& wanted,
                                         const std::set<std::string>& elsewhere,
                                         const std::vector<std::string>& files, bool leave_out = false);

} // namespace mud
