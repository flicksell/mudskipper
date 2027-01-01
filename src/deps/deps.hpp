// The dependency engine: brings the lockfile in line with the manifest, runs the discovery
// loop, builds what is missing into the store, and tells the driver what to link.
// Rules: docs/contracts/interception.md ("The discovery loop"), store.md ("Building an
// entry"), lockfile.md ("Behaviour") and cli.md (`add`, `remove`, `update`).
#pragma once
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "gen/gen.hpp"
#include "intercept/intercept.hpp"
#include "lockfile/lockfile.hpp"
#include "manifest/manifest.hpp"
#include "spec/spec.hpp"
#include "store/store.hpp"
#include "toolchain/toolchain.hpp"
#include "util/result.hpp"

namespace mud {

// A FetchContent declaration of the project's own CMake that the store did not answer, as the
// hook logged it (wrapped.md, "FetchContent declarations").
struct Declaration {
  std::string name;  // the FetchContent name, as written
  std::string url;   // GIT_REPOSITORY, or the archive's URL
  bool git = true;   // declared with GIT_REPOSITORY
  std::string ref;   // GIT_TAG as written, or empty
  std::string hash;  // URL_HASH as written ("SHA256=<hex>"), or empty
  std::string where; // "<file>:<line>" of its FetchContent_Declare, for messages; may be empty
  // Its PATCH_COMMAND, words joined by spaces, or empty. One with a patch is built with the
  // project, where FetchContent runs the command (wrapped.md, "Built with the project").
  std::string patch = {};
  // Populated with FetchContent_Populate, not made available: only its source is wanted, given
  // to the configure as FETCHCONTENT_SOURCE_DIR_<NAME>.
  bool populate = false;
  std::string subdir = {}; // SOURCE_SUBDIR as written, or empty
  // GIT_SUBMODULES as written: the paths it lists, none for `GIT_SUBMODULES ""`. Not set when it
  // is not given, which is every submodule. Read for a package built with the project.
  std::optional<std::vector<std::string>> submodules = {};
};

struct DepsRequest {
  std::filesystem::path project_root;
  ProfileName profile = ProfileName::dev;
  std::optional<int> jobs; // passed to each dependency's build
  // Declarations the last configure of the project stopped at. Each is pinned, built, and
  // recorded in the lockfile once built.
  std::vector<Declaration> declared;
  // Every FetchContent_Declare as the project's CMake files write it, variables not expanded, and
  // those the project's last configure here made: a declaration the lockfile records is used
  // before the configure makes it only when one of these names its source.
  std::vector<Declaration> written = {};
  // The MSVC runtime library the project links, which its dependencies are built for
  // (toolchain.md, "MSVC runtime library"). Read only with that runtime.
  MsvcRuntime msvc_runtime = {};
  // The macOS release and the architectures the project is built for, which its dependencies are
  // built for too (toolchain.md, "macOS target"). Read only on macOS.
  MacosTarget macos_target = {};
  // `[build] debug-dependencies` (toolchain.md, "User-facing profiles").
  bool debug_dependencies = false;
  // Declared packages the project's configure showed the store's copy cannot stand in for,
  // each with why ("CMakeLists.txt:12 changes its target `gtest`"): it changes their targets as
  // its own. Each is built in the project's tree from then on.
  std::map<std::string, std::string> in_tree = {};
  // The project takes every package it does not name from this machine (an open build): what a
  // declared library requires is the machine's too, so one that requires any is built in the
  // project's tree, never against a second copy from the index.
  bool open = false;
  // For a build for another system: the compiler of this machine and the manifest with its
  // settings, for libraries whose programs the build runs (toolchain.md, "Programs that run on this
  // machine"). Null when the target's programs run here, or this machine has no compiler.
  const Compiler* host = nullptr;
  const Manifest* host_manifest = nullptr;
  // The packages whose programs the project's own build was found to run.
  std::set<std::string> host_programs = {};
  // It is itself the build for this machine that a build for another system needs, which said
  // already which libraries it leaves out.
  bool on_host = false;
  // Another lockfile than lockfile_path() of the project (pure.md); empty: that one.
  std::filesystem::path lockfile = {};
};

// The project's lockfile: mud.lock beside mud.toml. A project without mud.toml has the mud.lock
// it brings beside its CMakeLists.txt, else `.mud/mud.lock`, so that mud adds no file to it.
std::filesystem::path lockfile_path(const std::filesystem::path& project_root);
inline std::filesystem::path lockfile_path(const DepsRequest& request) {
  return request.lockfile.empty() ? lockfile_path(request.project_root) : request.lockfile;
}
// What it holds, for the commands that read .mud without the project lock: a link to it in .mud
// is not followed.
Result<Lockfile> load_project_lockfile(const std::filesystem::path& project_root);

// The systems a pinned package is built on, as text ("windows", "linux and macos"), when the index
// entry it was pinned with leaves out the one mud runs on (index.md, "Systems"); else empty.
std::string built_elsewhere(const LockedPackage& package);

// One package of the graph: fetched, built and in the store.
struct ResolvedPackage {
  std::string name;
  std::string label;    // what status lines call it: "fmt 12.2.1", "mylib 4f1c2ab3d0"
  Pin pin;
  Settings settings;    // the manifest entry laid over the index entry
  std::string key;      // the full build key
  std::filesystem::path prefix;     // its store entry
  std::filesystem::path source_dir; // its source checkout
  std::vector<KnownUrl> urls;       // the normalised URLs that mean it (index.md)
  EntryMeta meta;
  std::vector<std::string> deps;         // direct dependencies, sorted
  std::vector<std::string> link_targets; // `settings.targets`, else the entry's default targets
  bool declared = false; // pinned for a FetchContent declaration of the project, not mud.toml
  std::string url_hash = {}; // declared: the URL_HASH of another algorithm it was checked with
  // No store entry (`prefix` is empty): FetchContent gets `source_dir`, the pinned source, as
  // FETCHCONTENT_SOURCE_DIR_<NAME>, and does with it what it does without mud (wrapped.md, "Built
  // with the project" and "FetchContent_Populate"). Declared: through the hook, which answers the
  // FetchContent_MakeAvailable. With `populate`: on the configure's command line.
  bool in_tree = false;
  // Pinned for a FetchContent_Populate: the FetchContent name, as written, whose
  // FETCHCONTENT_SOURCE_DIR_<NAME> gets `source_dir`. Empty otherwise.
  std::string populate = {};
  // It, or something it was built against, looked Vulkan up on the machine, so that what is under
  // VULKAN_SDK may be in what it installs and compiles its users with.
  bool vulkan_sdk = false;
  // One of DepsRequest::host_programs: its entry for this machine.
  std::filesystem::path host_prefix = {};
  // Its shared libraries, when it was asked for as one (asks_for_shared); empty otherwise.
  std::vector<std::filesystem::path> shared = {};
};

// A dependency of mud.toml that the build does not have by its Limits, and that nothing else in the
// graph needs.
struct LeftOut {
  std::string name;
  Limits only;                    // of its entry
  std::vector<std::string> find;  // its CMake package names besides its own
  std::string url;                // of its own source; empty for a package of the index
};

struct Graph {
  // Dependencies before dependents, ties by name. Packages the project's CMake declares are
  // here too, though in neither list below: the project links them itself.
  std::vector<ResolvedPackage> packages;
  std::vector<std::string> roots;        // the names in [dependencies], sorted
  std::vector<std::string> dev_roots;    // the names in [dev-dependencies], sorted
  std::vector<LeftOut> left_out;         // sorted by name
  // Warnings about mud.toml that hold only once the project's configure has settled: an
  // [overrides] entry looks unused until a FetchContent declaration that needs it is seen.
  std::vector<std::string> warnings;
  // The libraries of mud.toml that mud does not build (deps/unbuilt.hpp), by name. None of `packages`
  // is built against one.
  std::vector<UnbuiltLink> unbuilt;
  // What the packages took from this machine or looked for on it, and what each of those is:
  // machine_identity's answers.
  std::map<std::string, std::string> machine;

