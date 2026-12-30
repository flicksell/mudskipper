// The per-user folder: where things live in it, the build key, an entry's metadata, and the
// steps that make an entry appear whole or not at all. Rules: docs/contracts/store.md.
//
// This module starts no CMake process. The engine (deps) configures, builds and installs;
// the functions here are what it calls before and after.
#pragma once
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "spec/spec.hpp"
#include "util/filelock.hpp"
#include "util/result.hpp"

namespace mud {

// The first 16 characters of a build key, profile key or other SHA-256: what folder names use.
inline std::string short_key(std::string_view key) { return std::string(key.substr(0, 16)); }

// Where everything is, under one home folder. Callers pass home_dir(); tests pass a
// temporary folder.
struct Layout {
  std::filesystem::path home;

  std::filesystem::path src() const { return home / "src"; }
  std::filesystem::path build() const { return home / "build"; }
  std::filesystem::path store() const { return home / "store"; }
  std::filesystem::path locks() const { return home / "locks"; }
  std::filesystem::path resolved() const { return home / "resolved"; }
  std::filesystem::path pins() const { return home / "pins"; }
  std::filesystem::path toolchains() const { return home / "toolchain"; }
  std::filesystem::path hooks() const { return home / "hook"; }

  // src/<name>-<source id>
  std::filesystem::path source_dir(std::string_view name, const Pin& pin) const {
    return src() / (std::string(name) + "-" + source_id(pin));
  }
  // store/<name>-<key16>: the install prefix of one built dependency.
  std::filesystem::path entry_dir(std::string_view name, std::string_view key) const {
    return store() / (std::string(name) + "-" + short_key(key));
  }
  // build/<name>-<key16>: the scratch build folder of that entry.
  std::filesystem::path build_dir(std::string_view name, std::string_view key) const {
    return build() / (std::string(name) + "-" + short_key(key));
  }
  // build/<name>-<key16>.hook: what the hook reads and writes for that entry's configure.
  std::filesystem::path hook_dir(std::string_view name, std::string_view key) const {
    return build() / (std::string(name) + "-" + short_key(key) + ".hook");
  }
  // build/<name>-<key16>.log: everything CMake and the build printed for that entry.
  std::filesystem::path log_file(std::string_view name, std::string_view key) const {
    return build() / (std::string(name) + "-" + short_key(key) + ".log");
  }
  // toolchain/<hash16>.cmake: a toolchain file for dependencies, named by the SHA-256 of its
  // text.
  std::filesystem::path toolchain_file(std::string_view text_hash) const {
    return toolchains() / (short_key(text_hash) + ".cmake");
  }
};

// ---------------------------------------------------------------------------- build key

// Bumped whenever a change to mud alters how dependencies are built, or what the key says. Part
// of every key, so every dependency is built anew once.
inline constexpr int mud_abi = 18;

// Everything that can change what one build of one dependency produces (store.md, "Build key",
// lists it all, and what is left out). The engine builds from these values and from nothing else;
// key.cpp puts every field into the key.
struct KeyInput {
  std::string name;
  std::string source; // source_identity(pin)
  // As they apply to this package on this system. Those the key leaves out are named in key.cpp.
  Settings settings;
  std::map<std::string, std::string> options; // every option passed: defaults and settings
  std::map<std::string, std::string> vendor;  // FetchContent name -> source_identity
  // `commands`: each tool -> what its file is (tool_identity).
  std::map<std::string, std::string> tools;
  // The files of a build that mud writes (`sources`, a mud project) -> the SHA-256 of their text,
  // which names what the build links of its dependencies.
  std::map<std::string, std::string> generated;
  std::string profile;                     // the full profile key
  std::map<std::string, std::string> deps; // package -> its full build key
  // What a build is told about each package it sees that the package's own build key does not
  // say: package -> JSON (deps::given_json).
  std::map<std::string, std::string> given;
  // What trimming switched (interception.md, "Trimming"); nothing when it is off for the
  // package. On the command line with `options`, but found by configuring, like `deps`.
  std::optional<std::map<std::string, std::string>> trimmed;
  // What the configure took, or would take, from the machine, each with its identity: a file or
  // folder of the platform by its path (file_identity), a package of the platform as
  // `package <name>`, a variable of the user's environment as `$<name>`. Found by configuring. An
  // empty identity is one that is not there, and does not change the key.
  std::map<std::string, std::string> machine;
  // In a build for another system: the packages whose programs it runs on this machine, each with
  // the build key of its entry for this machine (toolchain.md, "Programs that run on this
  // machine"). Found by configuring.
  std::map<std::string, std::string> host_programs = {};
};

// The key object as canonical JSON (sorted keys, no whitespace), and its SHA-256 in
// lower-case hexadecimal. The exact object is in store.md, "Build key".
std::string build_key_json(const KeyInput& input);
std::string build_key(const KeyInput& input);

// The same hash without what is found by configuring (`deps`, `given`, `trimmed`, `machine`,
// `host_programs`; only whether trimming is on): names what is known about a dependency before its own dependencies
// are. The engine files a recorded resolution under it.
std::string resolution_id(const KeyInput& input);

// What a file on the machine is: `sha256:<first 16>` of its content (that of what a link leads
// to), `folder`, or empty when it is not there. Its program, if it is one, is never run.
std::string file_identity(const std::filesystem::path& path);

// What a tool of a `commands` recipe is: the identity of its file, whatever folder that is in,
// which may be the user's own (mud's Ninja is in the per-user folder). With its path only when
// the file cannot be read, and nothing else tells it from another.
std::string tool_identity(const std::filesystem::path& path);

// ---------------------------------------------------------------------------- metadata

struct ExportedTarget {
  std::string name;     // "PNG::PNG"
  std::string type;     // CMake's TYPE property; for an alias, that of the target it names
  std::string alias_of; // empty unless the target is an ALIAS
  // The component to ask find_package for, for a package that loads no target without one
  // (interception.md, "Components"); empty otherwise.
  std::string component = {};

