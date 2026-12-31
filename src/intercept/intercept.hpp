// The dependency hook: the CMake file that answers every find_package and
// FetchContent_MakeAvailable of a configure, what it is told beforehand, and what it reports
// afterwards. Rules: docs/contracts/interception.md.
//
// The hook itself is `src/intercept/mud-hook.cmake`, embedded in the binary. The files it
// reads and writes are private to this module; other modules use the types below.
#pragma once
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "toolchain/toolchain.hpp"
#include "util/result.hpp"

namespace mud {

// One CMake package name a store entry answers to.
struct KnownName {
  std::string find;                 // as the entry's own files spell it: "PNG", "fmt"
  std::filesystem::path config_dir; // absolute folder of its config file; empty when none is usable
  bool module_only = false;         // never answer this name from a config file
  // The components its config file must be asked for to define any target (SFML's); empty for
  // a package that loads without. The hook asks for all of them when it loads the package for
  // something built against it, or for a FetchContent request.
  std::vector<std::string> components = {};
};

// A normalised URL that means a package (index.md, "URL normalisation").
struct KnownUrl {
  std::string key;
  // Set when other packages share the URL: what a FetchContent GIT_TAG must start with, before
  // its first digit, to mean this one (index.md, "Shared repositories"). Empty otherwise.
  std::string ref_prefix = {};
  bool operator==(const KnownUrl&) const = default;
};

// One store entry the hook may answer from.
struct KnownPackage {
  std::string name;                 // the mud package name
  std::filesystem::path prefix;     // the entry's install prefix
  // In a build for another system: that of the entry of the same package for this machine, whose
  // programs take the place of this one's. Empty when none is needed.
  std::filesystem::path host_prefix = {};
  std::filesystem::path source_dir; // mud's checkout of its source
  std::vector<KnownName> names;
  // CMake package names of everything the entry was built against, transitively,
  // dependencies first. The hook loads these before it answers for the entry.
  std::vector<std::string> built_against;
  // CMake package names that Find modules of its own found when it was built. A Find module it
  // installed that looks one up again, while the entry is loaded, searches as it did then.
  std::vector<std::string> own_lookups = {};
  std::vector<KnownUrl> urls;
  // The targets a project that depends on it links (interception.md, "Default targets"). The
  // hook gives them in the result variables of a find_package answered from the entry.
  std::vector<std::string> link_targets = {};
  std::map<std::string, std::string> aliases;        // alias -> exported target
  std::map<std::string, std::string> find_variables; // set before the entry is looked up
  // Set when the entry was built for a FetchContent declaration of the project's own CMake:
  // what that declaration named. A request for the package that declares another repository,
  // GIT_TAG or archive is a new declaration, and is not answered from this entry.
  struct Declared {
    std::string url;    // GIT_REPOSITORY or URL, as written
    std::string ref;    // git: GIT_TAG as written, empty when none was given
    // archive: the URL_HASH it was pinned for, `<algorithm>=<hash>` in lower case (`sha256=` and
    // the pin's own hash when it was declared with none or with a SHA-256)
    std::string hash;
  };
  std::optional<Declared> declared;
  // Declared and built in the project's tree: a FetchContent request for it is left to
  // FetchContent with the source folder as its source, so that FetchContent populates it and adds
  // its subdirectory as it would. No names, no prefix.
  bool in_tree = false;
};

// Everything the hook is told for one configure.
struct HookState {
  // The project's own configure, not a dependency's or a probe's. There a FetchContent request
  // with a declared source that no entry answers is logged and stands in as populated, so that
  // the configure goes on to the end and every such declaration of the pass is logged.
  bool project = false;
  std::vector<KnownPackage> known;          // dependencies before dependents
  std::vector<std::string> system_allowlist; // CMake package names passed to the machine
  std::vector<std::string> tool_allowlist;   // the same, for build tools
  // A dependency's configure: the tools answered only when the lookup is REQUIRED, and "not
  // found" otherwise (tools_when_required()); and, on Windows, the folders a REQUIRED tool is
  // looked for in, the user's PATH among them, joined with ';'. Both empty for the project's own.
  std::vector<std::string> tools_when_required = {};
  std::string program_folders = {};
  // Lower-cased CMake package names that mean a mud package. A lookup of one is answered from
  // the store or refused, even when the library ships its own Find module for it.
  std::vector<std::string> package_names;
  // The project's own configure: lower-cased CMake package names of the dependencies that the
  // profile leaves out (manifest.md, "Dependencies of some profiles"). A find_package of one is
  // answered "not found", in an open configure and with from-machine too.
  std::vector<std::string> left_out = {};
  // Set on Linux, where /usr holds more than the platform: the platform roots, and the library
  // names (`-l`) and header names (first component below an include folder) under them that
  // are the platform's; '*' at the end of a name stands for any ending. A find_library,
  // find_path or find_file that finds anything else under a platform root gets "not found".
  std::vector<std::filesystem::path> platform_roots;
  std::vector<std::string> platform_libraries;
  std::vector<std::string> platform_headers;
  // macOS: the compiler's SDK, whose libraries a store entry may name.
  std::vector<std::filesystem::path> platform_sdk;
  // The folders of an SDK of the machine that a known package may name (Roots::sdks): a target of
  // the store's with a path under one does not reach outside the store.
  std::vector<std::filesystem::path> sdks;
  // The project's own configure: CMake package names that its top-level CMakeLists.txt looks up,
  // optionally, before project(), where nothing of mud's is loaded. mud passes
  // CMAKE_DISABLE_FIND_PACKAGE_<Name> so that they are not found there; the hook switches it
  // off again when it loads, so that every later lookup of the name is answered as usual.
  std::vector<std::string> not_found_before_project = {};
  // Adoption, the project's configure only (interception.md, "Left to the machine"): CMake
  // package names whose find_package goes to CMake's own search as without mud, and with it
  // every lookup nested in it that no store entry answers. A name that ends in '*' stands for
  // any ending; "*" alone for every name (mud init's observing configure).
  std::vector<std::string> machine;
  // The user's environment variables that CMake's search and Find modules read, in place during
  // such a lookup; a variable missing here is unset then.
  std::vector<std::string> machine_environment_names;
  std::map<std::string, std::string> machine_environment;
  // The machine's pkg-config, which FindPkgConfig runs during such a lookup; or empty.
  std::filesystem::path machine_pkg_config;
  // The result variables of the project's find_library, find_path, find_file and find_program
  // calls outside any find_package that search the machine as without mud when mud's search
  // finds nothing ('*' at the end: any ending; "*" alone: every one, for the observing
  // configure, which records those it found so into machine_variables_file).
  std::vector<std::string> machine_variables;
  // system_machine_allowlist(): system answers searched as machine ones.
  std::vector<std::string> system_machine;
  // FetchContent declarations that the store does not answer are logged and left to
  // FetchContent, which fetches them as it does without mud: mud init's observing configure, and
  // an open one whose declared libraries mud's copies did not fit.
  bool observe = false;
  // The project's configure only (interception.md, "An open configure"): a find_package that no
  // known package answers is logged as `machine` and left to CMake's own search, as if there
  // were no hook. Whether CMake found it is in read_found_packages. No command is replaced, but
  // for find_library, find_path and find_file when `known` has a prefix: they look there first.
  bool open = false;
  // The folders of the shared libraries that what this configure builds may load, for the run
  // path of each of its targets (interception.md, "Shared libraries").
  std::vector<std::filesystem::path> run_paths = {};
};

// The names of the environment variables a lookup left to the machine sees as the user has
// them: those CMake's search reads (PATH, CMAKE_PREFIX_PATH and its kin), pkg-config's, and
// every variable of `environment` whose name ends in ROOT, DIR or _HOME (BOOST_ROOT, Qt6_DIR,
// OPENSSL_ROOT_DIR), other than mud's own.
std::vector<std::string> machine_environment_names(
    const std::map<std::string, std::string>& environment);

// Platform packages that are never built by mud, for `os`.
// `os` is not set for a target that is none of the three (toolchain.md).
std::vector<std::string> system_allowlist(std::optional<Os> os);

// Those of the system allowlist that are searched as a lookup left to the machine is, with the
// search restrictions lifted and the user's environment in place: Vulkan, whose loader is the
// graphics driver's or the Vulkan SDK's (VULKAN_SDK) on every system.
std::vector<std::string> system_machine_allowlist();

// Fills the user's values of the variables machine_environment_names gives, from
// `environment` (the inherited one), into `state`.
void set_machine_environment(HookState& state,
                             const std::map<std::string, std::string>& environment);
// A Find module CMake ships that finds programs and no library, and the program the help for a
// missing one names (Gettext: msgfmt).
struct ToolModule {
  std::string_view name;
  std::string_view program;
  // Answered in a dependency's build when the lookup is optional too: a tool that a library's own
  // build uses (interception.md, "Tools in a dependency's build").
  bool builds = false;
};
const std::vector<ToolModule>& cmake_tool_modules();

// Build tools that are looked up on the machine: every module of cmake_tool_modules() and the
// compiler caches. The Python names (PythonInterp too) are included only when an interpreter was
// chosen for the configure, because FindPython does not obey the search restrictions.
std::vector<std::string> tool_allowlist(bool python_chosen);

// Those of the allowlist that a dependency's build is given only when it requires them: they
// make documentation, bindings and other extras, which would differ between machines under one
// build key.
std::vector<std::string> tools_when_required();

// The program a tool lookup of `name` looks for: the module's, python or python3 for Python,
// else the name in lower case (a project's own FindPowerShell.cmake: powershell).
std::string tool_program(std::string_view name, Os os);

// One lookup the hook saw.
struct Request {
  enum class Kind { find_package, fetch_content };
  enum class Answer {
    store,          // answered from a store entry
    store_rejected, // a store entry has that name, but the lookup did not accept it
    system,         // on the system allowlist: passed to CMake's own search
    tool,           // on the tool allowlist: the same
    not_found,      // refused, or not found by the library's own Find module or config file
    library,        // found by the library's own Find module or config file, for a name that
                    // means no package
    machine,        // in [cmake] from-machine, or nested in such a lookup: CMake's own search
  };

