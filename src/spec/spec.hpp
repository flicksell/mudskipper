// The words every dependency module shares: a source pinned to exact content, and the
// settings that say how one library is built and used. The manifest and the index both
// describe a dependency with these. Rules: docs/contracts/manifest.md ("Dependencies"),
// index.md and lockfile.md ("Source strings").
#pragma once
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "util/result.hpp"

namespace mud {

// The `submodules` setting: which git submodules of a source are fetched with it
// (store.md, "Submodules"). Empty = none.
struct Submodules {
  bool all = false;               // `true`: every submodule, recursively
  std::vector<std::string> paths; // listed paths, sorted, without duplicates; empty when `all`
  // Of `paths`, only those the commit has: a listed path it does not have is left out rather
  // than an error. Set for a version the list was not written for (a project's declaration of
  // another version than the index entry's). Not part of the source's identity: what is
  // fetched follows from the commit and the list.
  bool only_present = false;

  bool empty() const { return !all && paths.empty(); }
  bool operator==(const Submodules&) const = default;
};

// What is wrong with one listed submodule path, or an empty string: it must be relative, with
// `/` separators, no empty, `.` or `..` segment, and only letters, digits and `_ . + - @`.
std::string check_submodule_path(std::string_view path);

// One file that the index lays over a source, or a patch it applies (index.md, "Patches and
// files"). Known by its path and its hash: a lockfile records these and not the text.
struct SourceChange {
  std::string path; // below `patches/` or `files/`, with `/`
  std::string sha256;
  std::string text;

  bool operator==(const SourceChange& other) const {
    return path == other.path && sha256 == other.sha256;
  }
};

// What the index changes in one version's source once it is fetched, each list by path.
struct SourceChanges {
  std::vector<SourceChange> patches; // applied first, in this order
  std::vector<SourceChange> files;   // then placed over the source

  bool empty() const { return patches.empty() && files.empty(); }
  bool operator==(const SourceChanges&) const = default;
};

// A source resolved to exact content: a git commit, or an archive with a known hash. Or a
// folder on disk (manifest.md, "path"), which nothing pins: its content is what is there.
struct Pin {
  enum class Kind { git, url, path };
  Kind kind = Kind::git;
  std::string url; // as written in the manifest or the index; path: the folder as written

  // path only, filled in for a build and in no lockfile: they differ between machines. The
  // folder, absolute with `/`, and a fingerprint of its files (store.md, "Path sources").
  std::string dir;
  std::string fingerprint;

  // git only. What was asked for, kept so that a changed manifest entry can be told from an
  // unchanged one. `ref_kind` is "tag", "branch", "rev", or empty for the default branch;
  // `ref` is empty exactly when `ref_kind` is.
  std::string ref_kind;
  std::string ref;
  std::string commit; // git only: the full 40-character SHA, lower case

  std::string sha256; // url only: of the archive, lower-case hexadecimal

  // git only: the submodules fetched with the commit, from the package's settings. Pinned by
  // the commit (each is checked out at its gitlink), so not part of the lockfile's source
  // string; part of the source identity, because it changes what the source folder holds.
  Submodules submodules;

  // What the index changes in it, from the version's entry. Not in the lockfile's source string,
  // which says where the source comes from; part of the source identity.
  SourceChanges changes = {};

  bool operator==(const Pin&) const = default;
};

// The lockfile form: "git+<url>?tag=<tag>#<commit>", "git+<url>#<commit>",
// "url+<url>#sha256=<hash>", "path+<path as written>".
std::string to_source_string(const Pin& pin);
// Errors carry exit_usage: a source string is only ever read from a lockfile.
Result<Pin> parse_source_string(std::string_view text);

// What the content is, without what was asked for: "git+<url>#<commit>" or
// "url+<url>#sha256=<hash>", and for a git pin with submodules "&submodules=*" (all) or
// "&submodules=<path>,<path>" (sorted) after the commit; "path+<dir>#<fingerprint>" for a folder.
// "&changes=<SHA-256>" ends that of a source with patches or files of the index.
// Two pins with the same identity are the same source.
std::string source_identity(const Pin& pin);

// The first 16 hexadecimal characters of the SHA-256 of source_identity(pin). Names the
// source's folder in the store.
std::string source_id(const Pin& pin);

// What one platform adds to a `sources` recipe (backends.md).
struct SourcesPart {
  std::vector<std::string> files;   // globs relative to the source folder
  std::vector<std::string> defines; // NAME or NAME=VALUE
  std::vector<std::string> links;   // system libraries: util/links.hpp

