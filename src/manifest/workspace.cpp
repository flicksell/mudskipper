// Finds the members of a workspace and puts their manifests together. Rules:
// docs/contracts/workspace.md.
#include "manifest/workspace.hpp"

#include <algorithm>
#include <cstddef>
#include <map>
#include <set>
#include <system_error>
#include <utility>
#include <variant>

#include "spec/spec.hpp"
#include "util/fs.hpp"
#include "util/glob.hpp"
#include "util/names.hpp"
#include "util/suggest.hpp"

namespace mud {
namespace {

namespace fs = std::filesystem;

std::string ticked(std::string_view text) { return "`" + std::string(text) + "`"; }

std::unexpected<Error> refuse(std::string message, std::string help = {}) {
  return fail(std::move(message), std::move(help), exit_usage);
}

std::vector<std::string> parts_of(std::string_view path) {
  std::vector<std::string> parts;
  for (std::size_t start = 0; start <= path.size();) {
    const std::size_t end = std::min(path.find('/', start), path.size());
    parts.emplace_back(path.substr(start, end - start));
    start = end + 1;
  }
  return parts;
}

// The folders below `root` that `pattern` names and that hold `file`. A pattern passes over
// hidden folders and links, as the search for sources does.
std::vector<std::string> folders_of(const fs::path& root, const std::string& pattern,
                                    std::string_view file = names::manifest) {
  std::error_code error;
  std::vector<std::string> found = {""};
  for (const std::string& part : parts_of(pattern)) {
    std::vector<std::string> next;
    for (const std::string& folder : found) {
      const std::string prefix = folder.empty() ? "" : folder + "/";
      if (!is_pattern(part)) {
        next.push_back(prefix + part);
        continue;
      }
      for (fs::directory_iterator it(root / fs::path(folder), error), end; !error && it != end;
           it.increment(error)) {
        const std::string name = it->path().filename().string();
        std::error_code ignored;
        if (!name.starts_with('.') && segment_matches(part, name) &&
            it->symlink_status(ignored).type() == fs::file_type::directory) {
          next.push_back(prefix + name);
        }
      }
    }
    found = std::move(next);
  }
  std::erase_if(found, [&](const std::string& folder) {
    return !fs::is_regular_file(root / fs::path(folder) / file, error);
  });
  // As they are on disk: one build must not know a folder by two names.
  for (std::string& folder : found) {
    folder = generic_relative(case_on_disk(root / fs::path(folder)), case_on_disk(root));
  }
  return found;
}

// Whether `pattern` names `folder` or a folder above it.
bool covers(const std::string& pattern, const std::string& folder) {
  const std::vector<std::string> wanted = parts_of(pattern);
  const std::vector<std::string> parts = parts_of(folder);
  return wanted.size() <= parts.size() &&
         std::equal(wanted.begin(), wanted.end(), parts.begin(), segment_matches);
}

struct Folders {
  std::vector<std::string> members; // sorted
  std::vector<std::string> empty;   // the patterns that name no folder with a mud.toml
};

Folders member_folders(const fs::path& root, const WorkspaceSpec& spec) {
  Folders out;
  std::set<std::string> members;
  for (const std::string& pattern : spec.members) {
    const std::vector<std::string> found = folders_of(root, pattern);
    if (found.empty()) {
      out.empty.push_back(pattern);
    }
    for (const std::string& folder : found) {
      if (std::ranges::none_of(spec.exclude, [&](const std::string& excluded) {
            return covers(excluded, folder);
          })) {
        members.insert(folder);
      }
    }
  }
  out.members.assign(members.begin(), members.end());
  return out;
}

// What to do about a pattern that names no folder with a mud.toml.
std::string no_member_help(const fs::path& root, const std::string& pattern) {
  if (const auto cmake = folders_of(root, pattern, "CMakeLists.txt"); !cmake.empty()) {
    const std::string& folder = cmake.front();
    return ticked(folder) + " has a CMakeLists.txt, and a CMake project cannot be a member: take it out of "
                            "`members`, and add it to the member that uses it: " +
           std::string(names::tool) + " add " + parts_of(folder).back() + " --path " + folder + " -p <member>";
  }
  return "each member is a folder below this one with its own mud.toml, which `" + std::string(names::tool) +
         " new <name>` makes; one that has moved needs its new folder here";
}

// A folder by its real path, to know it by whichever way a `path` names it.
std::string real_folder(const fs::path& folder) {
  std::error_code error;
  const fs::path real = fs::weakly_canonical(folder, error);
  return (error ? folder.lexically_normal() : real).generic_string();
}

// The mud.toml of the member in `dir`, or another file of it, as messages name it.
std::string file_of(const fs::path& root, const std::string& dir,
                    std::string_view name = names::manifest) {
  return as_named(member_folder(root, dir) / name).generic_string();
}

// `path`, relative to the member in `dir`, relative to the workspace's root instead.
std::string from_root(const std::string& dir, const std::string& path) {
  if (fs::path(path).is_absolute()) {
    return path;
  }
  std::string text = (fs::path(dir) / fs::path(path)).lexically_normal().generic_string();
  while (text.size() > 1 && text.ends_with('/')) {
    text.pop_back();
  }
  return text;
}

Result<Member> read_member(const fs::path& folder, const std::string& dir,
                           const std::string& text, std::string_view profile) {
  const std::string file = file_of(folder, dir);
  Member member;
  member.dir = dir;
  auto manifest = parse_manifest(text, file);
  if (!manifest) {
    return std::unexpected(manifest.error());
  }
  const bool root = dir == ".";
  if (!root && manifest->workspace) {
    return refuse(file + ": a member of a workspace cannot have a [workspace] of its own",
                  "remove it, or leave the folder out of the workspace: `exclude = [\"" + dir +
                      "\"]` in the root's mud.toml");
  }
  if (!root && !manifest->overrides.empty()) {
    return refuse(file + ": a member of a workspace cannot have [overrides]",
                  "move the entry of " + ticked(manifest->overrides.front().name) +
                      " to [overrides] in the root's mud.toml, which settles it for every member");
  }
  if (manifest->root) {
    return refuse(file + ": a project with its own CMakeLists.txt ([cmake] root) cannot "
                                 "be a member of a workspace",
                  root ? "keep [workspace] in a mud.toml of its own, above the project"
                       : "leave it out with `exclude = [\"" + dir +
                             "\"]` in the root's mud.toml, and name it as a `path` dependency");
  }
  if (manifest->toolchain) {
    return refuse(file + ": a package of a workspace cannot have `cmake.toolchain`",
                  "the workspace is built for one system, the machine's own");
  }
  for (std::vector<Dependency>* deps : {&manifest->dependencies, &manifest->dev_dependencies}) {
    for (Dependency& dep : *deps) {
      if (dep.source) {
        if (auto* source = std::get_if<PathSource>(&*dep.source)) {
          source->path = from_root(dir, source->path);
        }
      }
    }
  }
  for (Unbuilt& library : manifest->unbuilt) {
    if (!library.path.empty() && !library.path.starts_with("$env{")) {
      library.path = from_root(dir, library.path);
    }
  }
  if (!profile.empty()) {
    choose_build(*manifest, profile);
  }
  member.manifest = std::move(*manifest);
  return member;
}

// The members that lead back to `name` along `uses`, `name` first and last; empty when none do.
std::vector<std::string> cycle_through(const Workspace& workspace, const std::string& name) {
  std::map<std::string, std::string> from; // each member reached, and the one before it
  std::vector<std::string> todo = {name};
  while (!todo.empty()) {
    const std::string at = std::move(todo.back());
    todo.pop_back();
    for (const std::string& next : workspace.find(at)->uses) {
      if (next == name) {
        std::vector<std::string> path = {name};
        for (std::string step = at; step != name; step = from.at(step)) {
          path.push_back(step);
        }
        path.push_back(name);
        std::ranges::reverse(path);
        return path;
      }
      if (from.emplace(next, at).second) {
        todo.push_back(next);
      }
    }
  }
  return {};
}

// The builds of `other` too.
void widen(Limits& only, const Limits& other) {
  if (only.profiles != other.profiles) {
    only.profiles.clear(); // of the two profiles there are, each has it
  }
  if (only.systems.empty() || other.systems.empty()) {
    only.systems.clear();
    return;
  }
  std::vector<std::string> systems;
  for (const std::string_view word : system_words) {
    if (std::ranges::find(only.systems, word) != only.systems.end() ||
        std::ranges::find(other.systems, word) != other.systems.end()) {
      systems.emplace_back(word);
    }
  }
  only.systems = std::move(systems);
}

// Takes the members' entries together: those that are members become `uses`, the rest the
// combined manifest's.
class Combiner {
public:
  explicit Combiner(Workspace& workspace) : workspace_(workspace) {
    for (const Member& member : workspace.members) {
      folders_[real_folder(member_folder(workspace.root, member.dir))] = &member;
    }
  }

