// mud.lock read and written. Rules: docs/contracts/lockfile.md.
#pragma once
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "spec/spec.hpp"
#include "util/result.hpp"

namespace mud {

struct LockedPackage {
  std::string name;
  std::string version; // set exactly when the package was resolved from the index
  Pin source;
  // Pinned for a FetchContent declaration of the project's own CMake, not for mud.toml. Its
  // source holds what was declared: the repository and GIT_TAG as written, or the archive.
  bool declared = false;
  // A declared or populated archive whose URL_HASH is of another algorithm than SHA-256: that hash, as
  // `<algorithm>=<hex>` in lower case, checked against the archive when it was pinned.
  std::string url_hash = {};
  // The text of the index entry the package's settings were taken from, with `\n` line ends;
  // empty when none was, and in a lockfile written before mud recorded it (lockfile.md, "Index
  // entries"). A build uses it in place of the index's entry of that name.
  std::string entry = {};
  // Declared, and built in the project's own build as FetchContent builds it, from the pinned
  // source, not in the store: the store's copy cannot stand in for it (wrapped.md, "FetchContent
  // declarations"), or it has no CMake build of its own.
  bool in_tree = false;
  // Pinned for a FetchContent_Populate of declared content, which gets only the source: the
  // FetchContent name as written, which names FETCHCONTENT_SOURCE_DIR_<NAME>. On a declared
  // entry the project's configure populates it; on any other, the configure of a dependency.
  std::string populate = {};

  bool operator==(const LockedPackage&) const = default;
};

struct Lockfile {
  int version = 1; // of the file it was read from; what is written depends on the packages alone
  std::vector<LockedPackage> packages; // sorted by name, names unique

  const LockedPackage* find(std::string_view name) const; // null when absent
  // Adds the package, or replaces the one of the same name. Keeps the order.
  void set(LockedPackage package);
  // True when a package of that name was there.
  bool erase(std::string_view name);

  bool operator==(const Lockfile&) const = default;
};

// The newest format this mud reads. It writes 1, or 2 when a package records its index entry.
inline constexpr int lockfile_version = 2;

// Errors carry exit_usage: a `version` newer than lockfile_version, an unknown key, a
// duplicate name, a name or source string that does not parse. `file_name` is for messages.
Result<Lockfile> parse_lockfile(std::string_view toml_text, std::string_view file_name);

// The exact bytes of the file. The same Lockfile always gives the same bytes, and
// parse_lockfile(serialize_lockfile(x)) gives x back, except that the version written is at
// least 2 when a package has an `entry`.
std::string serialize_lockfile(const Lockfile& lockfile);

// Reads `<project_root>/mud.lock`. A missing file is an empty lockfile, not an error.
Result<Lockfile> load_lockfile(const std::filesystem::path& project_root);
// The same for a lockfile at `path`: `.mud/mud.lock` in a project without mud.toml.
Result<Lockfile> load_lockfile_at(const std::filesystem::path& path);

// Writes `<project_root>/mud.lock` atomically, unless it already holds these bytes. A
// lockfile without packages is no file: none is written, and one that exists is deleted.
// Returns true when the file changed.
Result<bool> save_lockfile(const std::filesystem::path& project_root, const Lockfile& lockfile);
// The same for a lockfile at `path`, whose folder is created when it is missing.
Result<bool> save_lockfile_at(const std::filesystem::path& path, const Lockfile& lockfile);

} // namespace mud