  bool operator==(const ExportedTarget&) const = default;
};

// One CMake package an entry answers to.
struct ExportedPackage {
  std::string find;         // the name given to find_package
  bool module_mode = false; // answered by a Find module that ships with CMake, not a config
  std::string config_dir;   // folder of the config file, relative to the prefix; empty in module mode
  std::vector<ExportedTarget> targets; // sorted by name

  bool operator==(const ExportedPackage&) const = default;
};

struct BrokenConfig {
  std::string find;
  std::string error; // the first lines of what CMake said, or why a target it defines is unusable
  // The targets it defines, when it loads but one of them is unusable; empty when it stops with
  // an error.
  std::vector<ExportedTarget> targets = {};

  bool operator==(const BrokenConfig&) const = default;
};

// A path outside mud's own folders that a build used and that is not a leak.
struct PathNote {
  std::string entry; // the cache entry that holds it
  std::string path;

  bool operator==(const PathNote&) const = default;
};

// A module that an installed `.pc` file requires (`Requires` or `Requires.private`) and that
// neither the entry, what it was built against, nor the platform's `.pc` files provide.
struct UnresolvedRequire {
  std::string file;   // the `.pc` file, relative to the prefix
  std::string module; // the module it names

  bool operator==(const UnresolvedRequire&) const = default;
};

// A CMake package that mud wrote into an entry whose own install defines no target.
struct GeneratedPackage {
  std::string find;               // its CMake package name
  std::string from;               // "pkg-config", "headers" or "library"
  std::vector<std::string> files; // what it was made from, relative to the prefix

  bool operator==(const GeneratedPackage&) const = default;
};

// `.mud-meta.json` at the root of an entry. The file's presence is what makes the entry exist.
struct EntryMeta {
  std::string name;
  // From the index; empty when unknown. In the file, what the build that made the entry called it:
  // another project may name the same source another way (store.md, "Entry metadata").
  std::string version;
  std::string key;     // the full build key
  std::string source;  // source_identity of what was built
  std::map<std::string, std::string> deps; // direct dependencies: package -> full build key
  std::vector<ExportedPackage> packages;   // sorted by `find`, config packages first
  std::vector<BrokenConfig> broken_configs;
  std::vector<std::string> default_targets; // by the rule alone; may be empty
  std::vector<std::string> optional_not_found; // CMake package names it looked for and did not get
  // CMake package names that Find modules or config files of its own found for its build: what it
  // took from the platform by them is searched for the same way when it is loaded.
  std::vector<std::string> own_lookups = {};
  std::vector<std::string> vendored;        // FetchContent names it built from pinned sources
  std::vector<PathNote> tools_used;         // programs its configure located on the machine
  std::vector<PathNote> system_paths;       // libraries and headers it took from the platform
  // Libraries of the machine that programs of its build link: nothing its consumers are given.
  std::vector<PathNote> programs_link = {};
  // What a CMake build that its build started (ExternalProject) took from the platform, with their
  // file_identity: known only once it is built, so checked when the entry is used instead of being
  // in its key.
  std::map<std::string, std::string> nested_machine = {};
  std::vector<std::string> pkgconfig_dirs;  // folders holding .pc files, relative to the prefix
  std::vector<UnresolvedRequire> unresolved_requires; // modules its .pc files name that nothing provides
  // Libraries of the platform its configure looked for and this machine lacks ("xcb-cursor").
  std::vector<std::string> platform_lacks = {};
  std::optional<GeneratedPackage> generated = {}; // set when mud wrote the entry's package
  // mud cannot build it as a shared library, whatever its options (interception.md, "Shared
  // libraries"): nobody is told to ask for one.
  bool static_only = false;

