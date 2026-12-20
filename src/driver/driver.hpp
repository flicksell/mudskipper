// Runs the pipeline: load -> generate -> configure -> build, then run or test.
// Rules: docs/contracts/generated-cmake.md ("Regeneration"), toolchain.md ("Configure
// command") and cli.md.
#pragma once
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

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

// The store entries (install prefixes) the last build of `profile` used, as `.mud/state.json`
// records them; nullopt when no build of that profile has recorded any. Reads only.
std::optional<std::vector<std::filesystem::path>>
recorded_prefixes(const std::filesystem::path& project_root, ProfileName profile);

} // namespace mud
