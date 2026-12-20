// Runs the pipeline: load -> generate -> configure -> build, then run or test.
// Rules: docs/contracts/generated-cmake.md ("Regeneration"), toolchain.md ("Configure
// command") and cli.md.
#pragma once
#include <filesystem>
#include <optional>
#include <string>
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

// What one configure of the project's CMake looked up and built.
struct Lookups {
  std::vector<Request> requests;                // the hook's log, in order
  std::vector<FoundModule> modules;             // sorted by name
  // The observing configure's variables that find_library and kin found only on the machine,
  // with what each found.
  std::vector<std::pair<std::string, std::string>> variables;
  std::vector<wrapped::Subproject> subprojects; // empty without a File API reply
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