  const ResolvedPackage* find(std::string_view name) const; // null when absent
};

// The name in KeyInput::machine of the interpreter that `mud` chooses (toolchain.md, "Build
// environment").
inline constexpr std::string_view python_of_machine = "python";

// What `what`, a name of KeyInput::machine, is on this machine now; empty when it is not there.
std::string machine_identity(const std::string& what, const std::filesystem::path& home);

// The packages among `packages` whose programs the build configured in `build_dir` starts, or
// hands to what it starts, as built for the target: those without a `host_prefix`.
std::set<std::string> programs_run(const Tools& tools, const std::filesystem::path& build_dir,
                                   const std::vector<const ResolvedPackage*>& packages);

// The project's own programs in a build for another system (toolchain.md, "Programs that run on
// this machine"). The targets of those that its commands start or hand on, but for what
// `emulator`, the program of CMAKE_CROSSCOMPILING_EMULATOR, starts.
std::set<std::string> own_programs_run(const Tools& tools, const std::filesystem::path& build_dir,
                                       const std::string& emulator);
// Every program that the build configured in `build_dir` makes: its target -> its file.
std::map<std::string, std::string> own_program_files(const std::filesystem::path& build_dir);
// Puts the files of `made`, by target, in the place of those programs in the commands of
// `build_dir`'s build.ninja, which keeps its time of change.
Result<void> give_own_programs(const std::filesystem::path& build_dir,
                               const std::map<std::string, std::string>& made,
                               const std::string& emulator);
// The help for a build in `build_dir` for `target` that failed with `output` because a program did
// not start; empty when it failed for something else. `toolchain` is the project's toolchain file,
// and `replaced` says whether its programs were built for this machine.
std::string unstarted_program_help(const std::string& output,
                                   const std::filesystem::path& build_dir,
                                   const std::string& target, const std::string& toolchain,
                                   bool replaced);

// Makes every dependency of the manifest, and everything those turn out to need, exist in
// the store for the dependency profile that goes with `request.profile`, and writes the
// lockfile when it gained or changed an entry.
//
// A manifest without dependencies gives an empty graph and touches neither the disk nor the
// network. Otherwise this may use the network (to resolve a tag or branch the lockfile does
// not pin, and to fetch a source that is not in the store) and may take minutes.
//
// Prints its own status lines and warnings. Errors detected before anything is fetched or
// built carry exit_usage; all others exit_failure.
Result<Graph> ensure_dependencies(const Manifest& manifest, const DepsRequest& request,
                                  const Compiler& compiler, const Tools& tools);

// After a configure of the project that ran to the end: drops from the file `lockfile` every entry
// pinned for a FetchContent declaration that is neither in `declared`, the packages that
// answered the configure's declarations, nor pinned from one of `sources`, the URLs the
// project's FetchContent_Declare calls name. Returns true when the lockfile changed.
Result<bool> keep_declared(const std::filesystem::path& lockfile,
                           const std::set<std::string>& declared,
                           const std::set<std::string>& sources);

// What the generated project needs: the fields of gen's DependencyLinks.
struct LinkPlan {
  struct Find {
    std::string name;         // the CMake package name
    bool module_mode = false; // MODULE instead of CONFIG
    // The components of the linked targets, for a package that loads none without them
    std::vector<std::string> components = {};
  };
  std::vector<Find> finds;              // dependencies first
  std::vector<std::string> targets;     // the closure of [dependencies], dependents first
  std::vector<std::string> dev_targets; // what [dev-dependencies] adds to that
};
LinkPlan link_plan(const Graph& graph);
// The same for a part of the project that depends on `roots`, and in its tests on `dev_roots`: a
// member of a workspace. Names the graph lacks are passed over.
LinkPlan link_plan(const Graph& graph, const std::vector<std::string>& roots,
                   const std::vector<std::string>& dev_roots);

// What the hook is told for the project's own configure: every package of the graph, and on
// Linux what the platform's libraries and headers are, as a dependency's build is told. The
// Python names are on the tool allowlist when `tools` has an interpreter.
Result<HookState> hook_state(const Graph& graph, const Tools& tools, const Compiler& compiler);

// The install prefixes of the graph's packages, in graph order.
std::vector<std::filesystem::path> prefixes(const Graph& graph);

// Folders of the graph's packages that hold .pc files, absolute, in graph order.
std::vector<std::filesystem::path> pkgconfig_dirs(const Graph& graph);

// ---------------------------------------------------------------------------- add, remove, update

// One library to add.
struct AddEntry {
  std::string name; // with `@<version>`, that version of the index
  bool dev = false;
  Limits only = {};
  // At most one of `git`, `url` and `path` is set. With none, the package comes from the index.
  std::string git;
  std::string ref_kind; // "tag" | "branch" | "rev" | ""; only with `git`
  std::string ref;
  std::string url;
  std::string sha256;   // only with `url`; empty = download the archive and compute it
  // A folder: absolute, or relative to the current folder. Written relative to the project.
  std::filesystem::path path;
  bool from_machine = false; // installed on this machine, not built; with no source
  // The package of the same request that it was added for: removing that one removes it too.
  std::string with = {};
};

struct AddRequest {
  std::filesystem::path project_root;
  std::vector<AddEntry> entries;
  // The folder of the member of the workspace `project_root` whose mud.toml is edited
  // (Member::dir); empty when the project is no workspace.
  std::string member = {};
  // When non-empty and mud.toml does not exist, start from this manifest text and create
  // mud.toml only when the whole add succeeds.
  std::string initial_manifest;
};

// A library that stays below a newer version, which may break code written for the one it is at.
struct Held {
  std::string name;
  std::string version;
  std::string beyond; // the newest version there is
};

struct Added {
  std::string name;
  std::string label; // "fmt 12.2.1"; of one from the machine its name
  std::string table; // "dependencies" | "dev-dependencies"
  // The [cmake] from-machine and pkg-config-from-machine entries it took over, which were
  // removed from mud.toml in the same step.
  // Each as the key it was in and the name.
  std::vector<std::pair<std::string, std::string>> moved_from_machine = {};
  std::optional<Held> held = {}; // when nobody named a version
  // One that mud did not build and does now: "this machine's" or "the prebuilt one".
  std::string in_place_of = {};
  // The member of the workspace whose settings for it the new entry has too.
  std::string settings_of = {};
  // AddEntry::from_machine: the version that mud could build instead; empty when it cannot.
  bool from_machine = false;
  std::string buildable = {};
};

// A library an add names that mud.toml has already, as the add asks for it: its entry stays.
struct Kept {
  std::string name;
  std::string label; // "fmt 12.2.1": what mud.lock pins, else what mud.toml says
  std::string table; // "dependencies" | "dev-dependencies"
  Limits only = {}; // the builds that have it

