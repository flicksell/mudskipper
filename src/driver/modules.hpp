// pkg-config modules for the libraries of a build that install no `.pc` file, so that a project
// that asks pkg-config for one gets the store's copy. Rules: docs/contracts/wrapped.md,
// "pkg-config modules of a library that installs none".
#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "deps/deps.hpp"
#include "index/index.hpp"
#include "intercept/intercept.hpp"
#include "util/result.hpp"

namespace mud {

// The module names projects ask for `package` by: its name with and without `lib`, each plain and
// with the version endings distributions add (lua5.4, lua-5.4, lua54, opencv4), and those the
// table of what entries install has for it.
std::vector<std::string> module_names(const std::string& package, const std::string& version,
                                      const std::vector<Installs>& installs);

// Whether a CMake file asks pkg-config for anything.
bool asks_pkg_config(std::string_view cmake_text);

// The text of the `.pc` file of an entry at `prefix`, from what CMake compiles and links a program
// with that links the library: values of a build.ninja.
struct ModuleUse {
  std::string defines;
  std::string includes;
  std::string link_path;
  std::string link_libraries;
};
std::string module_text(const std::string& package, const std::string& version,
                        const std::filesystem::path& prefix, const ModuleUse& use);

struct ModuleRequest {
  std::filesystem::path folder;          // where the files go; what was there is replaced
  std::filesystem::path cmake;
  std::filesystem::path ninja;
  std::filesystem::path hook_file;
  HookState hook;                        // the isolated one of the graph
  std::map<std::string, std::string> environment;
  std::vector<std::string> arguments;    // more of the configure: build type, toolchain file
  std::string inputs;                    // what else the result depends on: the compiler
};
// Writes the files of every library of `graph` that installs none. False when there is none. The
// work is done once for the same libraries and `inputs`. A library CMake cannot describe gets no
// file, and a warning.
Result<bool> write_modules(const Graph& graph, const ModuleRequest& request);

} // namespace mud
