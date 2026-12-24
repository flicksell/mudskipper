// `mud tree [--why <name>]`: the dependency graph of the last build. Rules:
// docs/contracts/cli.md, `mud tree`.
#include "cli/commands.hpp"

#include <algorithm>
#include <cstdio>
#include <cstddef>
#include <map>
#include <optional>
#include <set>
#include <string>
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

struct Graph {
  std::string project;                           // "<name> v<version>", or the folder name
  std::vector<std::string> roots;                // [dependencies], sorted
  std::vector<std::string> dev_roots;            // [dev-dependencies], sorted
  std::vector<std::string> declared;             // FetchContent packages mud.toml lacks, sorted
  std::set<std::string> overridden;              // names in [overrides]
  std::map<std::string, std::vector<std::string>> edges; // built package -> its dependencies
  std::map<std::string, std::string> labels;     // name -> "<name> <version or commit>"
  std::set<std::string> declared_all;            // every package pinned for a declaration
  std::set<std::string> in_tree;                 // declared, built in the project's own build
  bool recorded = false;                         // a build recorded its entries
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

Result<Graph> load_graph(const fs::path& root, bool has_manifest) {
  Graph graph;
  graph.project = root.filename().string();
  if (has_manifest) {
    auto manifest = load_manifest(root / names::manifest);
    if (!manifest) {
      return std::unexpected(manifest.error());
    }
    graph.project = manifest->name + " v" + manifest->version;
    for (const Dependency& dep : manifest->dependencies) {
      graph.roots.push_back(dep.name);
    }
    for (const Dependency& dep : manifest->dev_dependencies) {
      graph.dev_roots.push_back(dep.name);
    }
    for (const Dependency& dep : manifest->overrides) {
      graph.overridden.insert(dep.name);
    }
  }
  auto lockfile = load_project_lockfile(root);
  if (!lockfile) {
    return std::unexpected(lockfile.error());
  }

  // The dev profile's record, else the release profile's: the edges are each entry's `deps`.
  std::optional<std::vector<fs::path>> prefixes = recorded_prefixes(root, ProfileName::dev);
  if (!prefixes) {
    prefixes = recorded_prefixes(root, ProfileName::release);
  }
  std::map<std::string, EntryMeta> metas;
  if (prefixes) {
    graph.recorded = true;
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

  std::set<std::string> named(graph.roots.begin(), graph.roots.end());
  named.insert(graph.dev_roots.begin(), graph.dev_roots.end());
  for (const LockedPackage& locked : lockfile->packages) {
    if (locked.declared) {
      graph.declared_all.insert(locked.name);
      if (locked.in_tree || !locked.populate.empty()) {
        graph.in_tree.insert(locked.name);
      }
      if (!named.contains(locked.name)) {
        graph.declared.push_back(locked.name);
      }
    }
  }
  std::set<std::string> everyone = named;
  everyone.insert(graph.declared.begin(), graph.declared.end());
  for (const auto& [name, children] : graph.edges) {
    everyone.insert(name);
    everyone.insert(children.begin(), children.end());
  }
  for (const std::string& name : everyone) {
    const auto meta = metas.find(name);
    graph.labels[name] =
        label_of(name, lockfile->find(name), meta == metas.end() ? nullptr : &meta->second);
  }
  return graph;
}

// Whether the last build had `name`. One built with the project has no store entry to record.
bool built(const Graph& graph, const std::string& name) {
  return graph.edges.contains(name) || graph.in_tree.contains(name);
}

// The label with the marks of cli.md: (override), (FetchContent), (not built).
std::string marked(const Graph& graph, const std::string& name) {
  std::string text = graph.labels.at(name);
  if (graph.overridden.contains(name)) {
    text += " (override)";
  }
  if (graph.in_tree.contains(name)) {
    text += " (FetchContent, built with the project)";
  } else if (graph.declared_all.contains(name)) {
    text += " (FetchContent)";
  }
  if (!built(graph, name)) {
    text += " (not built)";
  }
  return text;
}

void print_subtree(const Graph& graph, const std::string& name, std::size_t depth,
                   std::set<std::string>& shown, std::string& out) {
  out += std::string(2 * depth, ' ') + marked(graph, name);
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
    print_subtree(graph, child, depth + 1, shown, out);
  }
}

// Every path from `name` down to `target`, each as the names after `name`.
void paths_to(const Graph& graph, const std::string& name, const std::string& target,
              std::vector<std::string>& path, std::vector<std::vector<std::string>>& found) {
  path.push_back(name);
  if (name == target) {
    found.push_back(path);
  } else if (const auto children = graph.edges.find(name); children != graph.edges.end()) {
    for (const std::string& child : children->second) {
      if (std::find(path.begin(), path.end(), child) == path.end()) {
        paths_to(graph, child, target, path, found);
      }
    }
  }
  path.pop_back();
}

} // namespace

Result<int> tree_command(const fs::path& root, bool has_manifest,
                         const std::optional<std::string>& why) {
  auto loaded = load_graph(root, has_manifest);
  if (!loaded) {
    return std::unexpected(loaded.error());
  }
  const Graph& graph = *loaded;
  std::vector<std::string> unbuilt;
  for (const auto* list : {&graph.roots, &graph.dev_roots, &graph.declared}) {
    for (const std::string& name : *list) {
      if (!built(graph, name)) {
        unbuilt.push_back(name);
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
    std::vector<std::vector<std::string>> found;
    std::vector<std::string> path;
    for (const auto& [list, table] :
         {std::pair{&graph.roots, std::string()},
          std::pair{&graph.declared, std::string()},
          std::pair{&graph.dev_roots, std::string(" [dev-dependencies]")}}) {
      for (const std::string& start : *list) {
        std::vector<std::vector<std::string>> from_here;
        paths_to(graph, start, *why, path, from_here);
        for (std::vector<std::string>& each : from_here) {
          each.insert(each.begin(), graph.project + table);
          found.push_back(std::move(each));
        }
      }
    }
    if (found.empty()) {
      return fail(ticked(*why) + " is not in the dependency graph of " +
                      ticked(graph.project),
                  unbuilt.empty() ? "no dependency of the project was built against it"
                                  : not_built,
                  exit_usage);
    }
    for (std::size_t i = 0; i < found.size() && i < max_paths; ++i) {
      std::string text = found[i].front();
      for (std::size_t j = 1; j < found[i].size(); ++j) {
        text += " -> " + marked(graph, found[i][j]);
      }
      out += text + "\n";
    }
    if (found.size() > max_paths) {
      out += "... and " + std::to_string(found.size() - max_paths) + " more paths\n";
    }
  } else {
    out = graph.project + "\n";
    std::set<std::string> shown;
    for (const std::string& name : graph.roots) {
      print_subtree(graph, name, 1, shown, out);
    }
    for (const std::string& name : graph.declared) {
      print_subtree(graph, name, 1, shown, out);
    }
    if (!graph.dev_roots.empty()) {
      out += "[dev-dependencies]\n";
      for (const std::string& name : graph.dev_roots) {
        print_subtree(graph, name, 1, shown, out);
      }
    }
  }
  if (!unbuilt.empty()) {
    warning(not_built);
  }
  std::fwrite(out.data(), 1, out.size(), stdout);
  std::fflush(stdout);
  return 0;
}

} // namespace mud::cli
