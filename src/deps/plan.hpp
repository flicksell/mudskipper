// Internal to deps: every decision of the dependency engine, as plain data in and plain data
// out. Nothing here starts a process, touches the disk or calls a module whose work needs one;
// the engine (engine.cpp) gathers the data, calls these, and acts on the answers.
// Rules: docs/contracts/interception.md, index.md, lockfile.md and cli.md.
#pragma once
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "deps/deps.hpp"
#include "index/index.hpp"
#include "intercept/intercept.hpp"
#include "lockfile/lockfile.hpp"
#include "spec/spec.hpp"
#include "store/store.hpp"
#include "util/result.hpp"

namespace mud::deps {

// ---------------------------------------------------------------------------- manifest and index

// One entry of [dependencies], [dev-dependencies] or [overrides], independent of how manifest
// spells it.
struct ManifestDep {
  std::string name;
  bool dev = false;
  // An entry of [overrides]: it settles the package wherever the graph needs it, as a
  // dependency's entry does, but makes it neither a dependency nor a root (manifest.md).
  bool is_override = false;
  // From [overrides]: `is_override`, or a dependency of a workspace's members that the root's entry
  // stands in for.
  bool settles = false;
  // Dependency::profiles.
  std::vector<std::string> profiles = {};
  // A dependency that the profile of the build does not have (manifest.md, "Dependencies of some
  // profiles"): also `is_override`, since it steers the package if something else needs it and
  // makes it no root, but pinned whether the graph needs it or not.
  bool left_out = false;
  // The manifest's own source, as asked for: git without a commit, url with its hash (which
  // `mud add --url` without --sha256 leaves empty until the archive is hashed). Unset: the index.
  std::optional<Pin> source;
  std::string version; // index entries only: the lowest version accepted; empty or "*" = any
  std::vector<std::pair<std::string, std::string>> asked = {}; // Dependency::asked
  Settings settings;
  // Not in mud.toml: declared with FetchContent by the project's CMake. `source` is then the
  // complete pin, and the package is linked by the project, not by mud's targets.
  bool declared = false;
  // Declared from a source that is not the index entry's of the same name: built from that
  // source as the declaration builds it, without the index entry's settings.
  bool unindexed = false;
  // Pinned for a FetchContent_Populate, by the project's configure (`declared`) or a
  // dependency's: the FetchContent name as written. The package is only fetched.
  std::string populate = {};
};

// What one package is built from: a manifest entry laid over an index entry, laid over the
// library's own file once it is read (index.md, "How a manifest entry and an index entry
// combine").
struct PackageSpec {
  std::string name;
  bool from_index = false;   // the source is the index entry's
  Pin source;                // from_index: the index's complete pin; else as the manifest asks
  std::string index_version; // from_index only
  std::string min_version;   // from_index only: what the manifest asks for; empty = any
  bool settled = false;      // min_version is of [overrides] (settles_version)
  Settings settings;
  // from_index only: what the index changes in that version's source, and why nobody should start
  // using it, if anybody should not.
  SourceChanges changes = {};
  std::string withdrawn = {};
  std::string index_entry;   // the text of the index entry the settings came from, if any
  // The systems that index entry is built on; empty: every one.
  std::vector<std::string> systems = {};
};

// The entry the manifest gives for package `name`: its [dependencies], [dev-dependencies] or
// [overrides] entry, or null. Wherever the graph needs `name`, this entry is laid over the index
// entry, and it wins over anything else that would say where the package comes from.
const ManifestDep* manifest_entry(const std::vector<ManifestDep>& entries, std::string_view name);

// `own` is the settings of the library's own file (index.md, "The library's own file"), read
// once its source is fetched, or null: the lowest layer, under the index's and the manifest's.
// Errors carry exit_usage: a name with no source that the index lacks, a version higher than
// the index has, a `module-only` name that is neither the package's name nor in `find` once the
// layers are laid over each other (names compared without regard to case).
Result<PackageSpec> combine(std::string_view name, const ManifestDep* manifest,
                            const IndexEntry* index, const Settings* own = nullptr);

// The lowest versions a build asks for, by package: from the project's mud.toml, and from the
// libraries of its graph (index.md, "Which version a build uses").
using Minimums = std::map<std::string, std::string>;

// Whether `entry` says which version of the index is used, whatever others ask for: an [overrides]
// entry with a version.
bool settles_version(const ManifestDep& entry);

// Those that the project's own entries give. An entry with a source of its own gives none.
Minimums minimums_of(const std::vector<ManifestDep>& entries);

// The version of `name` to use when `minimum` is the lowest one asked for (empty: none is): the
// newest without one, else the lowest that is not lower and fits together with it
// (compatible_versions). A withdrawn version is passed over, and so is a pre-release that
// `minimum` does not name. Null when the index has no such library.
// Errors (exit_usage): every version is lower, withdrawn or beyond a breaking release, or only
// pre-releases are left and `minimum` names none. `passed_over`, when given, is set to
// what to say when `minimum` names a withdrawn version that another one stands in for.
Result<const IndexEntry*> choose_version(const Index& index, std::string_view name,
                                         std::string_view minimum,
                                         std::string* passed_over = nullptr);

// The version that a library which is at `pinned`, or for which `minimum` is asked (either may be
// empty), moves to when nobody names one: the newest that fits together with it. The pin counts
// unless `minimum` is higher. Null and errors as for choose_version.
Result<const IndexEntry*> updated_version(const Index& index, std::string_view name,
                                          std::string_view pinned, std::string_view minimum);

// The newest version of `name`, when it is higher than `version` and does not fit together with
// it: what nobody gets without naming it. Null when there is none.
const IndexEntry* version_beyond(const Index& index, std::string_view name,
                                 std::string_view version);

// The error (exit_usage) of two parts of a build that ask for versions of `name` that do not fit
// together. Each is who asks, as messages name it, and the version. `named`: the project's own
// [dependencies] have `name`.
Error versions_apart(const Index& index, std::string_view name,
                     std::pair<std::string, std::string> one,
                     std::pair<std::string, std::string> other, bool named);

// The same for the members of a workspace, of which one asks for the version of `entry` and
// another for one that does not fit together with it; nullopt when they all agree.
std::optional<Error> members_apart(const Index& index, const ManifestDep& entry);

// "fmt@11.2.0" -> {"fmt", "11.2.0"}; the version is empty when there is no `@`.
std::pair<std::string, std::string> name_and_version(std::string_view text);

// The version of `name` that a command names. Errors (exit_usage) name the versions there are.
Result<const IndexEntry*> named_version(const Index& index, std::string_view name,
                                        std::string_view version);

// The entries a build takes from `index`: one version of each library.
struct Selection {
  Index index;
  std::set<std::string> kept;     // those at the version the lockfile pins
  std::set<std::string> unproven; // of those, the ones at a version `index` does not have
  // Those that the lockfile pins to a source of their own and `entries` does not have: at the
  // version whose settings go with that source, which counts only when a library of the graph
  // gives one.
  std::set<std::string> settings_only;
  std::vector<std::string> warnings;
};
// A version that `lockfile` pins stays while it is not lower than what `minimums` asks for, is
// from the index's source, and is the one that `entries`, the project's own, settle (when the
// index has that one); its settings are those the lockfile recorded as far as recorded_entry
// allows, unless `trying` (MUD_REGISTRY answers instead of them). Any other library is at
// choose_version's. A library for which that fails is in the result at its newest version, and
// the error comes when it is asked for (combine).
Result<Selection> select_versions(const Index& index, const std::vector<ManifestDep>& entries,
                                  const Minimums& minimums, const Lockfile& lockfile, bool trying);

// `error` of combine for the manifest entry `name` with a guess at what it was meant to be, when
// it has no source and `index` no such package.
Error with_guess(Error error, std::string_view name, const ManifestDep* manifest,
                 const Index& index);

// ---------------------------------------------------------------------------- the lockfile

// Who asks for a package, and so says what its lockfile entry has to be: exactly one of `spec`
// and `declaration`. A lockfile entry is untrusted (lockfile.md, "What an entry may do"): it is
// never where a build learns that a package exists, only where it looks up the pin of one that
// something else asks for.
struct LockQuestion {
  std::string name;
  const PackageSpec* spec = nullptr;        // from mud.toml, a library's, or the index
  const Declaration* declaration = nullptr; // from the CMake of the project or a dependency
  bool of_dependency = false;               // the declaration is a dependency's populate
};

struct LockAnswer {
  // What a build uses of the entry, made anew of the keys that were checked; empty when the
  // package is pinned afresh.
  std::optional<LockedPackage> package = {};
  // The commit or hash is not only the lockfile's word: what asks gives it, or it is checked
  // when the source is fetched. Otherwise the remote is asked first (check_pinned_commit), or
  // the archive checked against its `url-hash`.
  bool proven = false;
  // Set when the entry claimed to be what mud.toml or the index asks for and is not: names the
  // source it had.
  std::string warning = {};
};

// The one way from an entry of a lockfile to a pin. An error (exit_usage) names an entry that no
// mud writes for what is asked.
Result<LockAnswer> ask_lockfile(const LockQuestion& question, const LockedPackage& locked);

// The source of `package` as its repository is asked about it (source.hpp, check_pinned_commit).
Pin asked_pin(const LockedPackage& package);

// What of a pin is remembered once it is known to be right (pin_known): its source string, and
// its `url-hash`.
std::string pin_claim(const LockedPackage& package);

// What a build does with one package's lockfile entry (lockfile.md, "Behaviour").
struct PinPlan {
  enum class Action {
    keep,    // the lockfile's entry stands
    set,     // `package` replaces it; no network
    resolve, // `package.source` is a git request to resolve with git ls-remote
  };
  Action action = Action::keep;
  LockedPackage package;
  std::string warning = {}; // LockAnswer::warning
  bool proven = true;       // LockAnswer::proven; a new pin is
};

// `locked` is the lockfile's entry of that name, or null. With null the package is pinned
// afresh, which is also what `mud update` does to a name. Fails as ask_lockfile, which decides
// whether the entry is kept. A new pin records `spec.index_entry`; a kept one is given it when it
// records another (or none) and the index still has the release it was pinned to.
Result<PinPlan> plan_pin(const PackageSpec& spec, const LockedPackage* locked);

// Whether `locked`, which has a version, comes from where `index`, an entry of that library, comes
// from (lockfile.md, "Behaviour"): exactly its pin at its version, else a release beside it.
bool from_same_source(const IndexEntry& index, const LockedPackage& locked);

// The index entry that `locked` records, as far as it may stand in for `index`, the index's own
// entry of that version, or of its newest when it lacks that one (lockfile.md, "Index entries"):
// the index's, with the recorded settings that only say how the pinned source is built, at the
// release that is pinned. Empty when it may not; `refused` then says why, unless it is that
// `locked` itself is not kept.
struct RecordedEntry {
  std::optional<IndexEntry> entry = {};
  std::string refused = {};
};
RecordedEntry recorded_entry(const IndexEntry& recorded, const IndexEntry& index,
                             const LockedPackage& locked);

// Whether a build refreshes the index before it pins (index.md, "When it is refreshed"):
// `always` when a dependency from the index names a package the index lacks, asks for a higher
// version than it has, or is pinned to a version it lacks, unless `lockfile` pins one with a
// recorded entry that may be used;
// `if_stale` when one is not pinned by `lockfile` yet; nullopt when the lockfile pins every one, so
// that a locked build never waits for the network. A recorded entry needs the index's entry of
// that name, so it does not stand in for a missing one.
std::optional<IndexRefresh> index_refresh_for(const std::vector<ManifestDep>& entries,
                                              const Lockfile& lockfile, const Index& index);

// The lockfile operations, here so that the decisions are testable on their own.
const LockedPackage* find_locked(const Lockfile& lockfile, std::string_view name);
void put_locked(Lockfile& lockfile, LockedPackage package); // add or replace, sorted by name
bool erase_locked(Lockfile& lockfile, std::string_view name);

// "fmt 12.2.1", "mylib v1.2", "other 4f1c2ab3d0", "arch" (cli.md, "Output").
std::string label(const LockedPackage& package);

// The entries that differ between two lockfiles, by name.
std::vector<Updated> lock_changes(const Lockfile& before, const Lockfile& after);

// ---------------------------------------------------------------------------- add, remove, update

// The dependency of `manifest` that `request` names, when it is there as `request` asks for it: with
// no version and no source named, or with those it has. `folder` holds the mud.toml.
std::optional<Kept> already_there(const AddEntry& request, const std::filesystem::path& folder,
                                  const std::vector<ManifestDep>& manifest,
                                  const Lockfile& lockfile);

// Checks what `mud add` is asked for and returns the entry to write in the mud.toml of `folder`. An
// index entry comes back with the version `request` names, else the newest that fits together with
// `beside`, the version the project has of it already (empty: none), and no source.
// `url_owner` is the index package the request's URL belongs to, when it belongs to one. Errors
// carry exit_usage.
Result<ManifestDep> plan_add(const AddEntry& request, const std::filesystem::path& folder,
                             const std::vector<ManifestDep>& manifest,
                             const Index& index, const std::optional<std::string>& url_owner,
                             std::string_view beside = {});

// The table each name is removed from. An error (exit_usage) when any name is not a dependency.
Result<std::vector<Removed>> plan_remove(const std::vector<std::string>& names,
                                         const std::vector<ManifestDep>& manifest);

struct UpdatePlan {
  std::vector<std::string> repin;     // manifest dependencies to pin afresh, sorted
  std::vector<std::string> indirect;  // lockfile entries that only other libraries can need, sorted
  std::vector<std::string> redeclare; // entries of FetchContent declarations to resolve again
};
// Errors (exit_usage): a name that is neither a dependency nor in the lockfile. An entry of a
// FetchContent declaration that mud.toml does not name is resolved again, whoever needs it.
Result<UpdatePlan> plan_update(const std::vector<std::string>& names,
                               const std::vector<ManifestDep>& manifest,
                               const Lockfile& lockfile);

// The packages of `lockfile` that `manifest`, a declaration or a library of these needs, with those
// themselves (lockfile.md, "What a pin is needed by"): what a library needs is what the project's
// last build of this version built it against, what the index's builds did, and what its entry
// names. Nullopt when none of these says it of one of the libraries.
std::optional<std::set<std::string>> needed_packages(const std::vector<ManifestDep>& manifest,
                                                     const Lockfile& lockfile, const Index& index,
                                                     const MeasuredNeeds& measured,
                                                     const BuiltPackages& built);

// ---------------------------------------------------------------------------- declarations

// The package a FetchContent declaration of the project means, under `map` (index and
// mud.toml): the package its URL belongs to, else the index package whose name or CMake package
// name it has (the declaration's source then takes that package's place), else its own name in
// lower case. Empty when mud.toml names that package, by its URL or by name, which then takes
// the place of the declaration. Error (exit failure): a name that is not a valid package name.
Result<std::optional<std::string>> declared_package(const Declaration& declaration,
                                                    const NameMap& map,
                                                    const std::vector<ManifestDep>& manifest);

// The entry of mud.toml that a declaration names: by its URL's package, else by its own name,
// else by the package that has its name as a CMake package name; null when there is none.
const ManifestDep* declared_entry(const Declaration& declaration, const NameMap& map,
                                  const std::vector<ManifestDep>& manifest);

// The error of a declared package that requires `needed`, which an open build leaves to the
// machine (DepsRequest::open): store_cannot_stand_in gives it a reason.
std::unexpected<Error> machine_dependency_error(std::string_view name, std::string_view needed);

// Why the store's build of `name`, a declared package, cannot stand in for the library
// FetchContent would have built in the project's tree, read from the error its build ended with
// (wrapped.md, "Built with the project"): what it installs is refused (a shared library, no
// usable CMake package, a package without targets, nothing), or mud cannot build it on its own,
// where the project's settings do not reach it. A short reason ("it installs a shared library"),
// or nullopt for any other error: one about another package, a source that cannot be fetched, a
// leak.
std::optional<std::string> store_cannot_stand_in(std::string_view name, const Error& error);

// `written`, a FetchContent_Declare as the project's files write it, with what its variables give
// when it is the declaration `locked` was pinned for; empty when it cannot be: another URL,
// GIT_TAG or hash. A lockfile entry of a declaration is used before the project's configure makes
// that declaration only when one of its files writes it so.
std::optional<Declaration> declaration_written(const Declaration& written,
                                               const LockedPackage& locked);

// The GIT_TAG of a declaration without the `origin/` of a remote-qualified branch: FetchContent
// clones the repository as the remote `origin`, and `origin/main` is its branch `main`.
std::string declared_ref(std::string_view git_tag);

// The SOURCE_SUBDIR of a declaration as the `subdir` of its package: the folder, with a trailing
// `/` and `./` parts dropped, or empty for none and for one that names a variable no file
// expands (`${...}`). Error: one that leads outside the source, or that check_subdir refuses.
Result<std::string> declared_subdir(std::string_view source_subdir);

// The package mud makes of a FetchContent_Populate in `dependency`'s configure: `<dependency>-`
// and the FetchContent name in lower case, each character a package name cannot hold made `-`,
// at most 64 characters (PPQSort's `PackageProject.cmake` is `ppqsort-packageproject-cmake`).
std::string populated_package(std::string_view dependency, std::string_view fetchcontent_name);

// A FetchContent URL_HASH, `<algorithm>=<hash>`: the algorithm as CMake names it (MD5, SHA1,
// SHA224, SHA256, SHA384, SHA512, SHA3_224, SHA3_256, SHA3_384, SHA3_512) and the hash in lower
// case. Empty when the algorithm is none of those or the hash is not hexadecimal of its length.
struct UrlHash {
  std::string algorithm;
  std::string hex;