  bool operator==(const SourcesPart&) const = default;
};

// One more library of a `sources` entry, built beside its main one (backends.md, "More
// libraries"): the same keys as the top level of `sources`, without platforms.
struct SourcesLibrary {
  SourcesPart all;
  std::vector<std::string> include; // may be empty: it has its main library's
  std::vector<std::string> headers; // globs; empty = every header under its `include`

  bool operator==(const SourcesLibrary&) const = default;
};

// `build = "sources"`: mud writes the CMake build (backends.md, "sources").
struct SourcesRecipe {
  SourcesPart all;
  // Public include folders, relative to the source folder. Empty = `include`, or the source
  // folder itself when it has none.
  std::vector<std::string> include;
  std::vector<std::string> headers; // globs; empty = every header under `include`
  std::map<std::string, SourcesPart> platform; // by one of system_words
  std::map<std::string, SourcesLibrary> libraries; // by library name, as written
  std::vector<std::string> deps; // packages it is built against and links, by mud name

  bool operator==(const SourcesRecipe&) const = default;
};

// `build = "commands"`: the library's own build, run as commands (backends.md, "commands").
struct CommandsRecipe {
  using Command = std::vector<std::string>; // arguments, placeholders not expanded
  std::vector<std::string> tools;           // programs, by name
  std::vector<std::string> deps;            // packages it is built against
  std::vector<Command> configure;
  std::vector<Command> build;
  std::vector<Command> install;

  bool operator==(const CommandsRecipe&) const = default;
};

// How one library is built and used. Every field has the same meaning in a manifest entry and
// in an index file; a field left empty means "not set".
struct Settings {
  // CMake cache variables for the library's configure, as the text after `-D<KEY>=`.
  // A TOML boolean is "ON" or "OFF", an integer its decimal digits.
  std::map<std::string, std::string> options;
  // Options written `KEY = { unset = true }`: merge_settings removes them from the settings
  // underneath. Never a key of `options` too.
  std::set<std::string> unset_options;
  // Exported targets to link. Empty = the default-target rule.
  std::vector<std::string> targets;
  // The folder that holds CMakeLists.txt, relative to the source root, with '/'.
  std::string subdir;
  // CMake package names that mean this library, besides its own name.
  std::vector<std::string> find;
  // Those of its names that are answered in Module mode only. Each is also a name of the
  // library: its own, or one in `find`.
  std::vector<std::string> module_only;
  // The components its CMake packages are looked up with when one loads no target without
  // components, instead of those its installed files name. Empty = discovered.
  std::vector<std::string> components;
  // Further target names for projects that take the library through FetchContent:
  // alias -> exported target.
  std::map<std::string, std::string> aliases;
  // Variables set before the library's package is looked up, as CMake text.
  std::map<std::string, std::string> find_variables;
  // FetchContent names the library builds itself, from these sources: lower-case name -> pin.
  std::map<std::string, Pin> vendor;
  // The git submodules fetched with the source. Needs a git source.
  Submodules submodules;
  // The C++ standard to build it with. Manifest entries only.
  std::optional<int> cpp;
  // Whether its own tests, examples, benchmarks, docs and tools are switched off
  // (interception.md, "Trimming"). Not set = yes.
  std::optional<bool> trim;
  // How it is built: "cmake", "sources" or "commands"; empty = "cmake". `sources` or
  // `commands` holds the recipe of that name (backends.md). An entry's "autotools" or "meson" is
  // read as "commands" with that build system's recipe.
  std::string build;
  // For a library built with its CMake build: the packages it needs that its configure does not
  // look up by a name `mud` knows. Built first and in its dependency set (backends.md, "cmake").
  // A recipe has its own list.
  std::vector<std::string> deps;
  std::optional<SourcesRecipe> sources;
  std::optional<CommandsRecipe> commands;

