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
  bool shared = false; // asked for as shared libraries (asks_for_shared)
};

// `files_on_disk` is list_files(root). Errors: a glob that matches no file, a header under no
// `include` folder, an `include` folder that holds no file.
Result<SourcesLayout> expand_sources(std::string_view name, std::string_view version,
                                     const SourcesRecipe& recipe, std::optional<Os> os,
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

// The flags of backends.md, "Flags". `standard` is that of the profile's C++ standard
// (cxx_standard_flag), or empty. For a target, those of its build type: what says which target it
// is goes with the compiler (aim).
CompilerFlags profile_flags(const Profile& profile, const std::string& standard,
                            bool shared = false);

// The build system that a `commands` recipe configures, which mud knows how to ask for another
// system and for a shared library: `sh {source}/configure`, as `autotools` has it, or `meson setup`.
enum class BuildSystem { other, autoconf, meson };
BuildSystem build_system(const CommandsRecipe& recipe);

// Whether autoconf made `script`, the text of a `configure`: only then are its options known.
bool made_by_autoconf(std::string_view script);

// `recipe` with `args` at the end of its configure command, and with `shared` for a shared library
// in place of a static one. For one whose build_system() is known.
CommandsRecipe with_arguments(CommandsRecipe recipe, const std::vector<std::string>& args,
                              bool shared);

// What aims the build system of a recipe at the target of a profile (backends.md, "For another
// system").
struct Aim {
  std::map<std::string, std::string> environment; // CC, CXX, AR and the others
  std::vector<std::string> args;                  // of the configure command
  std::string cross_file;                         // Meson's; empty when it needs none
  // For the build key: all of the above but the flags for the packages it is built against, and
  // the emulator.
  std::string identity;
};
// `cross_file` is where the caller writes that file, `pkg_config` the program for it. `ldflags` are
// those of the profile and of the packages.
Aim aim(BuildSystem system, const Profile& profile, const CompilerFlags& flags,
        const std::string& ldflags, const std::filesystem::path& cross_file,
        const std::filesystem::path& pkg_config);

// Whether a configure stopped because it wants to run a program that it built for another system.
bool wants_to_run(std::string_view output);

// A shell script in the place of the compiler `command`: it compiles, and puts in the place of a
// test program of a configure script (`conftest`) one that starts it with `emulator`.
std::string emulated_compiler(const std::string& command, const std::vector<std::string>& emulator);

// The linker flags that let what is linked find the shared libraries in `folders` when it starts.
std::string run_path_flags(const std::vector<std::filesystem::path>& folders);

// The text of a cmake_install.cmake in which each file(INSTALL) call that names a `.pdb` file is
// OPTIONAL. A library may install the one it is used to MSVC writing for a debug build, and mud's
// builds write none (toolchain.md, "User-facing profiles").
std::string with_optional_pdb(std::string_view script);

// `path` as a placeholder gives it to a command that runs `program`, the command's first word. With
// `/` on Windows too, because a path may end up in CMake code or a C string, where `\` starts an
// escape. But with `\` for cmd and the batch files it runs, whose own commands (`copy`, `md`)
// take a `/` for the start of an option.
std::string command_path(std::string path, std::string_view program, Os os);

// Each argument of `command` with its placeholders replaced by `values`.
Result<std::vector<std::string>> expand_command(const CommandsRecipe::Command& command,
                                                const std::map<std::string, std::string>& values);

// The oldest Meson that a library's meson.build says it can be built with (`meson_version :
// '>= 1.4.0'` of its project()), or empty.
std::string meson_needed(std::string_view meson_build);

// Where to get a Meson of version `at_least` on `os`, whose own package may be older: on Linux the
// distribution's all the same (`os_release` names it) unless an older one is `installed`.
std::string new_meson_help(std::string_view at_least, Os os, std::string_view os_release,
                           bool installed);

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

} // namespace mud::deps