  Kind kind = Kind::find_package;
  std::string name;     // as the library wrote it
  bool required = false; // REQUIRED, or any FetchContent request
  bool quiet = false;
  std::string mode;     // "default" | "config" | "module"; empty for FetchContent
  std::string version;  // the version asked for, or empty
  std::vector<std::string> components; // the components required, in the order written
  // find_package: the names after NAMES, which CMake looks for in place of `name`; or none
  std::vector<std::string> names = {};
  std::string url;      // FetchContent: the declared repository or archive URL, or empty
  bool git = false;     // FetchContent: the URL was declared as GIT_REPOSITORY
  std::string ref;      // FetchContent: the declared GIT_TAG, or empty
  std::string hash;     // FetchContent: the declared URL_HASH ("SHA256=<hex>"), or empty
  std::string subdir = {}; // FetchContent: the declared SOURCE_SUBDIR, or empty
  // FetchContent not answered: the declared GIT_SUBMODULES, when it gives one; may be empty
  std::optional<std::vector<std::string>> submodules = {};
  std::string package;  // FetchContent answered from the store: the mud package that answered
  std::string patch;    // FetchContent not answered: its declared PATCH_COMMAND, words joined by
                        // spaces, or empty
  Answer answer = Answer::not_found;
  bool found = false;   // what the library saw: for `system` and `tool`, whether the machine had it
  std::vector<std::string> targets; // imported targets this lookup created, nested lookups excluded
  std::string from;     // the file that asked; for FetchContent, the CMakeLists.txt of the
                        // directory that asked (the provider cannot see an included file)
  std::string reason;   // why the hook refused or rejected it, when it says; else empty
  std::string where;    // `machine` and found: its config folder, or a file or folder it gave
                        // or, when it gave none, the Find module of the project's that answered
  std::string message = {}; // not found: the first line of the package's own <Name>_NOT_FOUND_MESSAGE
  int depth = 0;        // how many lookups it is nested in
};

// Gives the lookups of a log that ended the configure their messages from `errors`, what CMake
// printed: a REQUIRED lookup whose config file says "not found" stops CMake inside the lookup,
// before the hook can record why, and CMake prints the package's reason with its error.
void add_reasons(std::vector<Request>& requests, std::string_view errors);

// Why the find_package `requests[at]` of a request log found nothing, in the packages' own
// words: its message, or that of the first lookup nested in it that has one, and then those of
// the nested lookups that message names, down to the one at the bottom, joined by "; ". Empty
// when none says anything.
std::string not_found_chain(const std::vector<const Request*>& requests, std::size_t at);

// Writes the embedded hook to `<home>/hook/mud-hook-<id>.cmake`, where <id> is the first 16
// characters of the SHA-256 of its bytes, unless it is already there. Returns the path.
Result<std::filesystem::path> install_hook(const std::filesystem::path& home);

// Writes what the hook reads into `hook_dir`, created if missing, and removes a request log
// left there by an earlier configure.
// Without `forget`, the log stays: no configure is to follow, and the last one's still holds.
Result<void> write_hook_state(const std::filesystem::path& hook_dir, const HookState& state,
                              bool forget = true);

// Every lookup of the last configure that used `hook_dir`, in the order they were made. The
// hook rewrites its log after each lookup, so this is complete even when the configure
// stopped with an error. A missing log is an empty list: the configure failed before the hook
// was read. A log that does not parse is an error, never an empty list.
Result<std::vector<Request>> read_requests(const std::filesystem::path& hook_dir);

// The variables an observing configure's find_library and kin found only on the machine, with
// what each found, in the order found, each once.
std::vector<std::pair<std::string, std::string>>
read_machine_variables(const std::filesystem::path& hook_dir);

// A find_library, find_path, find_file or find_program call of the project's own, outside any
// lookup, that ended not found: its kind ("library"...), its result variable and the names it
// looked for. In the order made, each variable once.
struct MissingFind {
  std::string kind;
  std::string variable;
  std::vector<std::string> names;
};
std::vector<MissingFind> read_missing_finds(const std::filesystem::path& hook_dir);

// The packages an open configure's find_package calls found, nested ones too, as CMake names
// them. `complete` when that configure went to its end: the lookups that were still going on
// when one stopped are not among them.
struct FoundPackages {
  bool open = false; // the last configure was an open one
  bool complete = false;
  std::vector<std::string> names;
};
FoundPackages read_found_packages(const std::filesystem::path& hook_dir);

// Writes the files read_machine_variables and read_missing_finds read, as the hook does.
Result<void> write_finds(const std::filesystem::path& hook_dir,
                         const std::vector<std::pair<std::string, std::string>>& machine,
                         const std::vector<MissingFind>& missing);

// Linux: whether `file`, a library or header under a platform root of `platform`, is the
// platform's by its name, as the hook judges what find_library and kin find there.
bool platform_file(const std::filesystem::path& file, const HookState& platform);

// Where mud keeps CMake's output of the last configure that used `hook_dir`; write_hook_state
// removes it.
std::filesystem::path configure_output_file(const std::filesystem::path& hook_dir);

// Whether a configure wrote a request log into `hook_dir` since write_hook_state removed the
// last one.
bool has_requests(const std::filesystem::path& hook_dir);
// The log itself, which each configure writes anew.
std::filesystem::path request_log(const std::filesystem::path& hook_dir);

// The arguments that put the hook into a configure:
//   -DCMAKE_PROJECT_TOP_LEVEL_INCLUDES=<hook_file>
//   -DMUD_HOOK_DIR=<hook_dir>
//   -DCMAKE_PREFIX_PATH=<prefix>;<prefix>...      (left out when there are no prefixes)
// `prefixes` are the install prefixes of `state.known`, in the same order; none for an open
// configure, whose environment names them instead.
std::vector<std::string> hook_arguments(const std::filesystem::path& hook_file,
                                        const std::filesystem::path& hook_dir,
                                        const std::vector<std::filesystem::path>& prefixes);

// The file name under which the mud program acts as pkg-config.
inline constexpr std::string_view pkg_config_program_name = "pkg-config";

// mud's own pkg-config, `<home>/pkgconfig/bin/pkg-config`, made here when missing or another
// mud's: a link to the running mud program, which acts as pkg-config under that name.
Result<std::filesystem::path> own_pkg_config(const std::filesystem::path& home);

// The value of PKG_CONFIG that names `program`. CMake's FindPkgConfig and Meson read a command
// line there, so a path with a space in it is quoted.
std::string pkg_config_value(const std::filesystem::path& program);

// PKG_CONFIG_LIBDIR for a configure that sees `pkgconfig_dirs` (absolute folders of the
// visible entries that hold .pc files). On Linux they are followed by `<home>/pkgconfig/system`,
// refreshed here: links to the machine's .pc files of the system allowlist and of what those
// require. With no folder at all it names an empty folder under `home`, created here, so that
// pkg-config finds nothing on the machine. On macOS, where no pkg-config is reachable, also
// PKG_CONFIG, which CMake's FindPkgConfig takes as the program: own_pkg_config. Without
// `of_this_machine`, for another system, the machine's are left out.
Result<std::map<std::string, std::string>>
hook_environment(const std::filesystem::path& home,
                 const std::vector<std::filesystem::path>& pkgconfig_dirs,
                 bool of_this_machine = true);

// `-L<folder>` for each lib folder of `prefixes`, quoted for a command line: as LDFLAGS, which
// CMake, Meson and autotools read when they configure, it has a build that the hook does not reach
// take a library named alone (`-lz`) from there before the machine's (interception.md, "Libraries
// linked by name"). Empty on Windows, whose linker searches no folder of the machine's by itself.
std::string link_flags(const std::vector<std::filesystem::path>& prefixes);

// Puts the folders of the DLLs among `libraries` first on PATH in `env`: Windows has no run path, and
// a program that the build runs has no copies beside it yet. Nothing on other systems.
void add_dll_folders(std::map<std::string, std::string>& env,
                     const std::vector<std::filesystem::path>& libraries);

// The system .pc folder under `home` that hook_environment keeps on Linux.
std::filesystem::path system_pc_dir(const std::filesystem::path& home);

// Which copy of the allowlisted package `name` (as a find_package spells it, in any case) this
// machine has, as `sha256:<first 16>` over the .pc files of it in `pc_dir`, a system .pc folder,
// and of what those require. Empty when there is none, or no such package. It changes when the
// package is installed, removed or replaced by another version.
std::string system_package_identity(std::string_view name, const std::filesystem::path& pc_dir);

// The pkg-config modules `[cmake] pkg-config-from-machine` leaves to the machine
// (interception.md, "Left to the machine"), made visible to the project's configure.
struct MachinePkgConfig {
  // Holds a copy of the machine's .pc file of each module the list names and of each module
  // those require, transitively, with `${pcfiledir}` made the original's folder. Goes into
  // PKG_CONFIG_LIBDIR after the store's folders.
  std::filesystem::path folder;
  std::vector<std::string> modules;   // the .pc names in it, sorted
  std::vector<std::string> libraries; // the `-l` names they link
  std::vector<std::string> headers;   // the first folder below an include folder of their -I
};

// Fills `folder` (created if missing, emptied of anything else) from the .pc folders pkg-config
// searches with the user's `environment`: its PKG_CONFIG_PATH, then its PKG_CONFIG_LIBDIR or
// else the default path of the pkg-config on its PATH. `patterns` are module names; one that
// ends in '*' stands for every name that begins with what comes before it.
Result<MachinePkgConfig> machine_pkg_config(const std::filesystem::path& folder,
                                            const std::vector<std::string>& patterns,
                                            const std::map<std::string, std::string>& environment);

// The pkg-config program on the user's PATH in `environment`, or empty.
std::filesystem::path machine_pkg_config_program(
    const std::map<std::string, std::string>& environment);

// The headers of the packages of the Linux system allowlist: the first component of each of
// their paths below an include folder ("X11", "libudev.h"). A name that ends in '*' stands for
// every name that begins with what comes before it.
std::vector<std::string> system_header_names();

// The options every dependency configure gets before its own (interception.md, "Configure
// command for a dependency"), as `-D` key and value. `python` is the chosen interpreter, or
// empty.
std::map<std::string, std::string> dependency_default_options(const std::filesystem::path& python);

// The three of them that hold the chosen interpreter.
inline constexpr std::string_view python_variables[] = {"Python3_EXECUTABLE", "Python_EXECUTABLE",
                                                        "PYTHON_EXECUTABLE"};

// Environment variables that keep a dependency's configure and build off the network.
// `home` is mud's home folder, which git is not to search above.
std::map<std::string, std::string> offline_environment(const std::filesystem::path& home);

} // namespace mud