  bool operator==(const Settings&) const = default;
};

// `over` laid on top of `base` (a manifest entry on top of an index entry, or a system table on
// top of an entry's top-level settings): a table is merged key by key and `over` wins, and an
// option `over` unsets is removed; any other field of `over` that is set replaces the one in
// `base`. A `build` that `over` sets also drops `base`'s recipe, or its `deps`, for another way of
// building.
Settings merge_settings(const Settings& base, const Settings& over);

// CMake's truth of a constant, as `if(<constant>)` reads it.
bool is_cmake_true(std::string_view value);

// The option that asks for a library as a shared one, by CMake's own name for it.
inline constexpr std::string_view shared_option = "BUILD_SHARED_LIBS";

// Whether `settings` ask for the library as a shared one (interception.md, "Shared libraries").
bool asks_for_shared(const Settings& settings);

// The systems an entry can give settings for, as the tables `[linux]`, `[macos]`, `[windows]`.
inline constexpr std::string_view system_names[] = {"linux", "macos", "windows"};

// The systems as mud.toml says what is for some of them only: in the tables of a project's own code
// ([lib.windows]) and in a dependency's `systems`. `unix` is every system but Windows, one without
// a name here (Android) too.
inline constexpr std::string_view system_words[] = {"windows", "macos", "linux", "unix"};
// Whether `word`, one of those, means `system`.
bool means_system(std::string_view word, std::string_view system);

// The system this program runs on: "linux", "macos" or "windows".
std::string_view host_system();

// The system libraries are built for: the one this program runs on, until set_target_system names
// another, which the driver does when the project's toolchain file names it
// (toolchain.md, "A toolchain file that names a target"). One without a table in `system_names`
// ("emscripten") gets the settings at the top.
std::string_view target_system();
void set_target_system(std::string system);

// While it stands, settings by system are those of this machine, as in a build for it.
class OnThisMachine {
public:
  OnThisMachine() : target_(target_system()) { set_target_system({}); }
  ~OnThisMachine() { set_target_system(std::move(target_)); }
  OnThisMachine(const OnThisMachine&) = delete;
  OnThisMachine& operator=(const OnThisMachine&) = delete;

private:
  std::string target_;
};

// The settings that apply on `system`: the `unix` table in `systems` laid over `top` where it means
// the system, then the system's own, and then the `[sources.<system>]` parts of a `sources` recipe,
// `unix` first, added to the recipe's own lists. The other systems' are dropped, so the result holds
// nothing of another system. `system` may be "unix", for one that has no name here.
Settings settings_on_system(const Settings& top, const std::map<std::string, Settings>& systems,
                            std::string_view system);

// What is wrong with a `subdir` setting, or an empty string: it must be relative, with `/`
// separators, no empty, `.` or `..` part, and no `$<`. Empty is "not set". The same rule for
// every source of settings: the manifest, the index, and check_build_settings.
std::string check_subdir(std::string_view subdir);

// Why a definition (NAME or NAME=VALUE) cannot reach a compiler as it is written, or an empty
// string. The same rule for the manifest's `defines` and those of a `sources` recipe.
std::string_view define_problem(std::string_view define);

// The rules of backends.md, "The setting", on one entry's settings (as written, or merged):
// a known `build`, the recipe it needs and no other, no `vendor` with `commands` and no `options` but
// `shared_option`, which an index entry (`in_index`) may not have either, nor a `links` that is no
// plain library, nor a part for `unix`: mud 0.1.1 refuses an index with one (index.md, "How the format grows"),
// globs and folders that stay inside the source folder, placeholders that exist, and a `subdir`
// that check_subdir accepts. Returns what is wrong, or an empty string.
std::string check_build_settings(const Settings& settings, bool in_index = false);

// The placeholders of one argument of a `commands` recipe, in order, without braces
// (`{deps.zlib}` gives "deps.zlib"). `{{` and `}}` are literal braces. Fails on an unmatched
// brace or an empty name.
Result<std::vector<std::string>> placeholders_in(std::string_view argument);

// `argument` with every placeholder replaced by its value in `values`. Fails on a placeholder
// that `values` lacks, and as placeholders_in does.
Result<std::string> expand_placeholders(std::string_view argument,
                                        const std::map<std::string, std::string>& values);

// ^[a-z0-9][a-z0-9_.+-]*$ : the name of a dependency, an index package or a lockfile entry.
bool is_package_name(std::string_view name);

// One to four numbers separated by dots: "3", "1.3.2", "20260817.0".
bool is_version(std::string_view text);
// A version of a library (index.md, "Versions"): is_version, then optionally one lower-case
// letter, then optionally `-` and a pre-release: "1.1.1w", "12.0.0-rc1".
bool is_library_version(std::string_view text);
bool is_prerelease(std::string_view version);
// Compares the numbers one by one, a missing one as 0, so "1.3" equals "1.3.0"; then the letter,
// none before any; then the pre-release, any before none.
// Negative, zero or positive, as `a` is lower than, equal to or higher than `b`.
// Both must satisfy is_library_version.
int compare_versions(std::string_view a, std::string_view b);
// Whether code written for one of the versions is expected to work with the other (index.md, "Which
// versions fit together"): their numbers are the same up to the one whose change breaks. That is
// number `breaks_at` (0: none), else the first that is not 0; a date breaks nothing by itself. A
// number that one of the two leaves out is open. Both must satisfy is_library_version.
bool compatible_versions(std::string_view a, std::string_view b,
                         std::optional<int> breaks_at = std::nullopt);

} // namespace mud