  // `<algorithm>=<hash>` in lower case, as the lockfile's `url-hash` records it.
  std::string recorded() const;
};
std::optional<UrlHash> parse_url_hash(std::string_view hash);

// The SHA-256 a URL_HASH declares, in lower case; empty when it declares none or another
// algorithm.
std::string declared_sha256(std::string_view hash);

// ---------------------------------------------------------------------------- the discovery loop

// The package a lookup means: a FetchContent request with a declared URL by that URL only
// (`url_key` is its normalised form), anything else by its name or one after NAMES, ignoring case.
std::optional<std::string> package_for(const Request& request, std::string_view url_key,
                                       const NameMap& map);

// One lookup of a request log with the package it maps to.
struct Lookup {
  Request request;
  std::string url_key; // normalize_url(request.url), or empty
  std::optional<std::string> package;
  // When `package` is empty because packages share `url_key` and nothing in the request says
  // which it means: those packages (index.md, "Shared repositories").
  std::vector<UrlClaim> shared = {};
};

// A part of a library that another package provides (interception.md, "A library split over
// several packages").
struct MissingPart {
  std::string name;    // its CMake package name: "Qt6Svg"
  std::string package; // the package that provides it: "qtsvg"
  bool operator==(const MissingPart&) const = default;
};

// The packages that the find_package `requests[at]`, which a store entry answered and which found
// nothing, went without: those that the lookups nested in it that mud answered "not found" mean.
// With required components, only the lookups a component names (`Qt6Svg` for Svg of Qt6), when
// there are any, and then every required component that means a package so. Each package once.
std::vector<MissingPart> missing_parts(const std::vector<const Request*>& requests, std::size_t at,
                                       const NameMap& map);

// The error for a FetchContent request of `self` whose URL the packages of `shared` share,
// when nothing in it says which it means.
Error shared_url_error(std::string_view self, const Request& request,
                       const std::vector<UrlClaim>& shared);

// How a lookup was decided, as a recorded resolution keeps it.
struct RecordedLookup {
  bool fetch_content = false;
  std::string name;
  std::string url_key;
  bool required = false;
  Request::Answer answer = Request::Answer::not_found;
  std::optional<std::string> package;
  // "added" (to the dependency set), "promoted", "refused" (left not found), "skipped" (maps to
  // the package itself or to one already in the set), "answered" (by the hook).
  std::string decision;
  std::vector<std::string> names = {}; // Request::names