  bool operator==(const EntryMeta&) const = default;
};

std::string meta_json(const EntryMeta& meta);
Result<EntryMeta> parse_meta(std::string_view json_text);

// ---------------------------------------------------------------------------- entries

// The entry's metadata, or nullopt when the entry is not there, has no metadata file yet, or was
// damaged since it was built: its metadata does not parse, or a file of it is gone or has another
// size. Takes no lock: a metadata file is written once, atomically, and never changed. An error
// when the entry folder or its metadata file is a symbolic link or, on Linux and macOS, belongs to
// another user, or when the metadata names another package, key or (when `source` is given)
// source, or when a file in its `nested_machine` is not what it was.
Result<std::optional<EntryMeta>> read_entry(const Layout& layout, std::string_view name,
                                            std::string_view key, std::string_view source = {});

// Whether the entry at `prefix` is as it was built, as read_entry judges it.
bool entry_whole(const std::filesystem::path& prefix);

// Takes the entry's lock, `locks/<name>-<key16>.lock`. `on_wait` as in lock_file.
Result<FileLock> lock_entry(const Layout& layout, std::string_view name, std::string_view key,
                            const std::function<void()>& on_wait = {});

// Everything below is called with the entry's lock held.

// Removes whatever earlier attempts left: an entry folder without metadata, the staging
// folder, the build folder, the hook folder and the log. Leaves a complete entry alone, but for a
// damaged one (read_entry), which it removes with a warning.
Result<void> reset_entry(const Layout& layout, std::string_view name, std::string_view key);

// `store/<name>-<key16>.tmp-<pid>`: what DESTDIR is set to for the install step.
std::filesystem::path stage_dir(const Layout& layout, std::string_view name,
                                std::string_view key);

// After the install step: moves `<stage>/<absolute path of the entry>` to the entry's place
// and removes the staging folder. An error, with everything removed, when the install step
// installed nothing, or installed a file outside the entry's prefix (the message names the
// first such file as it would have been on the machine).
Result<void> adopt_stage(const Layout& layout, std::string_view name, std::string_view key);

// After an install made straight into the entry's place (Windows, store.md step 7), with
// `manifest` the install_manifest.txt CMake wrote: an error, with the entry folder removed,
// when the install installed nothing, or when the manifest names a file outside the entry's
// prefix (that file stays where the install wrote it).
Result<void> check_install(const Layout& layout, std::string_view name, std::string_view key,
                           const std::filesystem::path& manifest);

// Writes the list of the entry's files, then the metadata file, atomically and last. From here on
// the entry exists.
Result<void> commit_entry(const Layout& layout, const EntryMeta& meta);

// Removes the entry folder of a build that failed after adopt_stage.
Result<void> discard_entry(const Layout& layout, std::string_view name, std::string_view key);

// Removes, of the entries `prefixes`, those built from a folder on this machine (a `path` source),
// and those built against one that is removed. Returns the packages, sorted. Only folders of
// `layout.store()` that hold an entry are looked at, whatever else is named. Waits for a process
// that builds one (`on_wait` as in lock_file).
Result<std::vector<std::string>> remove_path_entries(const Layout& layout,
                                                     const std::set<std::string>& prefixes,
                                                     const std::function<void()>& on_wait = {});

// Removes staging folders that no process works in: those whose lock (of the entry, or of the
// source) is free.
void sweep_stale(const Layout& layout);

} // namespace mud
