// `mud tree [--why <name>]`: the dependency graph of the last build. Rules:
// docs/contracts/cli.md, `mud tree`.
#include "cli/commands.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "deps/deps.hpp"
#include "driver/driver.hpp"
#include "lockfile/lockfile.hpp"
#include "manifest/manifest.hpp"
#include "store/store.hpp"
#include "util/fs.hpp"
#include "util/log.hpp"
#include "util/names.hpp"

namespace mud::cli {
namespace {

namespace fs = std::filesystem;

std::string ticked(std::string_view text) { return "`" + std::string(text) + "`"; }

// At most this many paths are printed by --why.
constexpr std::size_t max_paths = 100;

// Where a tree starts: the project, or a member of a workspace.
struct Top {
  std::string project;                           // "<name> v<version>", or the folder name
  std::string name = {};                         // the member's; empty for a project
  std::vector<std::string> roots = {};           // [dependencies], sorted
  std::vector<std::string> dev_roots = {};       // [dev-dependencies], sorted
  std::vector<std::string> declared = {};        // FetchContent packages mud.toml lacks, sorted
};

struct Graph {
  std::vector<Top> tops;
  std::set<std::string> members;                 // of the workspace: built with the project
  std::set<std::string> overridden;              // names in [overrides]
  std::map<std::string, std::vector<std::string>> edges; // built package -> its dependencies
  std::map<std::string, std::string> labels;     // name -> "<name> <version or commit>"
  std::set<std::string> declared_all;            // every package pinned for a declaration
  std::set<std::string> in_tree;                 // declared, built in the project's own build
  std::set<std::string> left;                    // declared, and left to FetchContent
  // Packages the index builds on other systems only -> those, as text. No build here has them.
  std::map<std::string, std::string> elsewhere;
  // Libraries that mud does not build -> what the tree says of each: "from this machine".
  std::map<std::string, std::string> unbuilt;
  // The dependencies that not every build has, each with the Top::name it is one of.
  std::map<std::pair<std::string, std::string>, Limits> limited;
  bool recorded = false;                         // a build recorded its entries
  std::string profile;                           // of that build
};

// "<name> <version>", "<name> <first 10 of the commit>", or "<name>" for an archive.
std::string label_of(const std::string& name, const LockedPackage* locked,
                     const EntryMeta* meta) {
  if (locked != nullptr) {
    if (!locked->version.empty()) {
      return name + " " + locked->version;
    }
    if (locked->source.kind == Pin::Kind::git) {
      return name + " " + locked->source.commit.substr(0, 10);
    }
    return name;
  }
  if (meta != nullptr && !meta->version.empty()) {
    return name + " " + meta->version;
  }
  return name;
}

std::string titled(const Manifest& manifest) { return manifest.name + " v" + manifest.version; }

// The names in the [dependencies] of `manifest`, or its [dev-dependencies], and in `uses`, sorted.
std::vector<std::string> names_of(const Manifest& manifest, bool dev,
                                  const std::vector<std::string>& uses = {}) {
  std::vector<std::string> names = uses;
  for (const Dependency& dep : dev ? manifest.dev_dependencies : manifest.dependencies) {
    names.push_back(dep.name);
  }
  for (const Unbuilt& library : manifest.unbuilt) {
    if (library.dev == dev) {
      names.push_back(library.name);
    }
  }
  std::ranges::sort(names);
  return names;
}

void add_unbuilt(Graph& graph, const std::string& owner, const Manifest& manifest) {
  for (const Unbuilt& library : manifest.unbuilt) {
    std::string systems;
    for (const std::string& system : library.only_on) {
      systems += (systems.empty() ? "" : " and ") + system;
    }
    graph.unbuilt[library.name] = !systems.empty()      ? systems + " only"
                                  : library.path.empty() ? "from this machine"
                                                         : "prebuilt";
    if (!library.only.empty()) {
      graph.limited[{owner, library.name}] = library.only;
    }
  }
}

void limit(Graph& graph, const std::string& owner, const Manifest& manifest) {
  for (const auto* deps : {&manifest.dependencies, &manifest.dev_dependencies}) {
    for (const Dependency& dep : *deps) {
      if (!dep.only.empty()) {
        graph.limited[{owner, dep.name}] = dep.only;
      }
    }
  }
}

Result<Graph> load_graph(const fs::path& root, bool has_manifest, const Workspace* workspace,
                         const std::vector<std::string>& members) {
  Graph graph;
  if (workspace != nullptr) {
    for (const Member& member : workspace->members) {
      const std::string& name = member.manifest.name;
      graph.members.insert(name);
      graph.edges[name] = names_of(member.manifest, false, member.uses);
      graph.labels[name] = titled(member.manifest);
      add_unbuilt(graph, name, member.manifest);
      limit(graph, name, member.manifest);
      for (const auto& [used, only] : member.use_limits) {
        graph.limited[{name, used}] = only;
      }
      if (members.empty() || std::ranges::find(members, name) != members.end()) {
        graph.tops.push_back(
            Top{titled(member.manifest), name, graph.edges[name],
                names_of(member.manifest, true, member.dev_uses)});
      }
    }
    // An override that settles a member's entry is no longer among the combined manifest's.
    auto manifest = load_manifest(root / names::manifest);
    if (!manifest) {
      return std::unexpected(manifest.error());
    }
    for (const Dependency& dep : manifest->overrides) {
      graph.overridden.insert(dep.name);
    }
  } else {
    graph.tops.push_back(Top{root.filename().string()});
  }
  if (workspace == nullptr && has_manifest) {
    auto manifest = load_manifest(root / names::manifest);
    if (!manifest) {
      return std::unexpected(manifest.error());
    }
    add_unbuilt(graph, {}, *manifest);
    limit(graph, {}, *manifest);
    graph.tops.front() =
        Top{titled(*manifest), {}, names_of(*manifest, false), names_of(*manifest, true)};
    for (const Dependency& dep : manifest->overrides) {
      graph.overridden.insert(dep.name);
    }
  }
  auto lockfile = load_project_lockfile(root);
  if (!lockfile) {
    return std::unexpected(lockfile.error());
  }

  // The dev profile's record, else the release profile's: the edges are each entry's `deps`.
  ProfileName profile = ProfileName::dev;
  std::optional<std::vector<fs::path>> prefixes = recorded_prefixes(root, profile);
  if (!prefixes) {
    profile = ProfileName::release;
    prefixes = recorded_prefixes(root, profile);
  }
  const bool leaves = prefixes && leaves_declared(root, profile);
  std::map<std::string, EntryMeta> metas;
  if (prefixes) {
    graph.recorded = true;
    graph.profile = to_string(profile);
    for (const fs::path& prefix : *prefixes) {
      const auto text = read_file(prefix / names::entry_meta);
      if (!text) {
        continue; // deleted since: the package shows as not built
      }
      if (auto meta = parse_meta(*text)) {
        metas[meta->name] = std::move(*meta);
      }
    }
  }
  for (const auto& [name, meta] : metas) {
    std::vector<std::string>& children = graph.edges[name];
    for (const auto& dep : meta.deps) {
      children.push_back(dep.first);
    }
  }

  std::set<std::string> named;
  for (const Top& top : graph.tops) {
    named.insert(top.roots.begin(), top.roots.end());
    named.insert(top.dev_roots.begin(), top.dev_roots.end());
  }
  std::vector<std::string> declared;
  for (const LockedPackage& locked : lockfile->packages) {
    if (std::string systems = built_elsewhere(locked); !systems.empty()) {
      graph.elsewhere[locked.name] = std::move(systems);
    }
    if (locked.declared) {
      graph.declared_all.insert(locked.name);
      if (locked.in_tree || !locked.populate.empty()) {
        graph.in_tree.insert(locked.name);
      } else if (leaves && !metas.contains(locked.name)) {
        graph.left.insert(locked.name);
      }
      if (!named.contains(locked.name)) {
        declared.push_back(locked.name);
      }
    }
  }
  std::set<std::string> everyone = named;
  everyone.insert(declared.begin(), declared.end());
  if (workspace == nullptr) {
    graph.tops.front().declared = std::move(declared);
  } else if (!declared.empty() && members.empty()) {
    // Which member's build.cmake declares each is not recorded.
    graph.tops.push_back(Top{"workspace", {}, {}, {}, std::move(declared)});
  }
  for (const auto& [name, children] : graph.edges) {
    everyone.insert(name);
    everyone.insert(children.begin(), children.end());
  }
  for (const std::string& name : everyone) {
    if (graph.members.contains(name)) {
      continue;
    }
    const auto meta = metas.find(name);
    graph.labels[name] =
        label_of(name, lockfile->find(name), meta == metas.end() ? nullptr : &meta->second);
  }
  return graph;
}

// Whether the last build had `name`. One built with the project, by mud's hand or FetchContent's,
// has no store entry to record.
bool built(const Graph& graph, const std::string& name) {
  return graph.edges.contains(name) || graph.in_tree.contains(name) || graph.left.contains(name) ||
         graph.unbuilt.contains(name);
}

// Whether `name`, a dependency of `owner`, is not in the last build because of its Limits.
bool left_out(const Graph& graph, const std::string& owner, const std::string& name) {
  const auto limited = graph.limited.find({owner, name});
  if (!graph.recorded || limited == graph.limited.end()) {
    return false;
  }
  const std::vector<std::string>& profiles = limited->second.profiles;
  return !has_system(limited->second) ||
         (!profiles.empty() && std::ranges::find(profiles, graph.profile) == profiles.end());
}

// The label with the marks of cli.md: (override), (FetchContent), (<limits> only), (<systems> only),
// (not built). `owner`: what it is a dependency of.
std::string marked(const Graph& graph, const std::string& owner, const std::string& name) {
  std::string text = graph.labels.at(name);
  const auto limited = graph.limited.find({owner, name});
  const std::string only =
      limited == graph.limited.end() ? "" : " (" + only_mark(limited->second, true) + ")";
  if (graph.members.contains(name)) {
    return text + " (member)" + only;
  }
  text += only;
  if (graph.unbuilt.contains(name) && limited != graph.limited.end() &&
      !has_system(limited->second)) {
    return text; // where it comes from is another system's
  }
  if (const auto unbuilt = graph.unbuilt.find(name); unbuilt != graph.unbuilt.end()) {
    return text + " (" + unbuilt->second + ")";
  }
  if (graph.overridden.contains(name)) {
    text += " (override)";
  }
  if (graph.in_tree.contains(name)) {
    text += " (FetchContent, built with the project)";
  } else if (graph.left.contains(name)) {
    text += " (FetchContent, not mud's copy)";
  } else if (graph.declared_all.contains(name)) {
    text += " (FetchContent)";
  }
  if (limited != graph.limited.end() && !has_system(limited->second)) {
    return text; // said already
  }
  if (const auto systems = graph.elsewhere.find(name); systems != graph.elsewhere.end()) {
    text += " (" + systems->second + " only)";
  } else if (!built(graph, name) && !left_out(graph, owner, name)) {
    text += " (not built)";
  }
  return text;
}

void print_subtree(const Graph& graph, const std::string& owner, const std::string& name,
                   std::size_t depth,
                   std::set<std::string>& shown, std::string& out) {
  out += std::string(2 * depth, ' ') + marked(graph, owner, name);
  const auto children = graph.edges.find(name);
  if (children == graph.edges.end() || children->second.empty()) {
    out += "\n";
    return;
  }
  if (!shown.insert(name).second) {
    out += " (*)\n";
    return;
  }
  out += "\n";
  for (const std::string& child : children->second) {
    print_subtree(graph, name, child, depth + 1, shown, out);
  }
}

// How many paths lead from `name` down to `target`, at most the largest number. Each package is
// counted once, in `counts`: the paths can be far more than the packages.
std::uint64_t count_paths(const Graph& graph, const std::string& name, const std::string& target,
                          std::map<std::string, std::uint64_t>& counts) {
  if (name == target) {
    return 1;
  }
  const auto [known, first] = counts.try_emplace(name, 0);
  if (!first) {
    return known->second;
  }
  std::uint64_t count = 0;
  if (const auto children = graph.edges.find(name); children != graph.edges.end()) {
    for (const std::string& child : children->second) {
      const std::uint64_t more = count_paths(graph, child, target, counts);
      count = more > std::numeric_limits<std::uint64_t>::max() - count
                  ? std::numeric_limits<std::uint64_t>::max()
                  : count + more;
    }
  }
  return counts[name] = count;
}

// Adds the paths from `name` down to `target` to `found`, each after the names in `path`, until
// it holds max_paths. `counts` are count_paths' of `name`.
void paths_to(const Graph& graph, const std::string& name, const std::string& target,
              const std::map<std::string, std::uint64_t>& counts, std::vector<std::string>& path,
              std::vector<std::vector<std::string>>& found) {
  if (found.size() == max_paths) {
    return;
  }
  path.push_back(name);
  if (name == target) {
    found.push_back(path);
  } else if (counts.at(name) > 0) {
    for (const std::string& child : graph.edges.at(name)) {
      if (std::find(path.begin(), path.end(), child) == path.end()) {
        paths_to(graph, child, target, counts, path, found);
      }
    }
  }
  path.pop_back();
}

} // namespace

Result<int> tree_command(const fs::path& root, bool has_manifest,
                         const std::optional<std::string>& why, const Workspace* workspace,
                         const std::vector<std::string>& members) {
  auto loaded = load_graph(root, has_manifest, workspace, members);
  if (!loaded) {
    return std::unexpected(loaded.error());
  }
  const Graph& graph = *loaded;
  std::vector<std::string> unbuilt;
  for (const Top& top : graph.tops) {
    for (const auto* list : {&top.roots, &top.dev_roots, &top.declared}) {
      for (const std::string& name : *list) {
        if (!built(graph, name) && !graph.elsewhere.contains(name) &&
            !left_out(graph, top.name, name) &&
            std::ranges::find(unbuilt, name) == unbuilt.end()) {
          unbuilt.push_back(name);
        }
      }
    }
  }
  const std::string build_hint = "run " + ticked(std::string(names::tool) + " build") +
                                 " to work out what they depend on";
  const std::string not_built =
      !graph.recorded
          ? "nothing has been built yet, so only the direct dependencies are known: " +
                build_hint
          : "the last build did not include " + ticked(unbuilt.empty() ? "" : unbuilt.front()) +
                (unbuilt.size() > 1 ? " and " + std::to_string(unbuilt.size() - 1) + " more"
                                    : "") +
                ": " + build_hint;

  std::string out;
  if (why) {
    // The first max_paths, each after its title, and the Top::name each starts from.
    std::vector<std::vector<std::string>> found;
    std::vector<std::string> owners;
    std::uint64_t total = 0;
    std::map<std::string, std::uint64_t> counts;
    for (const Top& top : graph.tops) {
      for (const auto& [list, table] :
           {std::pair{&top.roots, std::string()},
            std::pair{&top.declared, std::string()},
            std::pair{&top.dev_roots, std::string(" [dev-dependencies]")}}) {
        for (const std::string& start : *list) {
          const std::uint64_t more = count_paths(graph, start, *why, counts);
          total = more > std::numeric_limits<std::uint64_t>::max() - total
                      ? std::numeric_limits<std::uint64_t>::max()
                      : total + more;
          std::vector<std::string> path = {top.project + table};
          paths_to(graph, start, *why, counts, path, found);
          owners.resize(found.size(), top.name);
        }
      }
    }
    if (found.empty()) {
      return fail(ticked(*why) + " is not in the dependency graph of " +
                      (graph.tops.size() == 1 ? ticked(graph.tops.front().project)
                                              : std::string("the workspace")),
                  unbuilt.empty() ? "no dependency of the project was built against it"
                                  : not_built,
                  exit_usage);
    }
    for (std::size_t i = 0; i < found.size(); ++i) {
      const std::vector<std::string>& each = found[i];
      std::string text = each.front();
      for (std::size_t j = 1; j < each.size(); ++j) {
        text += " -> " + marked(graph, j == 1 ? owners[i] : each[j - 1], each[j]);
      }
      out += text + "\n";
    }
    if (total > found.size()) {
      out += "... and " + std::to_string(total - found.size()) + " more paths\n";
    }
  } else {
    std::set<std::string> shown;
    for (const Top& top : graph.tops) {
      out += (out.empty() ? "" : "\n") + top.project + "\n";
      for (const std::string& name : top.roots) {
        print_subtree(graph, top.name, name, 1, shown, out);
      }
      for (const std::string& name : top.declared) {
        print_subtree(graph, top.name, name, 1, shown, out);
      }
      if (!top.dev_roots.empty()) {
        out += "[dev-dependencies]\n";
        for (const std::string& name : top.dev_roots) {
          print_subtree(graph, top.name, name, 1, shown, out);
        }
      }
    }
  }
  if (!unbuilt.empty()) {
    warning(not_built);
  }
  print(out);
  return 0;
}

} // namespace mud::cli
