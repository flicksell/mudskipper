// mud.toml parsed and validated. Schema and rules: docs/contracts/manifest.md.
#pragma once
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "spec/spec.hpp"
#include "util/result.hpp"

namespace mud {

// A CMake cache value from `options = { ... }`.
using OptionValue = std::variant<std::string, bool, std::int64_t>;
// It as the text after `-D<NAME>=`.
std::string option_text(const OptionValue& value);

struct GitSource {
  std::string url;
  std::string tag;    // at most one of tag, rev, branch is non-empty
  std::string rev;
  std::string branch;
  bool operator==(const GitSource&) const = default;
};
struct UrlSource {
  std::string url;
  std::string sha256;
  bool operator==(const UrlSource&) const = default;
};
// A folder on disk: relative to the manifest's folder, or absolute; `/` separators.
struct PathSource {
  std::string path;
  bool operator==(const PathSource&) const = default;
};

// The builds that have a dependency (manifest.md, "Dependencies of some profiles" and
// "Dependencies of some systems"). A build needs both to say yes.
struct Limits {
  std::vector<std::string> profiles = {}; // in the order of names::profiles; empty: every one
  std::vector<std::string> systems = {};  // in the order of system_words; empty: every one

  bool empty() const { return profiles.empty() && systems.empty(); }
  bool operator==(const Limits&) const = default;
};

struct Dependency {
  std::string name;
  // Unset: the package comes from the index.
  std::optional<std::variant<GitSource, UrlSource, PathSource>> source;
  // Index dependencies only: the lowest version accepted. Empty = any ("*").
  std::string version;
  Settings settings; // those that apply on one system: its `[<system>]` table laid over the rest
  // In a workspace's combined manifest: the root's [overrides] entry, in place of the members'.
  bool from_overrides = false;
  // There also: each member that asks for a version of the index, and which. `version` is the
  // highest of them.
  std::vector<std::pair<std::string, std::string>> asked = {};
  Limits only = {};
};

// An entry of [dependencies] or [dev-dependencies] for a library that mud does not build
// (manifest.md, "Libraries that `mud` does not build"): one installed on this machine
// (`from-machine`), or, with a `path`, prebuilt files. In no other list of the manifest, so that
// nothing that pins, builds or stores a library sees it.
struct Unbuilt {
  std::string name;
  bool dev = false;
  std::string path = {}; // as written; it may start with `$env{NAME}`. Empty: `from-machine`
  // What applies on one system. Of a machine library at most one of `find`, `pkg_config` and
  // `libs` is set; none: the index says how it is found.
  std::vector<std::string> find = {};
  std::vector<std::string> components = {};
  std::vector<std::string> targets = {};
  std::map<std::string, std::string> find_variables = {};
  std::vector<std::string> pkg_config = {};
  std::vector<std::string> libs = {}; // names; with `path`, files relative to it
  std::optional<std::vector<std::string>> debug_libs = {}; // in `dev`, in place of `libs`
  std::optional<std::vector<std::string>> include = {};
  // The systems whose tables alone say where it is, when this one is not among them: the entry is
  // then not used here.
  std::vector<std::string> only_on = {};
  // As a Dependency's. choose_build leaves an entry that the build does not have where it is and says
  // so here: that mud does not build the library holds in every profile.
  Limits only = {};
  bool left_out = false;
  bool used_here() const { return only_on.empty() && !left_out; }
  bool operator==(const Unbuilt&) const = default;
};

enum class LibType { static_lib, shared_lib, header_only };
enum class Warnings { none, standard, all }; // "none" | "default" | "all"

// The `sources` of a table for one system, such as [lib.windows]: files of that system, added to the
// target there and left out of every target on the others.
struct SystemSources {
  std::string system; // one of system_words
  std::vector<std::string> sources; // globs
};

// [lib]. An unset optional means "use the convention". The other lists hold what the tables for the
// system built for say as well, here and in ExeSpec and Manifest.
struct LibSpec {
  std::optional<LibType> type;
  std::optional<std::vector<std::string>> sources; // globs; one that starts with `!` leaves files out
  std::optional<std::vector<std::string>> include;
  std::vector<std::string> defines; // public
  std::vector<std::string> links = {}; // public: util/links.hpp
  std::vector<SystemSources> system_sources = {};
  std::vector<std::string> private_include = {}; // besides src/
};

// [[bin]] and [[test]].
struct ExeSpec {
  std::string name; // empty when `main` is a pattern: each file it matches gives its own
  std::string main; // a file, or a pattern
  std::vector<std::string> sources; // globs, as in LibSpec
  std::vector<std::string> defines = {};
  std::vector<std::string> links = {};
  std::vector<SystemSources> system_sources = {};
  std::vector<std::string> include = {}; // besides src/ and tests/
  // Of a [[test]] only. Words may hold `{bin.<name>}`, a program of the package.
  std::vector<std::string> args = {};
  std::string folder = {};              // where it runs; empty: the project's folder
  std::vector<std::string> script = {}; // the command that is the test, which then has no `main`
  // Of a [[bin]] only: files and folders that are put beside the program, and those that the tables
  // for other systems name, which only have to be there. And whether it is a program with windows.
  std::vector<std::string> files = {};
  std::vector<std::string> other_files = {};
  bool gui = false;
};

// [workspace]: which folders are its members (docs/contracts/workspace.md). Normalised paths below
// the manifest's folder; a part may hold `*` and `?`.
struct WorkspaceSpec {
  std::vector<std::string> members;
  std::vector<std::string> exclude;
};

struct Manifest {
  // Set in the root manifest of a workspace. With [workspace] and no [package] (a virtual
  // workspace) `name` is empty, and only `overrides` may be set beside it.
  std::optional<WorkspaceSpec> workspace;

