// Looking at what a dependency build produced and what it touched: target discovery, the
// default-target rule, the leak checks and the shared-library check.
// Rules: docs/contracts/interception.md, "Target discovery", "Default targets", "Leak checks".
#pragma once
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "intercept/intercept.hpp"
#include "store/store.hpp"
#include "toolchain/toolchain.hpp"
#include "util/result.hpp"

namespace mud {

// ---------------------------------------------------------------------------- targets

// Everything one probe needs. The probe is a generated CMake project, configured with the
// hook like any other, that looks the entry's packages up and reports what they define.
struct ProbeRequest {
  Tools tools;
  std::filesystem::path toolchain_file;
  std::string build_type;
  std::map<std::string, std::string> environment; // the whole environment of the configure
  std::filesystem::path hook_file;
  std::filesystem::path work_dir; // emptied, then used for the probe project and its build

  // The entry being looked at. `names` holds the package's own name and its `find` names,
  // with `module_only` set where the settings say so; `config_dir` is ignored, because
  // finding the config files is the probe's job.
  KnownPackage entry;
  // What the entry was built against, and the allowlists.
  HookState visible;
};

struct Discovery {
  std::vector<ExportedPackage> packages; // sorted by `find`, config packages first
  // Config files that stop with an error, and packages with a target that cannot be used: an
  // include folder or library file that does not exist, or a linked `A::B` that nothing defines.
  std::vector<BrokenConfig> broken;
};

// Runs the probe. An entry that exports no package at all is a Discovery with no packages,
// not an error. Fails when CMake cannot be started or the probe's own files cannot be written.
Result<Discovery> discover_targets(const ProbeRequest& request);

enum class DefaultRule {
  only_library, // the entry exports exactly one library target
  named,        // a target is named after the package
  none,         // the rule cannot choose
};

struct DefaultTargets {
  std::vector<std::string> targets; // one target, or empty when `rule` is none
  DefaultRule rule = DefaultRule::none;
};

// The default-target rule (rules 2 to 4). Pure. `name` is the mud package name, `find` its `find`
// names in the order the settings list them.
DefaultTargets default_targets(std::string_view name, const std::vector<std::string>& find,
                               const std::vector<ExportedPackage>& packages);

// All four rules of "Default targets": returns `configured` when non-empty (an error listing the
// exported targets if any named target does not exist), otherwise falls back to `default_targets`.
// Pure.
Result<std::vector<std::string>> select_targets(std::string_view name,
                                                const std::vector<std::string>& find,
                                                const std::vector<ExportedPackage>& packages,
                                                const std::vector<std::string>& configured);

// ---------------------------------------------------------------------------- generated packages

// One `.pc` file as pkg-config reads it, its variables expanded.
struct PkgConfigFile {
  std::map<std::string, std::string> variables;
  std::string name;    // `Name:`
  std::string version; // `Version:`
  // The fields below are split into arguments as a shell would split them, quotes removed.
  std::vector<std::string> cflags;
  std::vector<std::string> libs;
  std::vector<std::string> libs_private;
  // Module names, in order, version constraints left out.
  std::vector<std::string> requires_public;
  std::vector<std::string> requires_private;
};

// Parses the text of a `.pc` file. `predefined` holds the variables set before the file is read
// (pkg-config's `pcfiledir`). Fails on a variable that is never defined or an unclosed quote.
Result<PkgConfigFile> parse_pkgconfig(std::string_view text,
                                      const std::map<std::string, std::string>& predefined = {});

// A package an entry was built against, as generating a package for the entry sees it.
struct BuiltAgainst {
  std::string name; // the mud package name
  std::filesystem::path prefix;
  EntryMeta meta;
};

// Writes a CMake package into the entry at `prefix`, under `lib/cmake/mud-generated/`, for an
// entry whose own packages (`found`) define no target. Its targets are `<name>::<pc name>`, one
// per `.pc` file, when the entry has any; else `<name>::<name>`, an INTERFACE target for headers
// alone or an imported library for headers and exactly one static library. Its name is `name`,
// or `<name>-mud` when one of `found` already has that name. Returns what it wrote, for the
// metadata; fails, saying what the entry holds, when no rule applies.
Result<GeneratedPackage> generate_package(std::string_view name,
                                          const std::filesystem::path& prefix,
                                          const std::vector<ExportedPackage>& found,
                                          const std::vector<BuiltAgainst>& built_against);

// ---------------------------------------------------------------------------- leaks

// The folders a dependency build may take files from.
struct Roots {
  // mud's own folders and files (the store, the sources, this build, the toolchain file, the
  // hook) and the compiler's own folders. Anything under one of these is never reported.
  std::vector<std::filesystem::path> allowed;
  // The platform: the SDK on macOS; /usr, /lib, /lib32 and /lib64 on Linux. Libraries and
  // headers under one of these are noted, not refused.
  std::vector<std::filesystem::path> platform;
};

struct Leak {
  std::string where;          // the cache entry, the object file or the installed file
  std::filesystem::path path; // what was picked up from the machine
};

struct CacheFindings {
  std::vector<Leak> leaks;
  std::vector<PathNote> tools_used;
  std::vector<PathNote> system_paths;
};

// The cache check, on the text of a CMakeCache.txt. Looks paths up on disk to see whether
// they exist and what they are, and reads nothing else.
CacheFindings check_cache(std::string_view cache_text, const Roots& roots);

// The header check, on what `ninja -t deps` printed for `build_dir`. Relative paths are resolved
// against `build_dir` before classifying. One Leak per header outside `roots.allowed` and
// `roots.platform`; `where` is the first object file that read it.
std::vector<Leak> check_headers(std::string_view ninja_deps_text,
                                const std::filesystem::path& build_dir, const Roots& roots);

// The installed-files check: paths outside the roots named in the `.cmake`, `.pc` and `.cps`
// files under `prefix`.
Result<std::vector<Leak>> check_installed_files(const std::filesystem::path& prefix,
                                                const Roots& roots);

// Shared libraries under `prefix`, as paths relative to it, sorted: files named `*.dylib`,
// `*.so`, `*.so.*` or `*.dll`, and folders named `*.framework`. Symbolic links are not listed.
Result<std::vector<std::string>> find_shared_libraries(const std::filesystem::path& prefix);

// Folders under `prefix` that hold at least one `.pc` file, relative to it, sorted.
Result<std::vector<std::string>> find_pkgconfig_dirs(const std::filesystem::path& prefix);

} // namespace mud
