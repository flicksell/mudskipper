// The engine's decisions about manifest entries, the index and the lockfile: combining an
// entry with the index, pinning, and the edits behind `add`, `remove` and `update`.
#include "deps/plan.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <iterator>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "util/names.hpp"

namespace mud::deps {
namespace {

std::string ticked(std::string_view name) { return "`" + std::string(name) + "`"; }

std::string lower(std::string_view text) {
  std::string out(text);
  for (char& c : out) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return out;
}

bool is_hex(std::string_view text, std::size_t length) {
  return text.size() == length && std::all_of(text.begin(), text.end(), [](char c) {
           return std::isxdigit(static_cast<unsigned char>(c)) != 0;
         });
}

std::string table_of(bool dev) { return dev ? "dev-dependencies" : "dependencies"; }

constexpr std::string_view denials[] = {"Permission denied", "Read-only file system",
                                        "Access is denied"};

// The [dependencies] or [dev-dependencies] entry of `name`, or null: an [overrides] entry is not
// a dependency.
const ManifestDep* find_dep(const std::vector<ManifestDep>& manifest, std::string_view name) {
  const ManifestDep* entry = manifest_entry(manifest, name);
  return entry != nullptr && !entry->is_override ? entry : nullptr;
}

const IndexEntry* find_entry(const Index& index, std::string_view name) {
  const auto it = std::find_if(index.entries.begin(), index.entries.end(),
                               [&](const IndexEntry& entry) { return entry.name == name; });
  return it == index.entries.end() ? nullptr : &*it;
}

// The help for `mud add <name>` with no source when the index has no such package.
std::string not_in_index_help(std::string_view name, const Index& index) {
  if (const std::optional<PackageGuess> guess = guess_package(index, name)) {
    return guess->by_find
               ? "the package is called " + ticked(guess->name) + ": mud add " + guess->name
               : "did you mean " + ticked(guess->name) + "?";
  }
  return "give its source: mud add " + std::string(name) + " --git <url>";
}

} // namespace

// ---------------------------------------------------------------------------- manifest and index

namespace {

// Where the settings a build uses came from, for messages: mud.toml's over the index's, and
// over those of the library's own file when it has one.
std::string settings_of(std::string_view name, bool own) {
  return own ? "the settings of " + ticked(name) + " (" + std::string(names::manifest) +
                   " and the index over its own " + std::string(names::package_file) + ")"
             : std::string(names::manifest) + ": the settings of " + ticked(name);
}

// A manifest entry that replaces `find` can leave a `module-only` inherited from the index
// naming something it no longer has; each list was checked only on its own. A library's own
// file is checked here against the name the project gives the package.
Result<void> check_merged_module_only(std::string_view name, const Settings& settings,
                                      bool own) {
  for (const std::string& module_only : settings.module_only) {
    const std::string wanted = lower(module_only);
    const bool known = wanted == lower(name) ||
                       std::any_of(settings.find.begin(), settings.find.end(),
                                   [&](const std::string& find) { return lower(find) == wanted; });
    if (!known) {
      if (own) {
        return fail(settings_of(name, own) + ": `module-only` names " + ticked(module_only) +
                        ", which is not " + ticked(name) + " or in `find`",
                    "add " + ticked(module_only) + " to `find`", exit_usage);
      }
      return fail("mud.toml: the `module-only` of " + ticked(name) + " names " +
                      ticked(module_only) + ", which is not " + ticked(name) +
                      " or in the `find` that mud.toml sets",
                  "add " + ticked(module_only) + " to `find`, or set `module-only` in mud.toml",
                  exit_usage);
    }
  }
  return {};
}

// The backend rules on the settings a build uses: those of mud.toml over those of the index.
Result<void> check_build(std::string_view name, const Settings& settings, bool own) {
  if (const std::string wrong = check_build_settings(settings); !wrong.empty()) {
    return fail(settings_of(name, own) + ": " + wrong, "see docs/contracts/backends.md",
                exit_usage);
  }
  return {};
}

// `submodules` needs a git source: one the manifest gives, or the index's.
Result<void> check_submodules(std::string_view name, const PackageSpec& spec) {
  if (!spec.settings.submodules.empty() && spec.source.kind != Pin::Kind::git) {
    return fail("mud.toml: " + ticked(name) + " sets `submodules`, which needs a `git` source",
                {}, exit_usage);
  }
  return {};
}

} // namespace

const ManifestDep* manifest_entry(const std::vector<ManifestDep>& entries, std::string_view name) {
  const auto it = std::find_if(entries.begin(), entries.end(),
                               [&](const ManifestDep& dep) { return dep.name == name; });
  return it == entries.end() ? nullptr : &*it;
}

Result<PackageSpec> combine(std::string_view name, const ManifestDep* manifest,
                            const IndexEntry* index, const Settings* own) {
  PackageSpec spec;
  spec.name = std::string(name);
  if (index != nullptr) {
    spec.index_entry = index->text;
    spec.systems = index->systems;
  }
  const bool has_own = own != nullptr;
  // Lowest to highest: the library's own file, the index entry, mud.toml's entry. Laying
  // settings over empty ones gives them unchanged.
  Settings layered = has_own ? *own : Settings{};
  if (index != nullptr) {
    layered = merge_settings(layered, index->settings);
  }
  if (manifest != nullptr) {
    layered = merge_settings(layered, manifest->settings);
  }
  spec.settings = std::move(layered);
  if ((manifest != nullptr && index != nullptr) || has_own) {
    if (auto checked = check_merged_module_only(name, spec.settings, has_own); !checked) {
      return std::unexpected(checked.error());
    }
  }
  if (manifest != nullptr && manifest->source) {
    spec.source = *manifest->source;
    if (auto checked = check_submodules(name, spec); !checked) {
      return std::unexpected(checked.error());
    }
    if (auto checked = check_build(name, spec.settings, has_own); !checked) {
      return std::unexpected(checked.error());
    }
    return spec;
  }
  if (index == nullptr) {
    return fail(ticked(name) + " is not in the index",
                "give its source in mud.toml: " + std::string(name) + " = { git = \"<url>\" }",
                exit_usage);
  }
  spec.from_index = true;
  spec.source = index->source;
  spec.index_version = index->version;
  if (manifest != nullptr && manifest->version != "*") {
    spec.min_version = manifest->version;
  }
  if (!spec.min_version.empty() && is_version(spec.min_version) && is_version(index->version) &&
      compare_versions(index->version, spec.min_version) < 0) {
    return fail(ticked(name) + " asks for version " + spec.min_version +
                    " or higher, but the index has " + index->version,
                {}, exit_usage);
  }
  if (auto checked = check_submodules(name, spec); !checked) {
    return std::unexpected(checked.error());
  }
  if (auto checked = check_build(name, spec.settings, has_own); !checked) {
    return std::unexpected(checked.error());
  }
  return spec;
}

// ---------------------------------------------------------------------------- the lockfile

namespace {

// `text` with every occurrence of `from` replaced by `to`.
std::string replace_all(std::string text, std::string_view from, std::string_view to) {
  if (from.empty()) {
    return text;
  }
  for (std::size_t at = text.find(from); at != std::string::npos;
       at = text.find(from, at + to.size())) {
    text.replace(at, from.size(), to);
  }
  return text;
}

// A git pin whose ref is a commit must have pinned that commit.
bool commit_fits_ref(const Pin& pin) {
  return pin.kind != Pin::Kind::git || pin.ref_kind != "rev" || lower(pin.ref) == pin.commit;
}

// Whether `locked`, an entry with a version, comes from where the index entry of `spec`
// names (lockfile.md, "Behaviour"). The index's own version must be its exact pin. Another
// version (a lockfile behind the index, or written with a newer index) must come from the same
// repository and the same kind of ref, or from the archive URL the index entry gives with its
// version replaced by the locked one; its commit or hash cannot be checked without the network.
bool from_index_source(const PackageSpec& spec, const LockedPackage& locked) {
  const Pin& index = spec.source;
  const Pin& pin = locked.source;
  if (pin.kind != index.kind) {
    return false;
  }
  if (locked.version == spec.index_version) {
    return index.kind == Pin::Kind::git
               ? pin.url == index.url && pin.ref_kind == index.ref_kind && pin.ref == index.ref &&
                     pin.commit == index.commit
               : pin.url == index.url && pin.sha256 == index.sha256;
  }
  if (index.kind == Pin::Kind::git) {
    return pin.url == index.url && pin.ref_kind == index.ref_kind && commit_fits_ref(pin);
  }
  return pin.url == replace_all(index.url, spec.index_version, locked.version);
}

std::string refused(const LockedPackage& locked, std::string_view instead) {
  return "mud.lock pinned " + ticked(locked.name) + " to " + to_source_string(locked.source) +
         ", which is not " + std::string(instead) + "; it is pinned again";
}

// plan_pin without the index entry: what the source is pinned to.
PinPlan plan_source(const PackageSpec& spec, const LockedPackage* locked) {
  PinPlan plan;
  if (spec.from_index) {
    if (locked != nullptr && is_version(locked->version) &&
        (spec.min_version.empty() || !is_version(spec.min_version) ||
         compare_versions(locked->version, spec.min_version) >= 0)) {
      if (from_index_source(spec, *locked)) {
        plan.package = *locked;
        return plan;
      }
      plan.warning = refused(*locked, "where the index's " + ticked(spec.name) + " comes from (" +
                                          spec.source.url + ")");
    }
    plan.action = PinPlan::Action::set;
    plan.package = LockedPackage{spec.name, spec.index_version, spec.source};
    return plan;
  }
  const Pin& wanted = spec.source;
  if (locked != nullptr && locked->version.empty() && locked->source.kind == wanted.kind &&
      locked->source.url == wanted.url) {
    const bool same = wanted.kind == Pin::Kind::git
                          ? locked->source.ref_kind == wanted.ref_kind &&
                                locked->source.ref == wanted.ref
                          : locked->source.sha256 == wanted.sha256;
    if (same && commit_fits_ref(locked->source)) {
      plan.package = *locked;
      return plan;
    }
    if (same) {
      plan.warning = refused(*locked, "the commit mud.toml gives");
    }
  }
  plan.package = LockedPackage{spec.name, {}, wanted};
  if (wanted.kind == Pin::Kind::git && wanted.ref_kind == "rev") {
    // A rev is already the commit: nothing to ask the remote.
    plan.package.source.commit = lower(wanted.ref);
    plan.action = PinPlan::Action::set;
  } else if (wanted.kind == Pin::Kind::git) {
    plan.package.source.commit.clear();
    plan.action = PinPlan::Action::resolve;
  } else {
    plan.action = PinPlan::Action::set;
  }
  return plan;
}

} // namespace

PinPlan plan_pin(const PackageSpec& spec, const LockedPackage* locked) {
  PinPlan plan = plan_source(spec, locked);
  if (plan.action != PinPlan::Action::keep) {
    plan.package.entry = spec.index_entry;
  } else if (plan.package.entry != spec.index_entry && !spec.index_entry.empty() &&
             (!spec.from_index || (locked->version == spec.index_version &&
                                   to_source_string(locked->source) ==
                                       to_source_string(spec.source)))) {
    // The entry the settings came from is recorded: one written before mud.lock recorded
    // entries, or MUD_REGISTRY's, which answers instead of the recorded one (lockfile.md,
    // "Index entries"); when the index still has the release that is pinned.
    plan.package.entry = spec.index_entry;
    plan.action = PinPlan::Action::set;
  }
  return plan;
}

bool recorded_entry_usable(const IndexEntry& recorded, const IndexEntry& index,
                           const LockedPackage& locked) {
  if (recorded.name != locked.name || index.name != locked.name || locked.declared) {
    return false;
  }
  const Settings& mine = recorded.settings;
  const Settings& theirs = index.settings;
  if (recorded.repositories != index.repositories || mine.find != theirs.find ||
      mine.module_only != theirs.module_only || mine.vendor != theirs.vendor ||
      mine.submodules != theirs.submodules || mine.build != theirs.build ||
      mine.deps != theirs.deps ||
      mine.sources != theirs.sources || mine.commands != theirs.commands ||
      recorded.systems != index.systems) {
    return false;
  }
  if (locked.version.empty()) {
    return true; // the source is mud.toml's; the entry gives only settings
  }
  // The release the lockfile pins, and nothing else.
  const Pin& pin = locked.source;
  const Pin& own = recorded.source;
  const bool same_release =
      recorded.version == locked.version && own.kind == pin.kind && own.url == pin.url &&
      (pin.kind == Pin::Kind::git
           ? own.ref_kind == pin.ref_kind && own.ref == pin.ref && own.commit == pin.commit
           : own.sha256 == pin.sha256);
  PackageSpec spec;
  spec.name = index.name;
  spec.from_index = true;
  spec.source = index.source;
  spec.index_version = index.version;
  return same_release && from_index_source(spec, locked);
}

std::optional<IndexRefresh> index_refresh_for(const std::vector<ManifestDep>& entries,
                                              const Lockfile& lockfile, const Index& index) {
  std::optional<IndexRefresh> refresh;
  for (const ManifestDep& dep : entries) {
    if (dep.source || dep.declared) {
      continue;
    }
    const bool any_version = dep.version.empty() || !is_version(dep.version);
    const LockedPackage* locked = lockfile.find(dep.name);
    const bool pinned = locked != nullptr && !locked->declared && is_version(locked->version) &&
                        (any_version || compare_versions(locked->version, dep.version) >= 0);
    const IndexEntry* entry = index.find(dep.name);
    if (entry == nullptr ||
        (!any_version && compare_versions(entry->version, dep.version) < 0)) {
      return IndexRefresh::always;
    }
    // An override is pinned only when the graph needs it, so a missing pin says nothing.
    if (!pinned && !dep.is_override) {
      refresh = IndexRefresh::if_stale;
    }
  }
  return refresh;
}

const LockedPackage* find_locked(const Lockfile& lockfile, std::string_view name) {
  const auto it = std::find_if(lockfile.packages.begin(), lockfile.packages.end(),
                               [&](const LockedPackage& package) { return package.name == name; });
  return it == lockfile.packages.end() ? nullptr : &*it;
}

void put_locked(Lockfile& lockfile, LockedPackage package) {
  auto it = std::lower_bound(
      lockfile.packages.begin(), lockfile.packages.end(), package.name,
      [](const LockedPackage& entry, const std::string& name) { return entry.name < name; });
  if (it != lockfile.packages.end() && it->name == package.name) {
    *it = std::move(package);
  } else {
    lockfile.packages.insert(it, std::move(package));
  }
}

bool erase_locked(Lockfile& lockfile, std::string_view name) {
  const auto it = std::find_if(lockfile.packages.begin(), lockfile.packages.end(),
                               [&](const LockedPackage& package) { return package.name == name; });
  if (it == lockfile.packages.end()) {
    return false;
  }
  lockfile.packages.erase(it);
  return true;
}

std::string label(const LockedPackage& package) {
  if (!package.version.empty()) {
    return package.name + " " + package.version;
  }
  if (package.source.kind == Pin::Kind::path) {
    return package.name + " (" + package.source.url + ")";
  }
  if (package.source.kind == Pin::Kind::git) {
    if (package.source.ref_kind == "tag") {
      return package.name + " " + package.source.ref;
    }
    if (!package.source.commit.empty()) {
      return package.name + " " + package.source.commit.substr(0, 10);
    }
  }
  return package.name;
}

std::vector<Updated> lock_changes(const Lockfile& before, const Lockfile& after) {
  std::set<std::string> names;
  for (const LockedPackage& package : before.packages) {
    names.insert(package.name);
  }
  for (const LockedPackage& package : after.packages) {
    names.insert(package.name);
  }
  std::vector<Updated> changes;
  for (const std::string& name : names) {
    const LockedPackage* old = find_locked(before, name);
    const LockedPackage* now = find_locked(after, name);
    if (old != nullptr && now != nullptr && *old == *now) {
      continue;
    }
    changes.push_back(Updated{name, old != nullptr ? label(*old) : std::string(),
                              now != nullptr ? label(*now) : std::string()});
  }
  return changes;
}

// ---------------------------------------------------------------------------- add, remove, update

Result<ManifestDep> plan_add(const AddRequest& request, const std::vector<ManifestDep>& manifest,
                             const Index& index, const std::optional<std::string>& url_owner) {
  const std::string& name = request.name;
  if (!is_package_name(name)) {
    return fail(ticked(name) + " is not a valid dependency name",
                "a name is lower-case letters, digits and `_ . + -`, starting with a letter or "
                "digit",
                exit_usage);
  }
  if (!request.git.empty() + !request.url.empty() + !request.path.empty() > 1) {
    return fail("only one of `--git`, `--url` and `--path` may be used", {}, exit_usage);
  }
  if (!request.ref_kind.empty() && request.ref_kind != "tag" && request.ref_kind != "branch" &&
      request.ref_kind != "rev") {
    return fail("unknown git reference kind " + ticked(request.ref_kind), {}, exit_usage);
  }
  if (request.ref_kind.empty() != request.ref.empty()) {
    return fail("a git reference needs both its kind and its value", {}, exit_usage);
  }
  if (!request.ref_kind.empty() && request.git.empty()) {
    return fail("`--" + request.ref_kind + "` needs `--git`", {}, exit_usage);
  }
  if (!request.sha256.empty() && request.url.empty()) {
    return fail("`--sha256` needs `--url`", {}, exit_usage);
  }
  if (request.ref_kind == "rev" && !is_hex(request.ref, 40)) {
    return fail("`--rev` must be a full commit of 40 hexadecimal characters", {}, exit_usage);
  }
  if (!request.sha256.empty() && !is_hex(request.sha256, 64)) {
    return fail("`--sha256` must be 64 hexadecimal characters", {}, exit_usage);
  }
  if (const ManifestDep* existing = manifest_entry(manifest, name)) {
    if (existing->is_override) {
      return fail(ticked(name) + " is in [overrides]",
                  "move its entry from [overrides] to [" + table_of(request.dev) +
                      "] in mud.toml",
                  exit_usage);
    }
    return fail(ticked(name) + " is already in [" + table_of(existing->dev) + "]",
                "edit its entry in mud.toml", exit_usage);
  }

  ManifestDep dep;
  dep.name = name;
  dep.dev = request.dev;
  if (!request.path.empty()) {
    // Written relative to the project when it can be, as `mud.toml` should hold it.
    const std::filesystem::path relative = request.path.lexically_relative(request.project_root);
    Pin source;
    source.kind = Pin::Kind::path;
    source.url = (relative.empty() ? request.path : relative).generic_string();
    dep.source = std::move(source);
    return dep;
  }
  if (request.git.empty() && request.url.empty()) {
    const IndexEntry* entry = find_entry(index, name);
    if (entry == nullptr) {
      return fail(ticked(name) + " is not in the index", not_in_index_help(name, index),
                  exit_usage);
    }
    dep.version = entry->version;
    return dep;
  }
  if (url_owner && *url_owner != name) {
    return fail("the URL given for " + ticked(name) + " belongs to the index package " +
                    ticked(*url_owner),
                "add it under that name: mud add " + *url_owner, exit_usage);
  }
  Pin source;
  if (!request.git.empty()) {
    source.kind = Pin::Kind::git;
    source.url = request.git;
    source.ref_kind = request.ref_kind;
    source.ref = request.ref_kind == "rev" ? lower(request.ref) : request.ref;
  } else {
    source.kind = Pin::Kind::url;
    source.url = request.url;
    source.sha256 = lower(request.sha256);
  }
  dep.source = std::move(source);
  return dep;
}

Result<std::vector<Removed>> plan_remove(const std::vector<std::string>& names,
                                         const std::vector<ManifestDep>& manifest) {
  std::vector<Removed> removed;
  std::set<std::string> seen;
  for (const std::string& name : names) {
    const ManifestDep* dep = find_dep(manifest, name);
    if (dep == nullptr) {
      return fail(ticked(name) + " is not a dependency",
                  manifest_entry(manifest, name) != nullptr
                      ? "it is in [overrides]; delete its entry there in mud.toml"
                      : std::string(),
                  exit_usage);
    }
    if (seen.insert(name).second) {
      removed.push_back(Removed{name, table_of(dep->dev)});
    }
  }
  return removed;
}

Result<UpdatePlan> plan_update(const std::vector<std::string>& names,
                               const std::vector<ManifestDep>& manifest,
                               const Lockfile& lockfile) {
  std::set<std::string> repin;
  std::set<std::string> drop;
  std::set<std::string> redeclare;
  const auto declared = [&](std::string_view name) {
    const LockedPackage* locked = find_locked(lockfile, name);
    return locked != nullptr && locked->declared;
  };
  if (names.empty()) {
    for (const ManifestDep& dep : manifest) {
      if (!dep.is_override) {
        repin.insert(dep.name);
      }
    }
    for (const LockedPackage& package : lockfile.packages) {
      if (find_dep(manifest, package.name) == nullptr) {
        (package.declared ? redeclare : drop).insert(package.name);
      }
    }
  }
  for (const std::string& name : names) {
    if (find_dep(manifest, name) != nullptr) {
      repin.insert(name);
    } else if (declared(name)) {
      redeclare.insert(name);
    } else if (find_locked(lockfile, name) != nullptr) {
      drop.insert(name);
    } else {
      return fail(ticked(name) + " is neither a dependency nor in mud.lock", {}, exit_usage);
    }
  }
  return UpdatePlan{{repin.begin(), repin.end()},
                    {drop.begin(), drop.end()},
                    {redeclare.begin(), redeclare.end()}};
}

bool denied_write(std::string_view output) {
  // EACCES and EROFS as the C library spells them, and ERROR_ACCESS_DENIED on Windows.
  return std::any_of(std::begin(denials), std::end(denials), [&](std::string_view denial) {
    return output.find(denial) != std::string_view::npos;
  });
}

// ---------------------------------------------------------------------------- declarations

std::string UrlHash::recorded() const {
  return lower(algorithm) + "=" + hex;
}

std::optional<UrlHash> parse_url_hash(std::string_view hash) {
  struct Algorithm {
    std::string_view name;
    std::size_t length;
  };
  static constexpr Algorithm algorithms[] = {
      {"MD5", 32},      {"SHA1", 40},     {"SHA224", 56},   {"SHA256", 64},   {"SHA384", 96},
      {"SHA512", 128},  {"SHA3_224", 56}, {"SHA3_256", 64}, {"SHA3_384", 96}, {"SHA3_512", 128}};
  const std::size_t equals = hash.find('=');
  if (equals == std::string_view::npos) {
    return std::nullopt;
  }
  std::string name(hash.substr(0, equals));
  std::transform(name.begin(), name.end(), name.begin(),
                 [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
  const std::string_view value = hash.substr(equals + 1);
  for (const Algorithm& algorithm : algorithms) {
    if (algorithm.name == name && is_hex(value, algorithm.length)) {
      return UrlHash{name, lower(value)};
    }
  }
  return std::nullopt;
}

std::string declared_ref(std::string_view git_tag) {
  constexpr std::string_view remote = "origin/";
  return std::string(git_tag.starts_with(remote) ? git_tag.substr(remote.size()) : git_tag);
}

Result<std::string> declared_subdir(std::string_view source_subdir) {
  if (source_subdir.find("${") != std::string_view::npos) {
    return std::string();
  }
  const std::string what = "SOURCE_SUBDIR `" + std::string(source_subdir) + "` ";
  if (!source_subdir.empty() &&
      (source_subdir.front() == '/' || (source_subdir.size() >= 2 && source_subdir[1] == ':'))) {
    return fail(what + "is not a folder inside its source");
  }
  std::string subdir;
  std::size_t begin = 0;
  while (begin <= source_subdir.size()) {
    const std::size_t end = std::min(source_subdir.find('/', begin), source_subdir.size());
    const std::string_view part = source_subdir.substr(begin, end - begin);
    if (!part.empty() && part != ".") {
      subdir += (subdir.empty() ? "" : "/") + std::string(part);
    }
    begin = end + 1;
  }
  if (const std::string problem = check_subdir(subdir); !problem.empty()) {
    return fail(what + problem);
  }
  return subdir;
}

std::string populated_package(std::string_view dependency, std::string_view fetchcontent_name) {
  std::string name = lower(std::string(dependency) + "-" + std::string(fetchcontent_name));
  for (char& c : name) {
    if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-')) {
      c = '-';
    }
  }
  return name.substr(0, 64);
}

std::string declared_sha256(std::string_view hash) {
  const auto parsed = parse_url_hash(hash);
  return parsed && parsed->algorithm == "SHA256" ? parsed->hex : std::string();
}

bool declaration_pinned(const Declaration& declaration, const LockedPackage& locked) {
  if (!locked.declared || locked.source.url != declaration.url) {
    return false;
  }
  if (declaration.git) {
    return locked.source.kind == Pin::Kind::git && locked.source.ref == declaration.ref &&
           commit_fits_ref(locked.source);
  }
  if (locked.source.kind != Pin::Kind::url) {
    return false;
  }
  if (declaration.hash.empty()) {
    return true;
  }
  // Another algorithm's hash is the one recorded when the archive was checked against it.
  const auto hash = parse_url_hash(declaration.hash);
  return hash && (hash->algorithm == "SHA256" ? hash->hex == locked.source.sha256
                                              : hash->recorded() == locked.url_hash);
}

bool declaration_written(const Declaration& written, const LockedPackage& locked) {
  if (!locked.declared || written.url != locked.source.url ||
      written.git != (locked.source.kind == Pin::Kind::git)) {
    return false;
  }
  // What a variable gives is known only to the configure, which makes the declaration itself.
  Declaration literal = written;
  if (literal.ref.find("${") != std::string::npos) {
    literal.ref = locked.source.ref;
  }
  if (literal.hash.find("${") != std::string::npos) {
    literal.hash.clear();
  }
  return declaration_pinned(literal, locked);
}

std::unexpected<Error> machine_dependency_error(std::string_view name, std::string_view needed) {
  return fail(ticked(name) + " requires " + ticked(needed) + ", which comes from this machine",
              "name both in [dependencies] to have them built by " + std::string(names::tool));
}

std::optional<std::string> store_cannot_stand_in(std::string_view name, const Error& error,
                                                 bool patched) {
  const std::string own = ticked(name);
  struct Refusal {
    std::string_view text;   // what follows the name in the error
    std::string_view reason;
  };
  static constexpr Refusal refusals[] = {
      {" installs a shared library", "it installs a shared library"},
      {" installs no usable CMake package", "it installs no usable CMake package"},
      {" installs no CMake package", "it installs no CMake package"},
      {" installs nothing", "it installs nothing"},
  };
  const std::string_view message = error.message;
  for (const Refusal& refusal : refusals) {
    const std::string start = own + std::string(refusal.text);
    if (message.substr(0, start.size()) == start) {
      return std::string(refusal.reason);
    }
  }
  if (message.substr(0, ("the CMake package of " + own + " defines no target").size()) ==
      "the CMake package of " + own + " defines no target") {
    return std::string("its CMake package defines no target");
  }
  if (message.starts_with(own + " requires ") &&
      message.ends_with(", which comes from this machine")) {
    return "it" + std::string(message.substr(own.size()));
  }
  if (patched) {
    return std::nullopt;
  }
  const std::string alone = "mud cannot build it on its own: ";
  for (const std::string_view step : {"configuring", "building", "installing"}) {
    if (message.starts_with(std::string(step) + " " + own + " failed")) {
      return alone + std::string(step) + " it failed";
    }
  }
  // A lookup, or a FetchContent request of its own, that nothing answers, or a tool it requires
  // that the machine lacks: the project may have switched off what needs it.
  for (const std::string_view need : {" requires ", " fetches ", " needs `"}) {
    if (message.starts_with(own + std::string(need))) {
      const std::string_view rest = message.substr(own.size());
      return alone + "it" + std::string(rest.substr(0, rest.find(", ")));
    }
  }
  return std::nullopt;
}

const ManifestDep* declared_entry(const Declaration& declaration, const NameMap& map,
                                  const std::vector<ManifestDep>& manifest) {
  if (const auto owner = map.package_for_url(declaration.url, declaration.ref, declaration.name)) {
    return manifest_entry(manifest, *owner);
  }
  if (const ManifestDep* named = manifest_entry(manifest, lower(declaration.name))) {
    return named;
  }
  const auto taken = map.package_for_find(declaration.name);
  return taken ? manifest_entry(manifest, *taken) : nullptr;
}

Result<std::optional<std::string>> declared_package(const Declaration& declaration,
                                                    const NameMap& map,
                                                    const std::vector<ManifestDep>& manifest) {
  const std::string what = ticked(declaration.name) + ", declared" +
                           (declaration.where.empty() ? "" : " at " + declaration.where) +
                           " from " + declaration.url + ",";
  const std::string add = "mud add <another name> " +
                          std::string(declaration.git ? "--git " : "--url ") + declaration.url;
  if (const auto owner = map.package_for_url(declaration.url, declaration.ref, declaration.name)) {
    // A dependency or an override of that name takes the place of the declaration.
    if (manifest_entry(manifest, *owner) != nullptr) {
      return std::optional<std::string>();
    }
    return owner;
  }
  const std::string name = lower(declaration.name);
  if (!is_package_name(name)) {
    return fail(what + " has a name that is not a package name",
                "add it to mud.toml under a package name: " + add);
  }
  // A dependency or an override of that name in mud.toml takes the place of the declaration,
  // whatever source it names: mud.toml says how the package is built.
  if (declared_entry(declaration, map, manifest) != nullptr) {
    return std::optional<std::string>();
  }
  // The name of an index package, or one of its CMake package names, from another source: the
  // project was written against the source it declares, so that source takes the package's
  // place in this build, as the declaration builds it, without the index entry's settings.
  if (const auto taken = map.package_for_find(name)) {
    return taken;
  }
  return std::optional<std::string>(name);
}

} // namespace mud::deps