  // [package]
  std::string name;
  std::string version;
  int cpp = 20;
  bool cpp_set = false; // whether [package] names `cpp`; else `cpp` is the default above
  // The C++ standard of the libraries where it is not `cpp`: a build from mud.pure.toml has those of
  // the build from the CMake files (pure.md). No key says it.
  std::optional<int> libraries_cpp = {};
  std::optional<int> c;

  // [build]
  std::vector<std::string> defines;
  std::vector<std::string> flags; // for the compiler, after mud's own
  std::vector<std::string> links; // of every target: util/links.hpp
  Warnings warnings = Warnings::standard;
  bool warnings_as_errors = false;
  // `msvc-runtime = "static"`: the project and its dependencies link MSVC's static runtime
  // library (/MT) rather than its DLL (/MD). Read only with that runtime.
  bool msvc_static_runtime = false;
  bool debug_dependencies = false; // the dependencies of a `dev` build have debug information

  std::optional<LibSpec> lib;
  std::vector<ExeSpec> bins;  // in manifest order
  std::vector<ExeSpec> tests; // in manifest order

  std::vector<Dependency> dependencies;     // sorted by name
  std::vector<Dependency> dev_dependencies; // sorted by name
  // [overrides]: entries of the same form that settle a package wherever the dependency graph
  // needs it, without making it a dependency. Sorted by name; no name is also in the two above.
  std::vector<Dependency> overrides;
  std::vector<Unbuilt> unbuilt; // of both dependency tables, sorted by name
  // Once choose_build was called: the entries of the two tables that the build does not have.
  std::vector<Dependency> left_out = {};
  bool by_profile = false; // some entry has `profiles`, whether this profile has it or not