  Result<void> add(Member& member) {
    Manifest& manifest = member.manifest;
    workspace_.manifest.by_profile = workspace_.manifest.by_profile || manifest.by_profile;
    enum class Table { dependencies, dev_dependencies, left_out };
    for (const Table table : {Table::dependencies, Table::dev_dependencies, Table::left_out}) {
      const bool dev = table == Table::dev_dependencies;
      std::vector<Dependency>& deps = table == Table::left_out ? manifest.left_out
                                      : dev                    ? manifest.dev_dependencies
                                                               : manifest.dependencies;
      std::vector<Dependency> kept;
      for (Dependency& dep : deps) {
        auto used = member_meant(member, dep, table == Table::left_out);
        if (!used) {
          return std::unexpected(used.error());
        }
        if (*used != nullptr) {
          if (table == Table::left_out) {
            kept.push_back(std::move(dep));
          } else {
            (dev ? member.dev_uses : member.uses).push_back(dep.name);
            if (!dep.only.empty()) {
              member.use_limits[dep.name] = dep.only;
            }
          }
          continue;
        }
        if (auto taken = take(member, dep, dev, table == Table::left_out); !taken) {
          return taken;
        }
        kept.push_back(std::move(dep));
      }
      deps = std::move(kept);
    }
    for (const Unbuilt& library : manifest.unbuilt) {
      if (auto taken = take_unbuilt(member, library); !taken) {
        return taken;
      }
    }
    return {};
  }