  bool operator==(const RecordedLookup&) const = default;
};

struct PassInput {
  std::string self;
  std::vector<Lookup> lookups;    // in the order the hook saw them
  std::set<std::string> deps;     // the current dependency set
  std::set<std::string> roots;    // the names in [dependencies]
  std::vector<std::string> stack; // the packages whose resolution led here, outermost first
  bool configure_failed = false;
  // What the failed configure wrote to stderr. A refused optional lookup is promoted only when
  // its CMake errors name it; with none to read, the last one is.
  std::string configure_errors = {};
  NameMap names = {}; // what CMake package names mean
};

struct Addition {
  std::string package;
  std::string lookup; // the name as the library wrote it
  bool fetch_content = false;
  bool promoted = false;
};

struct PassDecision {
  std::vector<Addition> added;                 // in log order, each package once
  std::vector<std::string> optional_not_found; // CMake names, sorted, each once
  // CMake names the package's own Find modules or config files found; sorted, each once.
  std::vector<std::string> own_lookups;
  std::vector<std::string> warnings;
  bool cut = false;             // an optional cycle was cut: the resolution is not recorded
  bool configure_error = false; // the configure failed and nothing here explains it
  // A required lookup of a system-allowlist package that the machine does not have: the CMake
  // name. The configure failure is then this, not a generic one.
  std::optional<std::string> missing_system;
  // The same for a build tool, when the configure failed, and for Python on a machine without it.
  std::optional<std::string> missing_tool;
  std::vector<RecordedLookup> record;
};

// Whether `request` is a lookup of the Python interpreter that was not answered. Python is a build
// tool like the others, but its names are on the tool allowlist only on a machine that has one
// (interception.md, "Allowlists").
bool needs_python(const Request& request);

// What one pass of the loop does with the request log (interception.md, "The discovery
// loop", steps 3 and 4, and "Cycles"). Errors: a required lookup that maps to nothing, one
// the store's copy rejected, a required cycle. All exit_failure.
Result<PassDecision> decide_pass(const PassInput& input);

// The warning for every optional lookup that was refused a package which ended up in the graph
// only because another package requires it (interception.md, "The discovery loop"). `lookups`
// holds each package's final lookups, by package; `graph` every package of the graph. Decided
// once the graph is complete, so that it does not depend on the order packages were resolved
// in.
std::vector<std::string>
not_offered_warnings(const std::map<std::string, std::vector<RecordedLookup>>& lookups,
                     const std::set<std::string>& graph, const std::set<std::string>& roots);

// A FetchContent_Populate that a package's configure made, as its declaration has it.
struct Populated {
  std::string name; // the FetchContent name, as written
  std::string url;
  bool git = true;
  std::string ref;
  std::string hash;
  std::string where; // for messages

