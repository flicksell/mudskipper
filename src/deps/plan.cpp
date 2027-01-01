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

#include "util/credentials.hpp"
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
  return index.find(name);
}

std::string too_high(std::string_view name, std::string_view asked, std::string_view newest) {
  return ticked(name) + " asks for version " + std::string(asked) +
         " or higher, but the index has " + std::string(newest);
}

// The help for `mud add <name>` with no source when the index has no such package.
std::string not_in_index_help(std::string_view name, const Index& index) {
  if (const std::optional<PackageGuess> guess = guess_package(index, name)) {
    if (guess->by_find) {
      return "the package is called " + ticked(guess->name) + ": mud add " + guess->name;
    }
    // `json` is no typo of `cjson` alone.
    const bool others = std::ranges::any_of(index.entries, [&](const IndexEntry& entry) {
      return entry.name != guess->name && entry.name.find(name) != std::string::npos;
    });
    return "did you mean " + ticked(guess->name) + "?" +
           (others ? " `mud search " + std::string(name) + "` lists more" : "");
  }
  return "look for it with `mud search`, or add it from its repository: mud add " +
         std::string(name) + " --git <url>";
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
                  "add " + ticked(module_only) + " to `find`, or set another `module-only` in mud.toml",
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

Error with_guess(Error error, std::string_view name, const ManifestDep* manifest,
                 const Index& index) {
  if (manifest == nullptr || manifest->source || manifest->unindexed ||
      find_entry(index, name) != nullptr) {
    return error;
  }
  if (const std::optional<PackageGuess> guess = guess_package(index, name)) {
    error.help = (guess->by_find ? "the package is called " + ticked(guess->name) + "; if you mean another, "
                                 : "did you mean " + ticked(guess->name) + "? If not, ") +
                 error.help;
  }
  return error;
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
  // Asked for as a shared library, one is not looked up as a static one, whatever the index says of
  // the static build: `<Name>_USE_STATIC_LIBS` is what CMake's Find modules call that.
  if (asks_for_shared(layered)) {
    for (auto& [variable, value] : layered.find_variables) {
      if (variable.ends_with("_USE_STATIC_LIBS") &&
          (manifest == nullptr || !manifest->settings.find_variables.contains(variable))) {
        value = "OFF";
      }
    }
  }
  spec.settings = std::move(layered);
  if (manifest != nullptr || has_own) {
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
    return fail_index_lacks(ticked(name) + " is not in the index",
                "give its source in mud.toml: " + std::string(name) + " = { git = \"<url>\" }",
                exit_usage);
  }
  spec.from_index = true;
  spec.source = index->source;
  spec.index_version = index->version;
  spec.changes = index->changes;
  spec.withdrawn = index->withdrawn;
  if (manifest != nullptr && manifest->version != "*") {
    spec.min_version = manifest->version;
    spec.settled = settles_version(*manifest);
  }
  if (is_library_version(spec.min_version) &&
      compare_versions(index->version, spec.min_version) < 0) {
    return fail_index_lacks(too_high(name, spec.min_version, index->version));
  }
  if (auto checked = check_submodules(name, spec); !checked) {
    return std::unexpected(checked.error());
  }
  if (auto checked = check_build(name, spec.settings, has_own); !checked) {
    return std::unexpected(checked.error());
  }
  return spec;
}

// ---------------------------------------------------------------------------- versions

namespace {

// Every version, newest first: "12.2.1, 11.2.0".
std::string version_list(const std::vector<const IndexEntry*>& versions) {
  std::string text;
  for (auto it = versions.rbegin(); it != versions.rend(); ++it) {
    text += (text.empty() ? "" : ", ") + (*it)->version +
            ((*it)->withdrawn.empty() ? "" : " (withdrawn)");
  }
  return text;
}

std::string withdrawn_text(const IndexEntry& entry) {
  return ticked(entry.name) + " " + entry.version + " is withdrawn: " + entry.withdrawn;
}

} // namespace

bool settles_version(const ManifestDep& entry) {
  return entry.settles && !entry.source && is_library_version(entry.version);
}

Minimums minimums_of(const std::vector<ManifestDep>& entries) {
  Minimums minimums;
  for (const ManifestDep& dep : entries) {
    if (!dep.source && !dep.declared && is_library_version(dep.version)) {
      minimums[dep.name] = dep.version;
    }
  }
  return minimums;
}

Result<const IndexEntry*> choose_version(const Index& index, std::string_view name,
                                         std::string_view minimum, std::string* passed_over) {
  const std::vector<const IndexEntry*> versions = index.versions(name);
  if (versions.empty()) {
    return nullptr;
  }
  const IndexEntry* newest = index.find(name);
  const IndexEntry* withdrawn = newest->withdrawn.empty() ? nullptr : newest;
  if (is_library_version(minimum)) {
    withdrawn = nullptr;
    const IndexEntry* beyond = nullptr;
    for (const IndexEntry* entry : versions) { // oldest first
      const int order = compare_versions(entry->version, minimum);
      if (order < 0 || (order > 0 && is_prerelease(entry->version))) {
        continue;
      }
      if (!compatible_versions(entry->version, minimum, entry->breaks_at)) {
        beyond = beyond == nullptr ? entry : beyond;
        continue;
      }
      if (!entry->withdrawn.empty()) {
        withdrawn = withdrawn == nullptr ? entry : withdrawn;
        continue;
      }
      if (withdrawn != nullptr && passed_over != nullptr &&
          compare_versions(withdrawn->version, minimum) == 0) {
        *passed_over = withdrawn_text(*withdrawn) + "; " + entry->version + " is used";
      }
      return entry;
    }
    if (withdrawn == nullptr && beyond != nullptr) {
      return fail_index_lacks("the index has no version of " + ticked(name) + " from " + std::string(minimum) +
                      " on that code written for it works with: the next one, " + beyond->version +
                      ", may break it",
                  "it has " + version_list(versions) + "; name the one to use in mud.toml",
                  exit_usage);
    }
    if (withdrawn == nullptr) {
      return fail_index_lacks(too_high(name, minimum, newest->version));
    }
  }
  if (withdrawn == nullptr) {
    if (is_prerelease(newest->version)) {
      return fail("every version of " + ticked(name) + " that is left is a pre-release",
                  "name the one to use: " + newest->version, exit_usage);
    }
    return newest;
  }
  return fail(withdrawn_text(*withdrawn),
              newest->withdrawn.empty() ? "the newest version is " + newest->version
                                        : "no version of " + ticked(name) + " is left to use",
              exit_usage);
}

Result<const IndexEntry*> updated_version(const Index& index, std::string_view name,
                                          std::string_view pinned, std::string_view minimum) {
  const bool asked = is_library_version(minimum);
  const bool pin_counts = is_library_version(pinned) &&
                          (!asked || compare_versions(pinned, minimum) >= 0);
  const std::string_view beside = pin_counts ? pinned : asked ? minimum : std::string_view();
  const IndexEntry* best = index.newest(name, beside);
  if (best != nullptr && (!asked || compare_versions(best->version, minimum) >= 0)) {
    return best;
  }
  return choose_version(index, name, beside);
}

const IndexEntry* version_beyond(const Index& index, std::string_view name,
                                 std::string_view version) {
  const IndexEntry* newest = index.newest(name);
  return newest != nullptr && is_library_version(version) &&
                 compare_versions(newest->version, version) > 0 &&
                 !compatible_versions(newest->version, version, newest->breaks_at)
             ? newest
             : nullptr;
}

Error versions_apart(const Index& index, std::string_view name,
                     std::pair<std::string, std::string> one,
                     std::pair<std::string, std::string> other, bool named) {
  if (compare_versions(one.second, other.second) > 0) {
    std::swap(one, other);
  }
  const auto chosen = choose_version(index, name, other.second);
  std::string help = "a build has one version of a library: use versions of the two that go together";
  if (chosen && *chosen != nullptr) {
    const std::string& higher = (*chosen)->version;
    help += ", or build both with " + higher + ": " +
            (named ? "mud update " + std::string(name) + "@" + higher
                   : std::string(name) + " = \"" + higher + "\" in [overrides] of mud.toml");
  }
  return Error{one.first + " asks for " + ticked(name) + " " + one.second + " and " + other.first +
                   " for " + other.second + ", and code written for one may not work with the other",
               std::move(help),
               exit_usage};
}

std::optional<Error> members_apart(const Index& index, const ManifestDep& entry) {
  const std::vector<const IndexEntry*> versions = index.versions(entry.name);
  const auto highest = std::ranges::find(entry.asked, entry.version,
                                         &std::pair<std::string, std::string>::second);
  if (versions.empty() || highest == entry.asked.end()) {
    return std::nullopt;
  }
  for (const auto& [member, version] : entry.asked) {
    if (!compatible_versions(version, entry.version, versions.front()->breaks_at)) {
      return versions_apart(index, entry.name, {ticked(member), version},
                            {ticked(highest->first), highest->second}, true);
    }
  }
  return std::nullopt;
}

std::pair<std::string, std::string> name_and_version(std::string_view text) {
  const std::size_t at = text.find('@');
  return {std::string(text.substr(0, at)),
          at == std::string_view::npos ? std::string() : std::string(text.substr(at + 1))};
}

Result<const IndexEntry*> named_version(const Index& index, std::string_view name,
                                        std::string_view version) {
  if (!is_library_version(version)) {
    return fail(ticked(version) + " is not a version", "write it as in fmt@11.2.0", exit_usage);
  }
  if (const IndexEntry* entry = index.find(name, version)) {
    return entry;
  }
  return fail_index_lacks("the index has no version " + std::string(version) + " of " + ticked(name),
              "it has " + version_list(index.versions(name)), exit_usage);
}

// ---------------------------------------------------------------------------- the lockfile

std::optional<IndexRefresh> index_refresh_for(const std::vector<ManifestDep>& entries,
                                              const Lockfile& lockfile, const Index& index) {
  std::optional<IndexRefresh> refresh;
  for (const ManifestDep& dep : entries) {
    if (dep.source || dep.declared || dep.left_out) {
      continue; // what this build does not use is no reason to fetch the index
    }
    const bool any_version = !is_library_version(dep.version);
    const LockedPackage* locked = lockfile.find(dep.name);
    const bool pinned = locked != nullptr && !locked->declared &&
                        is_library_version(locked->version) &&
                        (any_version || compare_versions(locked->version, dep.version) >= 0);
    if (index.find(dep.name) == nullptr) {
      return IndexRefresh::always;
    }
    if (pinned) {
      // Pinned with a newer index than this one: what the lockfile records of it is enough.
      if (index.find(dep.name, locked->version) == nullptr) {
        const auto parsed = read_index_entry(locked->entry, dep.name + ".toml");
        if (!parsed || !recorded_entry(*parsed, *index.find(dep.name), *locked).entry) {
          return IndexRefresh::always;
        }
      }
      continue;
    }
    if (!choose_version(index, dep.name, dep.version)) {
      return IndexRefresh::always;
    }
    // An override is pinned only when the graph needs it, so a missing pin says nothing.
    if (!dep.is_override) {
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

std::optional<Kept> already_there(const AddEntry& request, const std::filesystem::path& folder,
                                  const std::vector<ManifestDep>& manifest,
                                  const Lockfile& lockfile) {
  const auto [name, version] = name_and_version(request.name);
  const ManifestDep* dep = find_dep(manifest, name);
  if (dep == nullptr) {
    return std::nullopt;
  }
  const LockedPackage* locked = find_locked(lockfile, name);
  const std::string& at = locked != nullptr ? locked->version : dep->version;
  if (request.name.find('@') != std::string::npos &&
      (dep->source || !is_library_version(version) || !is_library_version(at) ||
       compare_versions(version, at) != 0)) {
    return std::nullopt;
  }
  if (!request.git.empty() || !request.url.empty() || !request.path.empty()) {
    const auto same = [&](const Pin& source) {
      switch (source.kind) {
      case Pin::Kind::git:
        return source.url == request.git && source.ref_kind == request.ref_kind &&
               source.ref == (request.ref_kind == "rev" ? lower(request.ref) : request.ref);
      case Pin::Kind::url:
        return source.url == request.url &&
               (request.sha256.empty() || source.sha256 == lower(request.sha256));
      case Pin::Kind::path:
        return !request.path.empty() &&
               (folder / source.url / "").lexically_normal() == (request.path / "").lexically_normal();
      }
      return false;
    };
    if (!dep->source || !same(*dep->source)) {
      return std::nullopt;
    }
  }
  if (!request.profiles.empty() && request.profiles != dep->profiles) {
    return std::nullopt; // plan_add says what to write instead
  }
  std::string text = name;
  if (locked != nullptr) {
    text = label(*locked);
  } else if (dep->source) {
    text += " (" + dep->source->url + ")";
  } else if (is_library_version(dep->version)) {
    text += " " + dep->version;
  }
  return Kept{name, std::move(text), table_of(dep->dev), dep->profiles};
}

Result<ManifestDep> plan_add(const AddEntry& request, const std::filesystem::path& folder,
                             const std::vector<ManifestDep>& manifest,
                             const Index& index, const std::optional<std::string>& url_owner,
                             std::string_view beside) {
  const auto [name, version] = name_and_version(request.name);
  const bool from_index = request.git.empty() && request.url.empty() && request.path.empty();
  if (!is_package_name(name)) {
    // `ZLIB`, as a find_package calls it, is a library all the same.
    return fail(ticked(name) + " is not a valid dependency name",
                from_index && guess_package(index, name)
                    ? not_in_index_help(name, index)
                    : "a name is lower-case letters, digits and `_ . + -`, starting with a letter or "
                      "digit",
                exit_usage);
  }
  if (!request.git.empty() + !request.url.empty() + !request.path.empty() > 1) {
    return fail("only one of `--git`, `--url` and `--path` may be used", {}, exit_usage);
  }
  if (request.name.find('@') != std::string::npos && !from_index) {
    return fail("`@" + version + "` names a version of the index, and the source is given",
                "leave it out, or the source", exit_usage);
  }
  if (has_credentials(request.git) || has_credentials(request.url)) {
    return fail(std::string(request.git.empty() ? "`--url`" : "`--git`") +
                    " holds a user name or a password",
                credentials_help, exit_usage);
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
    std::string help = "edit its entry in mud.toml";
    if (!request.profiles.empty() && request.profiles != existing->profiles) {
      help = "write `profiles = [\"" + request.profiles.front() + "\"]` in its entry in mud.toml";
    }
    if (from_index && !existing->source && request.name.find('@') != std::string::npos) {
      const auto entry = named_version(index, name, version);
      if (!entry) {
        return std::unexpected(entry.error());
      }
      // The pin stays while it is not lower than what mud.toml asks for: that takes both.
      help = "set its version in mud.toml to \"" + (*entry)->version + "\", then run `mud update " +
             name + "@" + (*entry)->version + "`";
    }
    return fail(ticked(name) + " is already in [" + table_of(existing->dev) + "]", std::move(help),
                exit_usage);
  }

  ManifestDep dep;
  dep.name = name;
  dep.dev = request.dev;
  dep.profiles = request.profiles;
  if (!request.path.empty()) {
    // Written relative to the project when it can be, as `mud.toml` should hold it.
    const std::filesystem::path relative = request.path.lexically_relative(folder);
    Pin source;
    source.kind = Pin::Kind::path;
    source.url = (relative.empty() ? request.path : relative).generic_string();
    dep.source = std::move(source);
    return dep;
  }
  if (request.git.empty() && request.url.empty()) {
    if (find_entry(index, name) == nullptr) {
      return fail_index_lacks(ticked(name) + " is not in the index", not_in_index_help(name, index),
                  exit_usage);
    }
    auto entry = request.name.find('@') == std::string::npos
                     ? updated_version(index, name, beside, {})
                     : named_version(index, name, version);
    if (entry && !(*entry)->withdrawn.empty()) {
      entry = fail(withdrawn_text(**entry), "mud add " + name + " takes the newest version",
                   exit_usage);
    }
    if (!entry) {
      return std::unexpected(entry.error());
    }
    dep.version = (*entry)->version;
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
  std::set<std::string> indirect;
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
        (package.declared ? redeclare : indirect).insert(package.name);
      }
    }
  }
  for (const std::string& name : names) {
    if (find_dep(manifest, name) != nullptr) {
      repin.insert(name);
    } else if (declared(name)) {
      redeclare.insert(name);
    } else if (find_locked(lockfile, name) != nullptr) {
      indirect.insert(name);
    } else {
      return fail(ticked(name) + " is neither a dependency nor in mud.lock", {}, exit_usage);
    }
  }
  return UpdatePlan{{repin.begin(), repin.end()},
                    {indirect.begin(), indirect.end()},
                    {redeclare.begin(), redeclare.end()}};
}

namespace {

// What `settings` name as built first: packages, and programs that the index may have as well.
void add_named(const Settings& settings, std::set<std::string>& needs) {
  needs.insert(settings.deps.begin(), settings.deps.end());
  if (settings.sources) {
    needs.insert(settings.sources->deps.begin(), settings.sources->deps.end());
  }
  if (settings.commands) {
    needs.insert(settings.commands->deps.begin(), settings.commands->deps.end());
    needs.insert(settings.commands->tools.begin(), settings.commands->tools.end());
  }
}

// Whether a library built with `settings` over those of its index entry can need other packages:
// those that say how it is linked or looked up change nothing of its build.
bool build_differs(Settings settings) {
  settings.targets.clear();
  settings.find.clear();
  settings.module_only.clear();
  settings.components.clear();
  settings.aliases.clear();
  settings.find_variables.clear();
  settings.cpp.reset();
  return settings != Settings{};
}

} // namespace

std::optional<std::set<std::string>> needed_packages(const std::vector<ManifestDep>& manifest,
                                                     const Lockfile& lockfile, const Index& index,
                                                     const MeasuredNeeds& measured,
                                                     const BuiltPackages& built) {
  std::vector<std::string> todo;
  for (const ManifestDep& dep : manifest) {
    if (!dep.is_override) {
      todo.push_back(dep.name);
    }
  }
  for (const LockedPackage& package : lockfile.packages) {
    if (package.declared) {
      todo.push_back(package.name);
    }
  }
  std::set<std::string> needed;
  while (!todo.empty()) {
    const std::string name = std::move(todo.back());
    todo.pop_back();
    const LockedPackage* locked = find_locked(lockfile, name);
    if (locked == nullptr || !needed.insert(name).second) {
      continue; // one that is not pinned: a program of the machine, or for the next build to pin
    }
    std::set<std::string> needs;
    bool known = false;
    const auto last = built.find(name);
    if (last != built.end() &&
        (!locked->version.empty() ? last->second.version == locked->version
         : locked->source.kind == Pin::Kind::path
             ? true
             : last->second.source.starts_with(source_identity(locked->source)))) {
      known = true;
      needs = last->second.deps;
    }
    const ManifestDep* dep = manifest_entry(manifest, name);
    if (!locked->version.empty()) {
      const auto row = measured.find({name, locked->version});
      if (row != measured.end()) {
        known = known || dep == nullptr || !build_differs(dep->settings);
        needs.insert(row->second.begin(), row->second.end());
      }
      if (const IndexEntry* entry = index.find(name, locked->version)) {
        add_named(entry->settings, needs);
      }
    }
    if (dep != nullptr) {
      add_named(dep->settings, needs);
    }
    if (!known) {
      return std::nullopt;
    }
    todo.insert(todo.end(), needs.begin(), needs.end());
  }
  return needed;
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

std::unexpected<Error> machine_dependency_error(std::string_view name, std::string_view needed) {
  return fail(ticked(name) + " requires " + ticked(needed) + ", which comes from this machine",
              "name both in [dependencies] to have them built by " + std::string(names::tool));
}

std::optional<std::string> store_cannot_stand_in(std::string_view name, const Error& error) {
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