  // [cmake]
  std::map<std::string, OptionValue> cmake_options;
  std::optional<std::string> script; // set only when [cmake].script is given
  // Wrapped mode (docs/contracts/wrapped.md): the project's own top-level CMakeLists.txt, and
  // whether the layout conventions apply. `conventions` is true only with `root`.
  std::optional<std::string> root;
  bool conventions = false;
  // CMake package names and pkg-config modules that the project's own CMake (build.cmake, or its
  // CMakeLists.txt until they are moved to [dependencies], docs/adopting.md) finds with CMake's own
  // search of the machine, as without mud.
  // An entry may end in '*', which stands for any ending; "*" alone, for every package: see
  // is_open. In manifest order.
  std::vector<std::string> from_machine;
  std::vector<std::string> pkg_config_from_machine;
  // The result variables of the project's own find_library, find_path, find_file and
  // find_program calls outside any find_package that may search the machine (docs/adopting.md).
  std::vector<std::string> variables_from_machine;
  // The user's environment variables a program the project's build runs reads (xsltproc's
  // XML_CATALOG_FILES): passed to its configure and build, and to nothing else.
  std::vector<std::string> environment;
  // The project's own toolchain file, loaded by mud's: a path inside the project, an absolute
  // path, or one that starts with `$env{NAME}`. As written; see resolve_toolchain.
  std::optional<std::string> toolchain;
};

// Leaves in the two tables of dependencies what a build of `profile` for `system` has, and moves the
// rest to `left_out`.
void choose_build(Manifest& manifest, std::string_view profile,
                  std::string_view system = target_system());
// Whether a build for `system` has it as far as `systems` goes.
bool has_system(const Limits& only, std::string_view system = target_system());
// And as far as both go.
bool allows(const Limits& only, std::string_view profile,
            std::string_view system = target_system());
// For messages, empty without any limit: "in the dev profile only", "on linux only", "on linux and in
// the dev profile only".
std::string only_text(const Limits& only);
// The same for a table: "dev profile only", "linux only". `short_form`: "dev only", in a tree.
std::string only_mark(const Limits& only, bool short_form = false);
// As mud.toml has it: `profiles = ["dev"], systems = ["linux"]`.
std::string limits_toml(const Limits& only);
// The key that leaves the dependency out of the build at hand: `systems` or `profiles`.
std::string_view limiting_key(const Limits& only);

// Whether the project's own CMake is built as CMake builds it on this machine, less what
// [dependencies] answers: from-machine has "*", or there is no mud.toml (wrapped.md, "Open and
// isolated builds").
bool is_open(const Manifest& manifest);

// Whether `name` is meant by the from-machine entry `pattern`: equal, or, for a pattern that
// ends in '*', starting with what comes before it. Compared exactly.
bool machine_pattern_matches(std::string_view pattern, std::string_view name);

// The file `cmake.toolchain` names, for the project in `project_root`: `$env{NAME}` replaced by
// the variable's value, a relative path made absolute. Errors (exit 2) for an unset variable and
// a file that does not exist.
Result<std::filesystem::path> resolve_toolchain(const std::filesystem::path& project_root,
                                                std::string_view toolchain);

// The same for any path that may start with `$env{NAME}`: the text with the variable's value, or the
// name of the variable when it is not set.
struct EnvPath {
  std::string text;
  std::string unset;
};
EnvPath expand_env_path(std::string_view path);

// `file_name` is used in error messages only. Errors carry exit_usage. Every system's settings
// of a dependency are checked; it holds those that apply on `system`.
Result<Manifest> parse_manifest(std::string_view toml_text, std::string_view file_name,
                                std::string_view system = target_system());
Result<Manifest> load_manifest(const std::filesystem::path& path);

// Only the [workspace] table of a mud.toml, for a file that need not concern the project at hand:
// nothing when it is not valid TOML or has no such table. An error when the table is wrong.
Result<std::optional<WorkspaceSpec>> parse_workspace(std::string_view toml_text,
                                                     std::string_view file_name);

// For a variable that the build generated for a native package sets itself, so that an option of
// that name would do nothing (generated-cmake.md, "Structure of `CMakeLists.txt`"): what to do
// instead. Empty for any other name.
std::string generated_variable_help(const Manifest& manifest, std::string_view name);

// The manifest text with one entry added to [dependencies] ([dev-dependencies] when `dev`),
// or with the entry `name` removed from whichever table holds it. Every other byte is
// unchanged. Rules and errors: cli.md, `mud add` and `mud remove`.
Result<std::string> with_dependency(std::string_view toml_text, bool dev,
                                    const Dependency& dependency);
Result<std::string> without_dependency(std::string_view toml_text, std::string_view name);
// The same for a library that is installed on the machine, of which only `pkg_config` is written.
Result<std::string> with_machine_library(std::string_view toml_text, const Unbuilt& library);
// with_dependency for a library of the index that the mud.toml `other_text` has too: with the settings
// of that entry, for whatever system. Nothing when it has none.
Result<std::optional<std::string>> with_settings_of(std::string_view toml_text, const Dependency& dependency, bool dev,
                                     std::string_view other_text);

// The manifest text with the entries in `names` removed from the array `cmake.<key>`
// (`from-machine` or `pkg-config-from-machine`). Every other byte is unchanged. An entry that is
// not there is ignored; an array written in a form this cannot edit is an error.
Result<std::string> without_machine_entries(std::string_view toml_text, std::string_view key,
                                            const std::vector<std::string>& names);
// The reverse: with `names` added to that array, each before the first element that sorts after it,
// as `mud init` writes them, so that what was removed is as it was. One that is there is left. A
// missing array is made, in the [cmake] table.
Result<std::string> with_machine_entries(std::string_view toml_text, std::string_view key,
                                         const std::vector<std::string>& names);

} // namespace mud
