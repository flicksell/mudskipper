// Runs the pipeline: load -> generate -> configure -> build, then run or test.
// Rules: docs/contracts/generated-cmake.md ("Regeneration"), toolchain.md ("Configure
// command") and cli.md.
#pragma once
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "driver/wrapped.hpp"
#include "intercept/intercept.hpp"
#include "manifest/manifest.hpp"
#include "model/package.hpp"
#include "toolchain/toolchain.hpp"
#include "util/filelock.hpp"
#include "util/result.hpp"

namespace mud {

// uses.hpp: the index, for naming packages. Reading it takes a few hundredths of a second, so a
// command makes one and hands it on.
struct PackageNamer;

struct BuildOptions {
  std::filesystem::path project_root;
  ProfileName profile = ProfileName::dev;
  std::optional<int> jobs;
  // In a workspace (docs/contracts/workspace.md), whose root `project_root` then is: the names of
  // the members to build, run or test. Empty: every member. Empty for a project of one package.
  std::vector<std::string> members = {};
  // `--toolchain`: the toolchain file for this build alone, in place of `[cmake] toolchain` and
  // written as that is. Such a build has a folder of its own in .mud (generated-cmake.md, "Files
  // in the project").
  std::optional<std::string> toolchain = {};
  // Set by the driver alone, for the second build that a build for another system may need: these
  // programs, by their targets, for this machine, in .mud/host (toolchain.md, "Programs that run
  // on this machine"). `toolchain` is then empty.
  std::set<std::string> host_programs = {};
  // From mud.pure.toml and build.pure.cmake, in .mud/pure, whatever CMake files there are (pure.md).
  bool pure = false;
  // Stop once the build is configured: nothing of the project is compiled, and nothing is said of
  // what it uses.
  bool configure_only = false;
  // The build is for `mud install`: a native project is configured with its install rules
  // (install.md).
  bool install = false;
};

struct BuildResult {
  // The project. For a workspace its combined manifest, with the executables and tests of the
  // selected members.
  Package package;
  std::filesystem::path build_dir; // <work folder>/build/<profile>
};

// Generates, configures when needed, builds every target (of a workspace, those of the selected
// members and what they need), and refreshes the root
// compile_commands.json. A compile or link failure is an Error with exit_failure. With `keep`, that
// has the project lock afterwards.
Result<BuildResult> build(const BuildOptions& options, FileLock* keep = nullptr);

// Builds, then installs into the absolute `prefix`, below $DESTDIR when that is set (install.md).
Result<void> install(const BuildOptions& options, const std::filesystem::path& prefix);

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
// folders. Only a file that exists counts. `without_preset`: as plain CMake configures it, with
// no --preset, so a preset's counts only when the user set the variable it goes by
// ("$env{VCPKG_ROOT}/...").
std::optional<ProjectToolchain> find_project_toolchain(const std::filesystem::path& project_root,
                                                       bool without_preset = false);

// A pkg-config module a configure found.
struct FoundModule {
  std::string name;
  std::string prefix; // its `prefix` variable, or empty
  // The store's library whose own CMake package asked for it; empty when the project did.
  std::string library = {};
};

// A lookup of the project's own that mud answered "not found" (wrapped.md, "Lookups answered not
// found").
struct MissingLookup {
  // `tool`: a find_package of a build tool (interception.md, "Allowlists") that was not found.
  enum class Kind { find_package, tool, pkg_config, library, path, file, program, include_file };
  Kind kind = Kind::find_package;
  std::string name; // the CMake package, pkg-config module, header, or find_*'s result variable
  std::vector<std::string> looked_for; // find_*: the names it looked for; find_package: its NAMES
  bool required = false;
  std::string package; // the index package that would answer it, or empty
  bool mentioned = false; // CMake's error output names it: likely the cause
  bool open = false; // of an open build, where the machine was searched and lacks it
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

// The parts of a library that the project's failed find_package calls went without and that
// another index package provides (interception.md, "A library split over several packages"):
// `Qt6Svg`, qtsvg's, for find_package(Qt6 COMPONENTS Svg) with only qt.
std::vector<MissingLookup> split_parts_not_found(const std::vector<Request>& requests,
                                                 const PackageNamer& namer);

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

// Ninja's output in parts, each from the `FAILED: ` line of a step to the next one's, with `/` in
// paths and without colours. The whole of it when it names no step.
std::vector<std::string> failed_steps(std::string_view output);

// Those of `missing` that `files` could be explained by, in the order of the files: a lookup
// whose package installs the file (the table of what entries install, else the file's name and
// folder as missing_lookups matches names), or that looked for it by name.
std::vector<MissingLookup> explaining_lookups(const std::vector<MissingLookup>& missing,
                                              const std::vector<MissingFile>& files);

// The help when one of `files` is of an entry of the store, among `prefixes`, that was built
// without libraries this machine lacks (interception.md, "What the platform lacks"): what the
// failed build misses may be what the entry left out. Empty when none is.
std::string lacking_help(const std::vector<MissingFile>& files,
                         const std::vector<std::string>& prefixes, std::string_view os_release);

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
  std::filesystem::path build_dir;              // what was configured
  std::vector<Request> requests;                // the hook's log, in order
  std::vector<FoundModule> modules;             // sorted by name
  // The observing configure's variables that find_library and kin found only on the machine,
  // with what each found.
  std::vector<std::pair<std::string, std::string>> variables;
  std::vector<wrapped::Subproject> subprojects; // empty without a File API reply
  // The lookups answered "not found" that the index, or a [cmake] line, could answer, with
  // `package` and `mentioned` set.
  std::vector<MissingLookup> missing;
  // An open configure's downloads with no hash: the URL, and "<file>:<line>" of the call.
  std::vector<std::pair<std::string, std::string>> downloads;
};

// --- An open build (wrapped.md, "Open and isolated builds") ----------------------------------

// Where a package a lookup found came from, and whether an isolated build has to be told of it:
// everything outside the project, and what a package manager or another build put in a build
// folder inside it. Something else inside the project is the project's own.
struct Place {
  bool machine = true;
  std::string source; // "this machine: /usr", "vcpkg", "Conan", "the project: third_party/foo"
};
// `root` is the project's folder, its links resolved.
Place place_of(const std::filesystem::path& root, const std::string& where);

// The project's own CMake files: every CMakeLists.txt and .cmake file under its root, outside
// .mud, .git and build folders. The folders are gone through at the first call; what a command runs
// may change them, so project_files_changed() is called after each configure and build.
const std::vector<std::filesystem::path>&
project_cmake_files(const std::filesystem::path& project_root);
void project_files_changed();

// A lookup of the project's own CMake: not one nested in another lookup, nor one of a
// FetchContent source's (in a `_deps` folder of the build folder), which mud builds apart, nor one
// that mud makes for the dependencies (mud-deps.cmake).
bool own_lookup(const Request& request);

// A build tool of the allowlist that an isolated build finds as well: one in a folder
// find_program searches there (toolchain.md, "Search restrictions"), or pkg-config, whose
// modules `pkg-config-from-machine` lists instead.
bool tool_from_platform(const Request& request);

// The hook's log of the last configure into `build_dir`. An open one's is completed from what
// CMake records: whether each lookup found its package and where; `depth` 1 for one a package's
// own file made; and `system` or `tool` as the answer where an isolated build has it so.
std::vector<Request> configured_requests(const std::filesystem::path& build_dir);

// One find_library, find_path, find_file or find_program of the project's own files, as CMake's
// configure log has it ("find-v1", CMake 4.1 and newer).
struct LoggedFind {
  std::string kind; // "library", "path", "file" or "program"
  std::string variable;
  std::vector<std::string> names;
  std::string found; // empty: not found
};
// Those outside any find_package, each variable once, with its last result. `project`: the project's
// folder, its links resolved, whose files the log names whole where CMake's source folder is
// mud's own (.mud/gen).
std::vector<LoggedFind> logged_finds(std::string_view configure_log,
                                     const std::filesystem::path& project = {});

// The folder of the project's own CMake files, for `home`, the CMAKE_HOME_DIRECTORY of its build:
// that one, or the project's where mud wrote the CMakeLists.txt.
std::filesystem::path project_source(const std::filesystem::path& home);

// After an open configure: writes what the hook writes itself in an isolated one, the variables
// found only on the machine and the finds that ended not found. `platform` holds the platform's
// libraries and headers on Linux, where /usr holds more than the platform.
Result<void> record_open_finds(const std::filesystem::path& build_dir,
                               const std::filesystem::path& project_root,
                               const HookState& platform, const Compiler& compiler);

// The files among `cmake_files` whose commands a configure is traced for: those with the word
// DOWNLOAD.
std::vector<std::filesystem::path>
download_sources(const std::vector<std::filesystem::path>& cmake_files);
// Records the file(DOWNLOAD)s of `trace` that give no hash, in downloads_file of the hook folder,
// and reads them back: the URL, and "<file>:<line>" of the call. `traced` are the files whose
// commands the trace has.
inline constexpr std::string_view downloads_file = "downloads.txt";
inline constexpr std::string_view traced_file = "traced.txt";
Result<void> record_downloads(const std::filesystem::path& hook_dir, std::string_view trace,
                              const std::filesystem::path& project_root,
                              const std::vector<std::filesystem::path>& traced);
// Whether one of those files was edited after that. Only a configure mud traces shows its
// downloads, so mud makes it before Ninja would make one that has to be made again.
bool traced_file_edited(const std::filesystem::path& hook_dir);
std::vector<std::pair<std::string, std::string>>
recorded_downloads(const std::filesystem::path& hook_dir);

struct Observation {
  bool configured = false;
  // When not configured: whether plain CMake, with the user's environment and no mud, configures
  // the project on this machine; and the end of the output of the configure that failed (mud's
  // when plain CMake did configure it, else plain CMake's).
  bool plain_configured = false;
  std::string output;
  // When configured: why an isolated build would not build the project all the same, or empty.
  std::string obstacle;
  Lookups lookups;
};
// mud init's observing configure, into `.mud/observe`: the project's configure as mud would run
// it, with every lookup left to the machine and logged, FetchContent fetching as without mud, and
// `toolchain` chained when given. Leaves nothing behind in `.mud/` (nor `.mud/` itself when it
// was not there). `options` are the project's own, as [cmake] options holds them. An error only
// when it could not be run at all.
Result<Observation> observe(const std::filesystem::path& project_root,
                            const std::optional<std::string>& toolchain,
                            const std::map<std::string, OptionValue>& options = {});

// Why a mud.toml with a list of names would not build a project that an open build builds, as far
// as its last open build showed: its configure downloads files with no hash, or mud's copies of
// the libraries it declares did not fit. Empty when nothing is known.
std::string isolation_obstacle(const std::filesystem::path& project_root);

// What the last configure into `build_dir` looked up.
Lookups configured_lookups(const std::filesystem::path& build_dir, const PackageNamer& namer);

// The folder in .mud that the last build worked in: .mud itself, or the one of its --toolchain.
std::filesystem::path last_work_dir(const std::filesystem::path& project_root);

// The last configure of the project's build folder (`dev`, else `release`), as `mud status`
// reports it; nothing when neither was configured.
std::optional<Lookups> last_configure(const std::filesystem::path& project_root,
                                      const PackageNamer& namer);

// The project's toolchain file and the target it names, as text ("the toolchain file `x.cmake`,
// for Linux arm64"), when the last build (`dev`, else `release`) was for one. Reads only.
std::optional<std::string> recorded_target(const std::filesystem::path& project_root);

// The store entries (install prefixes) the last build of `profile` used, as `.mud/state.json`
// records them; nullopt when no build of that profile has recorded any. Reads only.
std::optional<std::vector<std::filesystem::path>>
recorded_prefixes(const std::filesystem::path& project_root, ProfileName profile);

// The packages from the store that the project's last builds used, of both profiles, with what each
// was built against. One whose entry is gone since is not among them.
BuiltPackages built_packages(const std::filesystem::path& project_root);

// Whether the builds of `profile` leave the libraries the project declares to FetchContent, since
// mud's copies do not fit it (wrapped.md, "Open and isolated builds"). Reads only.
bool leaves_declared(const std::filesystem::path& project_root, ProfileName profile);

} // namespace mud