  Result<void> finish() {
    Manifest& combined = workspace_.manifest;
    for (auto& [name, taken] : unbuilt_) { // name order
      if (const auto built = entries_.find(name); built != entries_.end()) {
        return differ(taken.second, built->second.from, name);
      }
      combined.unbuilt.push_back(std::move(taken.first));
    }
    for (auto& [name, entry] : entries_) { // name order
      (entry.left_out ? combined.left_out
       : entry.dev    ? combined.dev_dependencies
                      : combined.dependencies)
          .push_back(std::move(entry.dep));
    }
    std::erase_if(combined.overrides,
                  [&](const Dependency& dep) { return settled_.contains(dep.name); });
    return {};
  }

private:
  struct Entry {
    Dependency dep;
    std::string from; // the first member with it
    bool dev = true;  // no member has it in [dependencies]
    bool left_out = true; // no member has it in the profile
  };

  // The member that `dep` of `member` is, or null when it is a package from elsewhere.
  Result<const Member*> member_meant(const Member& member, const Dependency& dep, bool left_out) {
    const Dependency* override_entry = nullptr;
    for (const Dependency& candidate : workspace_.manifest.overrides) {
      if (candidate.name == dep.name) {
        override_entry = &candidate;
        settled_.insert(dep.name);
      }
    }
    const Dependency& entry = override_entry != nullptr ? *override_entry : dep;
    const Member* named = workspace_.find(dep.name);
    const Member* found = nullptr;
    std::string missing; // a folder of the workspace that is not there
    if (entry.source) {
      if (const auto* source = std::get_if<PathSource>(&*entry.source)) {
        std::error_code error;
        if (is_inside(source->path, ".") && !fs::exists(workspace_.root / fs::path(source->path), error)) {
          missing = source->path;
        }
        const auto it = folders_.find(real_folder(workspace_.root / fs::path(source->path)));
        found = it == folders_.end() ? nullptr : it->second;
      }
    }
    const std::string where = file_of(workspace_.root, member.dir) + ": ";
    const auto line = [&](const Member& target) {
      const std::string path = generic_relative(member_folder(workspace_.root, target.dir),
                                                member_folder(workspace_.root, member.dir));
      return target.manifest.name + " = { path = \"" + path + "\" }";
    };
    if (found != nullptr && found != named) {
      return refuse(where + ticked(dep.name) + " is the mud package " +
                        ticked(found->manifest.name),
                    "name the dependency after the package it is: " + line(*found));
    }
    if (found == nullptr && named != nullptr) {
      return refuse(where + ticked(dep.name) + " is the name of a member of this workspace, but the "
                                               "entry means another package",
                    "to use the member, write " + line(*named));
    }
    if (found == nullptr && !missing.empty() && !left_out) {
      std::string members;
      for (const Member& one : workspace_.members) {
        if (&one != &member) members += (members.empty() ? "" : ", ") + line(one);
      }
      return refuse(where + ticked(dep.name) + " is to be in " + missing + ", a folder that does not exist",
                    "a member that was moved or renamed needs its new entry: " + members);
    }
    if (found == nullptr) {
      return nullptr;
    }
    if (entry.settings != Settings{}) {
      return refuse(where + "the entry of " + ticked(dep.name) + ", a member of this workspace, has "
                                                                 "settings",
                    "a member is built as its own mud.toml says: put them in " +
                        file_of(workspace_.root, found->dir));
    }
    if (found == &member) {
      return refuse(where + ticked(dep.name) + " depends on itself");
    }
    return found;
  }