  bool operator==(const Kept&) const = default;
};

struct AddResult {
  std::vector<Added> entries; // a name given twice is one of them
  std::vector<Kept> kept;     // likewise; with nothing in `entries`, no file was changed
  bool created_manifest = false;
};

// Adds the entries to the manifest and pins them in the lockfile: all that are not there already, or
// on any error none. Fetches and builds nothing. Uses the network only to refresh the index, to resolve a tag
// or branch, or to hash an archive.
Result<AddResult> add_dependencies(const AddRequest& request);

struct Removed {
  std::string name;
  std::string table;
  // The entries its add had taken off [cmake] from-machine and pkg-config-from-machine, which are
  // there again: each as the key and the name.
  std::vector<std::pair<std::string, std::string>> back_to_machine = {};
  std::string with = {}; // not named itself: the named one that its add had brought it with
};

// Removes the named entries, and those an add brought along with them (AddEntry::with), from the
// manifest and the lockfile. Nothing is changed when any of the names is not a dependency.
// `member`: as in AddRequest.
Result<std::vector<Removed>> remove_dependencies(const std::filesystem::path& project_root,
                                                 const std::vector<std::string>& names,
                                                 const std::string& member = {});

// The dependencies that an add brought along with another one, by name, with that one.
std::map<std::string, std::string> added_along(const std::filesystem::path& project_root);

struct Updated {
  std::string name;
  std::string before; // label before; empty when the lockfile had no such entry
  std::string after;  // label now; empty when the entry went: nothing needs it any more
};

struct UpdateResult {
  std::vector<Updated> changed; // only the entries that did
  std::vector<Held> held;
};

// A package that the project's last build used, and what it was built against.
struct BuiltPackage {
  std::string version;        // empty when it is not from the index
  std::string source;         // source_identity
  std::set<std::string> deps;
};
using BuiltPackages = std::map<std::string, BuiltPackage>;

// Resolves the named packages again (all of them when `names` is empty), takes out those that
// nothing needs any more (lockfile.md, "What a pin is needed by") and rewrites the lockfile.
// `built`: of the project's last builds. Fetches and builds nothing.
Result<UpdateResult> update_dependencies(const std::filesystem::path& project_root,
                                         const std::vector<std::string>& names,
                                         const BuiltPackages& built);

} // namespace mud