  bool operator==(const Populated&) const = default;
};

// A recorded resolution: the dependency set a loop ended with and every lookup it saw.
struct Resolution {
  std::vector<std::string> deps; // sorted
  std::vector<RecordedLookup> lookups;
  std::map<std::string, std::string> trimmed = {}; // what trimming switched with that set
  // What it took from the machine with that set, by the names of KeyInput::machine, sorted. What
  // each is now is for whoever uses the record to find out.
  std::vector<std::string> machine = {};
  // What its configure populates, whose packages are in `deps`: the record is where a later build
  // learns of them, never the lockfile.
  std::vector<Populated> populated = {};
  // The packages of KeyInput::host_programs with that set, sorted.
  std::vector<std::string> host_programs = {};

  bool operator==(const Resolution&) const = default;
};

// Valid when, under `map` and `roots`, every lookup maps to the same package and every
// optional lookup would be decided the same way. A package of the dependency set that only
// optional lookups answered from the store account for must still be a root name: otherwise the
// record would hand it to a project that does not offer it.
bool resolution_valid(const Resolution& resolution, const NameMap& map,
                      const std::set<std::string>& roots);

// The file under <home>/resolved/: every resolution recorded under one resolution id. A file
// that does not parse is no record at all: deleting resolved/ changes no result.
std::string resolutions_json(const std::vector<Resolution>& resolutions);
std::vector<Resolution> parse_resolutions(std::string_view json_text);
// Adds `resolution`, replacing one with the same dependency set.
void add_resolution(std::vector<Resolution>& resolutions, Resolution resolution);

// Whether `output`, what the failed steps of a build printed, says that it was refused a write:
// what a build that writes into its read-only source gets (store.md, "Sources").
bool denied_write(std::string_view output);

// ---------------------------------------------------------------------------- the graph

// `deps_of`: package -> its direct dependencies. The closure of `start`, in build order:
// dependencies before dependents, ties by name.
std::vector<std::string> build_order(const std::map<std::string, std::vector<std::string>>& deps_of,
                                     const std::vector<std::string>& start);
// The same closure in link order: dependents before dependencies, ties by name.
std::vector<std::string> link_order(const std::map<std::string, std::vector<std::string>>& deps_of,
                                    const std::vector<std::string>& start);

// The targets a package links: its `targets` setting, checked against what it exports, else
// its default targets. A root or dev dependency with neither is an error.
Result<std::vector<std::string>> link_targets(std::string_view name, const Settings& settings,
                                              const EntryMeta& meta, bool root);

// Of the config packages that cannot be used, `configs` (not empty), the one an error is about:
// the first that has the package's name or one of its `find` names, else the first.
BrokenConfig named_config(const std::vector<BrokenConfig>& configs, std::string_view name,
                          const std::vector<std::string>& find);

// Why a config package cannot be used, as one line: without the `CMake Error at <file>:<line>`
// that CMake puts above what the file itself says.
std::string config_error(const BrokenConfig& config);

// The components of `exported`'s targets that are in `targets`, or of all of them when `targets`
// is empty; sorted, each once. Empty for a package that loads without components.
std::vector<std::string> components_of(const ExportedPackage& exported,
                                       const std::set<std::string>& targets);

// The CMake package names an entry answers to: its exported packages, then its own name and
// `find` names that none of those spells.
std::vector<KnownName> known_names(const ResolvedPackage& package);

// What a build that sees `package` is told about it, or does with it, that its build key does not
// say, as canonical JSON: KeyInput::given.
std::string given_json(const ResolvedPackage& package);

// What the hook is told about one package. `closure` holds everything it was built against,
// dependencies first.
KnownPackage known_package(const ResolvedPackage& package,
                           const std::vector<const ResolvedPackage*>& closure);

// What the hook is told about `packages`, each with the closure of what it was built against,
// found among `all`. A CMake package name that one of `packages` owns (its own name or a `find`
// name) is left out of any other that merely installs a config file by that name.
std::vector<KnownPackage> known_packages(const std::vector<const ResolvedPackage*>& packages,
                                         const std::map<std::string, const ResolvedPackage*>& all);

// ---------------------------------------------------------------------------- system packages

// The help for a system-allowlist package that a library requires and the machine lacks: the
// command that installs it on the Linux distribution `os_release` (the text of
// /etc/os-release) describes, or a general instruction.
std::string system_install_help(std::string_view cmake_name, std::string_view os_release);

// Whether a library's build uses the interpreter `python`, or would if there were one: its
// configure looked Python up, found the program by a find of its own (in `cache_text`, the
// CMakeCache.txt), or wrote it into `build_ninja`. That it was given Python says nothing: every
// library is.
bool uses_python(const std::vector<Request>& requests, std::string_view cache_text,
                 std::string_view build_ninja, const std::filesystem::path& python);

// Of the finds of a dependency's own files that ended not found, the libraries of the system
// allowlist's packages (interception.md, "What the platform lacks"), sorted: "xcb-cursor". Not one
// whose variable a later find gave a value in `cache_text`, the CMakeCache.txt, nor a name of
// `platform`, the libraries this machine has.
std::vector<std::string> platform_lacks(const std::vector<MissingFind>& missing,
                                        std::string_view cache_text,
                                        const std::vector<std::string>& platform);
// Their names for a message, the first six; and how to install them.
std::string platform_lacks_text(const std::vector<std::string>& libraries);
std::string platform_lacks_help(const std::vector<std::string>& libraries,
                                std::string_view os_release);

} // namespace mud::deps
