// Internal to deps: the pure parts of the `sources` and `commands` builds. The engine gathers
// the files on disk and the tools, calls these, and runs what they return.
// Rules: docs/contracts/backends.md.
#pragma once
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "deps/deps.hpp"
#include "spec/spec.hpp"
#include "toolchain/toolchain.hpp"
#include "util/result.hpp"

namespace mud::deps {

// ---------------------------------------------------------------------------- sources

// A `sources` recipe applied to the files of one source folder.
struct SourcesLayout {
  std::string name;
  std::string version;          // empty: no version file
  std::filesystem::path root;   // the source folder, absolute
  std::vector<std::string> files;   // relative to root, sorted
  std::vector<std::string> include; // relative to root; "." for root itself
  // Each header to install, relative to root, with the folder under `include/` it goes to
  // ("" for `include/` itself). Sorted by header.
  std::vector<std::pair<std::string, std::string>> headers;
  std::vector<std::string> defines;
  std::vector<std::string> links;
  // The entry's other libraries (backends.md, "More libraries"), sorted by name; each without
  // a version or libraries of its own.
  std::vector<SourcesLayout> libraries;
  // From the recipe's `deps`, once they are built: the lookups that define their targets,
  // dependencies first, and the targets the main library links.
  std::vector<LinkPlan::Find> finds = {};
  std::vector<std::string> dep_targets = {};
};

// `files_on_disk` is list_files(root). Errors: a glob that matches no file, a header under no
// `include` folder, an `include` folder that holds no file.
Result<SourcesLayout> expand_sources(std::string_view name, std::string_view version,
                                     const SourcesRecipe& recipe, Os os,
                                     const std::filesystem::path& root,
                                     const std::vector<std::string>& files_on_disk);

// The text of the CMakeLists.txt mud writes for it.
std::string sources_cmakelists(const SourcesLayout& layout);

// Whether a `/`-separated path matches a glob: `*` and `?` within one folder, `**` any number
// of folders.
bool glob_match(std::string_view glob, std::string_view path);

// ---------------------------------------------------------------------------- commands

struct CompilerFlags {
  std::string cflags;
  std::string cxxflags;
  std::string ldflags;
};

// The flags of backends.md, "Flags", for a GNU-style compiler.
CompilerFlags profile_flags(const Profile& profile);

// Each argument of `command` with its placeholders replaced by `values`.
Result<std::vector<std::string>> expand_command(const CommandsRecipe::Command& command,
                                                const std::map<std::string, std::string>& values);

// The help for a missing tool: the command that installs it on `os` (on Linux by the
// distribution `os_release` names). `from_machine` is the [cmake] line that leaves the lookup to
// the machine (`from-machine = ["BISON"]`), for a configure's lookup, which on macOS and Linux
// sees only /usr/bin and /bin; empty when the user's PATH is searched (a `commands` recipe's
// `tools`). On Windows every search reads the user's PATH, and it is not used.
std::string tool_install_help(std::string_view tool, Os os, std::string_view os_release,
                              std::string_view from_machine);

// The same for a tool a dependency's configure requires. It sees only /usr/bin and /bin on macOS
// and Linux, and no [cmake] line changes that: for a tool the Xcode command line tools do not
// have, the help is to switch off what needs it.
std::string dependency_tool_help(std::string_view tool, Os os, std::string_view os_release);

// ---------------------------------------------------------------------------- the key

// The `build` member of the build key, as canonical JSON: the recipe as written, and for
// `commands` each tool's identity (`tool_ids`: name -> "<path> sha256:<16>"). Empty for a
// CMake build.
std::string recipe_json(const Settings& settings,
                        const std::map<std::string, std::string>& tool_ids);

} // namespace mud::deps