  static std::unexpected<Error> differ(const std::string& one, const std::string& other,
                                       const std::string& name, const std::string& more = {}) {
    return refuse(ticked(one) + " and " + ticked(other) + " ask for " + ticked(name) +
                      " in different ways",
                  "write the same entry in both" + more);
  }

  // The same for a library that mud does not build, which no override can settle.
  Result<void> take_unbuilt(const Member& member, const Unbuilt& library) {
    const std::string& from = member.manifest.name;
    const std::string where = file_of(workspace_.root, member.dir) + ": ";
    if (workspace_.find(library.name) != nullptr) {
      return refuse(where + ticked(library.name) + " is the name of a member of this workspace, but "
                                                   "the entry means another library",
                    "give the entry another name: it is the library's `find`, `pkg-config` or `libs` "
                    "that say what it is");
    }
    if (std::ranges::find(workspace_.manifest.overrides, library.name, &Dependency::name) !=
        workspace_.manifest.overrides.end()) {
      return refuse(where + ticked(library.name) + " is not built by mud here, and [overrides] of the "
                                                   "root's mud.toml says how mud builds it",
                    "keep one of the two");
    }
    const auto [it, first] = unbuilt_.try_emplace(library.name, library, from);
    Unbuilt& known = it->second.first;
    Unbuilt same = library;
    same.dev = known.dev;
    if (!first && known != same) {
      return differ(it->second.second, from, library.name);
    }
    known.dev = known.dev && library.dev;
    return {};
  }

  // One entry for each package: those of two members agree, or the root's [overrides] says how.
  Result<void> take(const Member& member, const Dependency& dep, bool dev, bool left_out) {
    const auto settled = std::ranges::find(workspace_.manifest.overrides, dep.name,
                                           &Dependency::name);
    const bool overridden = settled != workspace_.manifest.overrides.end();
    const auto [it, first] = entries_.try_emplace(
        dep.name, Entry{overridden ? *settled : dep, member.manifest.name});
    Entry& known = it->second;
    known.dep.from_overrides = overridden;
    if (first) {
      known.dep.only = dep.only;
    } else {
      widen(known.dep.only, dep.only);
    }
    if (!left_out) { // what this profile does not have says nothing of where the others link it
      known.dev = known.dev && dev;
      known.left_out = false;
    }
    if (!overridden && !dep.source && is_library_version(dep.version)) {
      known.dep.asked.emplace_back(member.manifest.name, dep.version);
    }
    if (first || overridden) {
      return {};
    }
    if (known.dep.source != dep.source || known.dep.settings != dep.settings) {
      return differ(known.from, member.manifest.name, dep.name,
                    ", or settle it for the workspace: an entry for " + ticked(dep.name) +
                        " in [overrides] of the root's mud.toml takes the place of both");
    }
    if (is_library_version(dep.version) &&
        (!is_library_version(known.dep.version) ||
         compare_versions(dep.version, known.dep.version) > 0)) {
      known.dep.version = dep.version;
    }
    return {};
  }

