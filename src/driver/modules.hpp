// The pkg-config modules mud writes for a build: for the libraries that install no `.pc` file, so
// that a project that asks pkg-config for one gets the store's copy, and copies of those whose own
// file leaves out what users of a static library link, or names a library that the linker of an open
// build would look for in the machine's folders. Rules: docs/contracts/wrapped.md, "pkg-config
// modules of a library that installs none" and "What a library's own `.pc` file calls private".
#pragma once

#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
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
// Where to find a library file under a name of its own: a folder and a name for `-l`. Nothing for
// one that the linker finds under the name it has.
using LinkNamer =
    std::function<std::optional<std::pair<std::filesystem::path, std::string>>(
        const std::filesystem::path& file)>;
std::string module_text(const std::string& package, const std::string& version,
                        const std::filesystem::path& prefix, const ModuleUse& use,
                        const LinkNamer& namer = {});

// The text of a copy of the `.pc` file `file`, whose text is `text`, as a project has to read it:
// what the file calls private is what everybody links, but for modules in `missing`, which nothing
// provides, and each `-l` that means a library file of the entries at `prefixes` is named as
// `namer` says. Nothing when that is the file itself.
std::optional<std::string> project_module(const std::string& text,
                                          const std::filesystem::path& file,
                                          const std::vector<std::filesystem::path>& prefixes,
                                          const std::set<std::string>& missing,
                                          const LinkNamer& namer);

struct ModuleRequest {
  std::filesystem::path folder;          // where the files go; what was there is replaced
  std::filesystem::path cmake;
  std::filesystem::path ninja;
  std::filesystem::path hook_file;
  HookState hook;                        // the isolated one of the graph
  std::map<std::string, std::string> environment;
  std::vector<std::string> arguments;    // more of the configure: build type, toolchain file
  std::string inputs;                    // what else the result depends on: the compiler
  // An open build: the entries whose lib folders the linker searches before the machine's. The
  // libraries of the others are named in the modules by copies in `<folder>/lib`, which the
  // linker has to search too (wrapped.md, "A library only the store needs").
  std::optional<std::vector<std::filesystem::path>> searched = std::nullopt;
};
// Writes the files of every library of `graph` that installs none, and a copy of each file that
// a project cannot read as it is (project_module). They go before the store's own in
// the search path. False when there is none. The work is done once for the same libraries and
// `inputs`. A library CMake cannot describe gets no file, and a warning.
Result<bool> write_modules(const Graph& graph, const ModuleRequest& request);

} // namespace mud
