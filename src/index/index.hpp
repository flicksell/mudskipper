// The built-in library index and the name map derived from it.
// Rules: docs/contracts/index.md.
#pragma once
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "spec/spec.hpp"
#include "util/result.hpp"

namespace mud {

// One file of the index: one library at one version.
struct IndexEntry {
  std::string name;    // equals the file name without ".toml"
  std::string version; // satisfies is_version
  Pin source;          // complete: a git entry carries its commit, a url entry its hash
  std::vector<std::string> repositories; // other URLs that mean this library
  Settings settings;   // those that apply on one system; `cpp` is never set
};

struct Index {
  std::vector<IndexEntry> entries; // sorted by name

  const IndexEntry* find(std::string_view name) const; // null when absent
};

// The package a name that is not in the index most likely means, for the help of an error:
// the entry that has it among its `find` names (case ignored), else the entry whose name is
// closest to it, within two edits. Nullopt when neither exists.
struct PackageGuess {
  std::string name;
  bool by_find = false; // `name` is a CMake package name of the entry
};
std::optional<PackageGuess> guess_package(const Index& index, std::string_view name);

// Parses one index file. `file_name` is "<name>.toml"; it is checked against the `name` key
// and used in error messages. Every system's settings are checked; the entry holds those that
// apply on `system` ("linux", "macos" or "windows"; index.md, "Settings by system").
Result<IndexEntry> parse_index_entry(std::string_view toml_text, std::string_view file_name,
                                     std::string_view system = host_system());

// A library's own file, `mud-package.toml` at the root of its source (index.md, "The
// library's own file"): the settings of an index entry, without a source.
struct PackageFile {
  std::string name;    // optional and informative: empty when not given
  std::string version; // the same
  Settings settings;   // never sets `cpp`, `subdir` or `submodules`
};

// Parses a library's own file with the rules of an index file, less the source keys and the
// keys needed before the file can be read (`subdir`, `submodules`, `repositories`), which are
// errors that name the key. `file_name` is used in error messages. As for an index file, every
// system's table is checked and the result holds the settings that apply on `system`.
Result<PackageFile> parse_package_file(std::string_view toml_text, std::string_view file_name,
                                       std::string_view system = host_system());

// Sorts the entries and checks the rules that span files: no two entries with the same name or
// the same CMake package name (compared without regard to case), and no two with the same
// normalised URL unless their tags or branches tell them apart (index.md, "Shared
// repositories").
Result<Index> make_index(std::vector<IndexEntry> entries);

// The index this process uses: the `*.toml` files of the folder MUD_REGISTRY names when that
// variable is set, otherwise the files embedded under "registry/". An entry that does not
// parse is an error; nothing is skipped.
Result<Index> load_index();

// The SHA-256 of the files of the index load_index uses, by name and bytes, read but not parsed:
// what a project's input hash takes to notice a changed index entry (generated-cmake.md,
// "Regeneration"). Fails as load_index does on a MUD_REGISTRY that is not a readable folder.
Result<std::string> load_index_digest();

// The key under which a repository or archive URL is compared (index.md, "URL
// normalisation"). Never fails: text that is not a URL comes back lower-cased.
std::string normalize_url(std::string_view url);

// What a tag or branch starts with, by which entries that share a repository are told apart
// (index.md, "Shared repositories"): the text before its first digit, all of it when it has
// none. Empty for an empty ref and for a commit (7 to 40 hexadecimal digits).
std::string ref_prefix(std::string_view ref);

// What the name map needs to know about one dependency of the root manifest.
struct NameSource {
  std::string name;
  std::vector<std::string> find; // the entry's effective `find` list
  std::vector<std::string> urls; // its source URL, when it has one of its own
};

// One package a normalised URL means.
struct UrlClaim {
  std::string package;
  std::string ref_prefix; // ref_prefix of its tag or branch; empty when pinned by commit only
  bool operator==(const UrlClaim&) const = default;
};

// CMake package names and repository URLs -> package names.
struct NameMap {
  std::map<std::string, std::string> by_find; // lower-cased CMake package name -> package
  // Normalised URL -> the packages it means: one, or index entries that share a repository.
  std::map<std::string, std::vector<UrlClaim>> by_url;

  // The package a `find_package(<cmake_name>)` means. Case is ignored.
  std::optional<std::string> package_for_find(std::string_view cmake_name) const;
  // The package a declared repository or archive URL means. `url` is normalised here. Where
  // packages share the URL, the one whose ref_prefix is that of `ref` (a FetchContent GIT_TAG);
  // when `ref` has none, the one `name` (a FetchContent name) means by package_for_find. Empty
  // when nothing tells them apart (index.md, "Shared repositories").
  std::optional<std::string> package_for_url(std::string_view url, std::string_view ref = {},
                                             std::string_view name = {}) const;
};

// The index's names, then the root manifest's on top: where both claim a name or a URL, the
// manifest's dependency gets it. Two manifest dependencies that claim the same CMake package
// name, or a manifest dependency whose URL belongs to an index package of another name, is an
// error with exit_usage.
Result<NameMap> make_name_map(const Index& index, const std::vector<NameSource>& roots);

} // namespace mud