  Workspace& workspace_;
  std::map<std::string, const Member*> folders_; // real path -> member
  std::map<std::string, Entry> entries_;
  std::map<std::string, std::pair<Unbuilt, std::string>> unbuilt_; // with the first member's name
  std::set<std::string> settled_; // names in [overrides] that a member's entry has
};

} // namespace

const Member* Workspace::find(std::string_view name) const {
  const auto it = std::ranges::find_if(
      members, [&](const Member& member) { return member.manifest.name == name; });
  return it == members.end() ? nullptr : &*it;
}

const Member* Workspace::at(std::string_view dir) const {
  const auto it = std::ranges::find(members, dir, &Member::dir);
  return it == members.end() ? nullptr : &*it;
}

Result<const Member*> Workspace::member(std::string_view name) const {
  if (const Member* found = find(name)) {
    return found;
  }
  std::vector<std::string_view> known;
  std::string names;
  for (const Member& member : members) {
    known.push_back(member.manifest.name);
    names += (names.empty() ? "" : ", ") + member.manifest.name;
  }
  // A package beside the members, or at the root, that `members` does not list.
  std::set<std::string> beside = {std::string(name)};
  for (const Member& member : members) {
    beside.insert((fs::path(member.dir).parent_path() / name).generic_string());
  }
  for (const std::string& folder : beside) {
    const std::string file = file_of(root, folder);
    const auto text = read_file(root / fs::path(folder) / names::manifest);
    const auto own = text ? parse_manifest(*text, file) : Result<Manifest>(fail("no manifest"));
    if (own && own->name == name && workspace_without(root / fs::path(folder))) {
      return refuse("the workspace has no member named " + ticked(name),
                    file + " is a package of that name: add \"" + folder + "\" to `members` in " +
                        file_of(root, ".") + ". Its members: " + names);
    }
  }
  return refuse("the workspace has no member named " + ticked(name),
                did_you_mean(name, known) + "its members: " + names);
}

std::vector<std::size_t> Workspace::dependencies_first() const {
  std::vector<std::size_t> order;
  std::vector<bool> seen(members.size(), false);
  const auto visit = [&](const auto& self, std::size_t at) -> void {
    if (seen[at]) return;
    seen[at] = true;
    for (const std::string& name : members[at].uses) {
      self(self, static_cast<std::size_t>(find(name) - members.data()));
    }
    order.push_back(at);
  };
  for (std::size_t i = 0; i < members.size(); ++i) visit(visit, i);
  return order;
}

bool is_member_option(std::string_view option) {
  return option.starts_with("CMAKE_UNITY_BUILD") ||
         (option.starts_with("CMAKE_") && option.find("VISIBILITY") != std::string_view::npos);
}

fs::path member_folder(const fs::path& root, std::string_view member) {
  return member == "." ? root : root / fs::path(member);
}

Result<std::optional<fs::path>> workspace_above(const fs::path& project_root) {
  std::optional<Error> wrong;
  const auto includes = [&](const fs::path& folder) {
    if (folder == project_root) {
      return false;
    }
    const auto text = read_file(folder / names::manifest);
    if (!text) {
      return false;
    }
    auto spec = parse_workspace(*text, as_named(folder / names::manifest).string());
    if (!spec) {
      wrong = spec.error();
      return true;
    }
    if (!*spec) {
      return false;
    }
    std::error_code error;
    return std::ranges::any_of(member_folders(folder, **spec).members,
                               [&](const std::string& member) {
                                 return fs::equivalent(folder / fs::path(member), project_root, error);
                               });
  };
  auto above = find_project_root(project_root, nullptr, includes);
  if (wrong) {
    return std::unexpected(std::move(*wrong));
  }
  return above;
}

Result<std::optional<fs::path>> workspace_root(const fs::path& project_root) {
  auto above = workspace_above(project_root);
  if (!above || *above) {
    return above;
  }
  const auto text = read_file(project_root / names::manifest);
  if (!text) {
    return std::nullopt;
  }
  auto own = parse_workspace(*text, as_named(project_root / names::manifest).string());
  if (!own) {
    return std::unexpected(own.error());
  }
  return *own ? std::optional<fs::path>(project_root) : std::nullopt;
}

std::optional<fs::path> workspace_without(const fs::path& folder) {
  std::optional<WorkspaceSpec> spec;
  const auto above = find_project_root(folder, nullptr, [&](const fs::path& at) {
    const auto text = at == folder ? Result<std::string>(fail("itself")) : read_file(at / names::manifest);
    auto read = text ? parse_workspace(*text, names::manifest)
                     : Result<std::optional<WorkspaceSpec>>(std::nullopt);
    if (read) spec = std::move(*read);
    return spec.has_value();
  });
  if (!above || !spec) {
    return std::nullopt;
  }
  const std::string relative = generic_relative(case_on_disk(folder), case_on_disk(*above));
  const auto named = [&](const std::string& pattern) { return covers(pattern, relative); };
  const Folders folders = member_folders(*above, *spec);
  const bool known = std::ranges::find(folders.members, relative) != folders.members.end() ||
                     std::ranges::any_of(spec->exclude, named);
  return known ? std::nullopt : std::optional<fs::path>(*above);
}

std::vector<std::string> members_below(const fs::path& folder) {
  const auto root = workspace_root(folder);
  if (!root || !*root) {
    return {};
  }
  const auto text = read_file(**root / names::manifest);
  const auto spec = text ? parse_workspace(*text, names::manifest)
                         : Result<std::optional<WorkspaceSpec>>(std::nullopt);
  if (!spec || !*spec) {
    return {};
  }
  std::vector<std::string> below;
  for (const std::string& member : member_folders(**root, **spec).members) {
    const std::string relative =
        generic_relative(case_on_disk(**root / fs::path(member)), case_on_disk(folder));
    if (relative != "." && is_inside(relative, ".")) {
      below.push_back(relative);
    }
  }
  return below;
}

Result<Workspace> read_members(const fs::path& root, const std::optional<EditedManifest>& edited,
                               std::string_view profile) {
  const auto text_of = [&](const std::string& dir) -> Result<std::string> {
    if (edited && edited->dir == dir) {
      return edited->text;
    }
    return read_file(member_folder(root, dir) / names::manifest);
  };
  Workspace workspace;
  workspace.root = root;
  const std::string file = file_of(root, ".");
  auto root_text = text_of(".");
  if (!root_text) {
    return std::unexpected(root_text.error());
  }
  auto top = parse_manifest(*root_text, file);
  if (!top) {
    return std::unexpected(top.error());
  }
  if (!top->workspace) {
    return refuse(file + " has no [workspace]");
  }
  const Folders folders = member_folders(root, *top->workspace);
  if (!folders.empty.empty()) {
    const std::string& pattern = folders.empty.front();
    return refuse(file + ": `workspace.members` names " + ticked(pattern) +
                      (is_pattern(pattern) ? ", which matches no folder with a mud.toml"
                                           : ", which is not a folder with a mud.toml"),
                  no_member_help(root, pattern));
  }

  Manifest& combined = workspace.manifest;
  combined.name = "workspace";
  combined.overrides = top->overrides;
  std::vector<std::string> dirs = folders.members;
  if (!top->name.empty()) {
    combined.name = top->name;
    combined.version = top->version;
    dirs.insert(dirs.begin(), ".");
  }
  if (dirs.empty()) {
    return refuse(file + ": the workspace has no members", "list their folders in `members`");
  }
  for (const std::string& dir : dirs) {
    if (dir != ".") {
      if (auto checked = check_no_links(root, fs::path(dir), PathKind::folder); !checked) {
        return refuse(file + ": `workspace.members` names " + ticked(dir) +
                          ", which is, or is below, a symbolic link",
                      "name the folder itself");
      }
    }
    auto text = text_of(dir);
    if (!text) {
      return std::unexpected(text.error());
    }
    auto member = read_member(root, dir, *text, profile);
    if (!member) {
      return std::unexpected(member.error());
    }
    if (const Member* other = workspace.find(member->manifest.name)) {
      return refuse("two members are named " + ticked(member->manifest.name) + ": " +
                        file_of(root, other->dir) + " and " + file_of(root, dir),
                    "give one of them another name");
    }
    std::error_code error;
    if (dir != "." && fs::exists(root / fs::path(dir) / names::lockfile, error)) {
      workspace.ignored_lockfiles.push_back(file_of(root, dir, names::lockfile));
    }
    workspace.members.push_back(std::move(*member));
  }
  std::ranges::sort(workspace.members, {}, [](const Member& member) -> const std::string& {
    return member.manifest.name;
  });
  return workspace;
}

Result<Workspace> load_workspace(const fs::path& root, const std::optional<EditedManifest>& edited,
                                 std::string_view profile) {
  auto read = read_members(root, edited, profile);
  if (!read) {
    return read;
  }
  Workspace workspace = std::move(*read);
  Manifest& combined = workspace.manifest;
  const Member& first = workspace.members.front();
  combined.msvc_static_runtime = first.manifest.msvc_static_runtime;
  combined.cpp = 0;
  combined.cpp_set = true;
  std::map<std::string, std::string> option_from;
  const auto year = [](int standard) { return standard == 99 ? 1999 : 2000 + standard; };
  Combiner combiner(workspace);
  for (Member& member : workspace.members) {
    const Manifest& manifest = member.manifest;
    combined.cpp = std::max(combined.cpp, manifest.cpp);
    if (manifest.c && (!combined.c || year(*manifest.c) > year(*combined.c))) {
      combined.c = manifest.c;
    }
    if (manifest.msvc_static_runtime != combined.msvc_static_runtime) {
      return refuse(ticked(first.manifest.name) + " and " + ticked(manifest.name) +
                        " have different `msvc-runtime` settings",
                    "a program has one MSVC runtime library, and so has the workspace: write the "
                    "same `msvc-runtime` in [build] of every member");
    }
    // One set of libraries for all members: with it, as soon as one member asks.
    combined.debug_dependencies = combined.debug_dependencies || manifest.debug_dependencies;
    for (const auto& [name, value] : manifest.cmake_options) {
      if (is_member_option(name)) {
        continue; // its own CMakeLists.txt sets it
      }
      const auto [it, added] = combined.cmake_options.emplace(name, value);
      if (added) {
        option_from[name] = manifest.name;
      } else if (it->second != value) {
        return refuse(ticked(option_from[name]) + " and " + ticked(manifest.name) +
                          " give the CMake option " + ticked(name) + " different values",
                      "the workspace is configured once, and each option has one value in it");
      }
    }
    // What the build.cmake of one member may take from the machine: they are configured together.
    for (const auto list : {&Manifest::from_machine, &Manifest::pkg_config_from_machine,
                            &Manifest::variables_from_machine, &Manifest::environment}) {
      for (const std::string& name : manifest.*list) {
        if (std::ranges::find(combined.*list, name) == (combined.*list).end()) {
          (combined.*list).push_back(name);
        }
      }
    }
    if (auto added = combiner.add(member); !added) {
      return std::unexpected(added.error());
    }
  }
  if (auto finished = combiner.finish(); !finished) {
    return std::unexpected(finished.error());
  }
  for (const auto& [name, from] : option_from) {
    const auto gives = [&](const Member& member) { return member.manifest.cmake_options.contains(name); };
    if ((name.starts_with("CMAKE_CXX_FLAGS") || name.starts_with("CMAKE_C_FLAGS")) &&
        !std::ranges::all_of(workspace.members, gives) &&
        !(workspace.at(".") != nullptr && gives(*workspace.at(".")))) {
      workspace.spreading_flags[name] = from;
    }
  }
  for (const Member& member : workspace.members) {
    if (const auto cycle = cycle_through(workspace, member.manifest.name); !cycle.empty()) {
      std::string path;
      for (const std::string& name : cycle) {
        path += (path.empty() ? "" : " -> ") + name;
      }
      return refuse("members of the workspace depend on each other: " + path,
                    "move what both need into a member that depends on neither");
    }
  }
  return workspace;
}

} // namespace mud
