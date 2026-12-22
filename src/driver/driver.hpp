// Runs the pipeline: load -> generate -> configure -> build, then run or test.
// Rules: docs/contracts/generated-cmake.md ("Regeneration"), toolchain.md ("Configure
// command") and cli.md.
#pragma once
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "driver/wrapped.hpp"
#include "intercept/intercept.hpp"
#include "model/package.hpp"
#include "toolchain/toolchain.hpp"
#include "util/result.hpp"

namespace mud {

struct BuildOptions {
  std::filesystem::path project_root;
  ProfileName profile = ProfileName::dev;
  std::optional<int> jobs;
};

struct BuildResult {
  Package package;
  std::filesystem::path build_dir; // .mud/build/<profile>
};

// Generates, configures when needed, builds every target, and refreshes the root
// compile_commands.json. A compile or link failure is an Error with exit_failure.
Result<BuildResult> build(const BuildOptions& options);

// Builds, then runs one executable from `cwd` with the parent's stdio.
// `bin` empty = the only executable; several and none chosen is an error.
// Returns the program's exit code.
Result<int> run(const BuildOptions& options, const std::string& bin,
                const std::vector<std::string>& args, const std::filesystem::path& cwd);

// Builds, then runs the named tests (all when empty). Returns 0 when all pass, 1 otherwise.
Result<int> test(const BuildOptions& options, const std::vector<std::string>& names);

// Deletes `.mud/` and the root compile_commands.json.
Result<void> clean(const std::filesystem::path& project_root);

// --- Adoption (docs/adopting.md; cli.md, `init` and `status`) --------------------------------

// The project's own toolchain file, as `[cmake] toolchain` is to name it, and what named it.
struct ProjectToolchain {
  std::string entry; // "$env{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake", "build/..."
  std::string from;  // "CMakePresets.json", "VCPKG_ROOT", ...
};
// The first of: the toolchain file a configure preset of CMakePresets.json names, the
// CMAKE_TOOLCHAIN_FILE environment variable, vcpkg's when there is a vcpkg.json and VCPKG_ROOT
// is set, and a conan_toolchain.cmake in build/ or its generators
// folders. Only a file that exists counts.
std::optional<ProjectToolchain> find_project_toolchain(const std::filesystem::path& project_root);

// A pkg-config module a configure found.
struct FoundModule {
  std::string name;
  std::string prefix; // its `prefix` variable, or empty
};

// A lookup of the project's own that mud answered "not found" (wrapped.md, "Lookups answered not
// found").
struct MissingLookup {
  // `tool`: a find_package of a build tool (interception.md, "Allowlists") that was not found.
  enum class Kind { find_package, tool, pkg_config, library, path, file, program, include_file };
  Kind kind = Kind::find_package;
  std::string name; // the CMake package, pkg-config module, header, or find_*'s result variable
  std::vector<std::string> looked_for; // find_*: the names it looked for
  bool required = false;
  std::string package; // the index package that would answer it, or empty
  bool mentioned = false; // CMake's error output names it: likely the cause
};

// The lookups the last configure into `build_dir` answered "not found" that the index (not one
// of `dependencies`) or a [cmake] line could answer, likely_first: optional and required
// find_package calls (the hook's log), the project's own find_library, find_path, find_file and
// find_program calls (the hook's record), pkg-config modules FindPkgConfig or cmake_pkg_config()
// reported (CMake's output, which mud keeps), and headers of check_include_file (CMake's
// configure log).
std::vector<MissingLookup> missing_lookups(const std::filesystem::path& build_dir,
                                           const std::set<std::string>& dependencies);

// The find_package calls of `requests` (the hook's log) that ended not found, as MissingLookup
// with no package yet: those not nested in another lookup, and those nested ones a file under
// `source_dir` made (the project's own Find module around CMake's). A nested one is required
// when the lookup it is nested in, of the same name, is.
std::vector<MissingLookup> project_lookups_not_found(const std::vector<Request>& requests,
                                                     const std::string& source_dir);

// Ordered for the user: those CMake's error names first, then the required ones, then the rest,
// each group with those that have a package first, and otherwise in the order the configure
// made them.
std::vector<MissingLookup> likely_first(std::vector<MissingLookup> missing);

// A header or library a failed build says it could not find, from the compiler's or the
// linker's error: `openssl/ssl.h`, or `ssl` for `-lssl` and `ssl.lib`.
struct MissingFile {
  bool library = false;
  std::string name;
};
// In the order the output names them, each once.
std::vector<MissingFile> missing_files(std::string_view output);

// Those of `missing` that `files` could be explained by, in the order of the files: a lookup
// whose package installs the file (the table of what entries install, else the file's name and
// folder as missing_lookups matches names), or that looked for it by name.
std::vector<MissingLookup> explaining_lookups(const std::vector<MissingLookup>& missing,
                                              const std::vector<MissingFile>& files);

// What to do about one: `mud add <package>`, or the [cmake] line that leaves it to the machine;
// empty when neither applies.
std::string missing_hint(const MissingLookup& missing);
// The same for a lookup on `os`, whose /etc/os-release is `os_release` on Linux. A program, or a
// build tool, is named with what installs it there.
std::string missing_hint(const MissingLookup& missing, Os os, std::string_view os_release);

// The help of a configure or a build whose likely cause it is: "mud answered `ZLIB` "not found":
// mud add zlib", or for a program or build tool the machine lacks "`Doxygen` (find_package)
// found nothing: sudo apt install doxygen".
std::string missing_help(const MissingLookup& missing);

// Whether an error's message already says it: by its name, or a build tool by its program
// ("needs `msgfmt`" for Gettext).
bool names_missing(std::string_view error, const MissingLookup& missing, Os os);

// After a build that failed, the help about a program of the platform that the failed command in
// its `output` ran and that is older than projects often need: on macOS the Xcode command line
// tools' bison 2.3. Empty when there is none.
std::string old_tool_help(std::string_view output, Os os);

// How it was looked up: "find_program of luajit, optional".
std::string missing_what(const MissingLookup& missing);

// One line about it: "`ZLIB` (find_package, optional): mud add zlib".
std::string missing_text(const MissingLookup& missing);

// What one configure of the project's CMake looked up and built.
struct Lookups {
  std::vector<Request> requests;                // the hook's log, in order
  std::vector<FoundModule> modules;             // sorted by name
  // The observing configure's variables that find_library and kin found only on the machine,
  // with what each found.
  std::vector<std::pair<std::string, std::string>> variables;
  std::vector<wrapped::Subproject> subprojects; // empty without a File API reply
  // The lookups answered "not found" that the index, or a [cmake] line, could answer, with
  // `package` and `mentioned` set.
  std::vector<MissingLookup> missing;
};

struct Observation {
  bool configured = false;
  // When not configured: whether plain CMake, with the user's environment and no mud, configures
  // the project on this machine; and the end of the output of the configure that failed (mud's
  // when plain CMake did configure it, else plain CMake's).
  bool plain_configured = false;
  std::string output;
  Lookups lookups;
};
// mud init's observing configure, into `.mud/observe`: the project's configure as mud would run
// it, with every lookup left to the machine and logged, FetchContent fetching as without mud, and
// `toolchain` chained when given. Leaves nothing behind in `.mud/` (nor `.mud/` itself when it
// was not there). An error only when it could not be run at all.
Result<Observation> observe(const std::filesystem::path& project_root,
                            const std::optional<std::string>& toolchain);

// The last configure of the project's build folder (`dev`, else `release`), as `mud status`
// reports it; nothing when neither was configured.
std::optional<Lookups> last_configure(const std::filesystem::path& project_root);

// The store entries (install prefixes) the last build of `profile` used, as `.mud/state.json`
// records them; nullopt when no build of that profile has recorded any. Reads only.
std::optional<std::vector<std::filesystem::path>>
recorded_prefixes(const std::filesystem::path& project_root, ProfileName profile);

} // namespace mud
